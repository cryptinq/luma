#include "core/Wavetable.h"
#include "core/Stop.h"
#include "core/Fft.h"
#include "core/Math.h"
#include <cstring>
#include <unordered_map>

namespace luma
{
namespace
{
// One image at every level, from the richest to a single harmonic.
PagedVector<float> levelsOf (const float* in, size_t stride)
{
    static const Fft f (kFrameSize);
    static const std::vector<Fft> inv = [] { std::vector<Fft> v; for (int b = 8; b <= 13; ++b) v.emplace_back (size_t (1) << b); return v; }();
    PagedVector<float> data (stride, 0.0f);
    std::vector<Fft::C> spec (in, in + kFrameSize), x;
    f.forward (spec.data());
    size_t at = 1;
    for (int l = 0; l < Wavetable::levels; ++l)
    {
        const size_t n = size_t (1) << Wavetable::bits (l);
        const double scale = double (n) / kFrameSize;
        x.assign (n, 0);
        x[0] = spec[0].real() * scale;
        for (size_t h = 1; h <= size_t (Wavetable::harmonics (l)); ++h) { x[h] = spec[h] * scale; x[n - h] = std::conj (x[h]); }
        inv[size_t (Wavetable::bits (l) - 8)].inverse (x.data());
        float* out = data.data() + at;
        for (int i = -1; i < int (n) + 3; ++i) out[i] = float (x[size_t (i + int (n)) % n].real());
        at += n + 4;
    }
    return data;
}
uint64_t mark (const float* x)
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < kFrameSize; ++i) { uint32_t b; std::memcpy (&b, x + i, 4); h = (h ^ b) * 1099511628211ull; }
    return h;
}
}

std::shared_ptr<const Wavetable> Wavetable::create (std::string name, const std::vector<float>& samples, const Wavetable* previous)
{
    auto t = std::make_shared<Wavetable>();
    t->title = std::move (name);
    const int count = clamp (int ((samples.size() + kFrameSize - 1) / kFrameSize), 1, kMaxFrames);
    std::unordered_map<uint64_t, Image> known;
    if (previous) for (auto& i : previous->images) known.emplace (mark (i.raw->data()), i);
    std::vector<float> one (static_cast<size_t> (kFrameSize));
    for (int k = 0; k < count; ++k)
    {
        for (size_t i = 0; i < one.size(); ++i)
        {
            const size_t at = size_t (k) * kFrameSize + i;
            one[i] = at < samples.size() && std::isfinite (samples[at]) ? clamp (samples[at], -kLoudest, kLoudest) : 0.0f; // so that nothing overflows further on
        }
        const auto key = mark (one.data());
        if (const auto it = known.find (key); it != known.end() && std::memcmp (it->second.raw->data(), one.data(), one.size() * sizeof (float)) == 0) { t->images.push_back (it->second); continue; }
        t->images.push_back ({ std::make_shared<const std::vector<float>> (one), {} });
        known[key] = t->images.back();
    }
    t->ready();
    return t;
}
const std::array<size_t, Wavetable::levels> Wavetable::offsets = [] { std::array<size_t, levels> a {}; for (int l = 0; l < levels; ++l) a[size_t (l)] = offset (l); return a; }();
bool Wavetable::sameAs (const Wavetable& o) const noexcept
{
    return title == o.title && std::equal (images.begin(), images.end(), o.images.begin(), o.images.end(), [] (auto& a, auto& b) { return a.raw == b.raw; });
}
void Wavetable::ready()
{
    std::unordered_map<const void*, Levels> done; // the same image may come several times
    for (auto& i : images)
    {
        if (! i.data) { auto& d = done[i.raw.get()]; if (! d) d = std::make_shared<const PagedVector<float>> (levelsOf (i.raw->data(), offset (levels))); i.data = d; }
        rows.push_back (i.data->data());
    }
}
std::shared_ptr<const Wavetable> Wavetable::packed() const
{
    auto t = std::make_shared<Wavetable>();
    t->title = title;
    for (auto& i : images) t->images.push_back ({ i.raw, {} });
    return t;
}
std::shared_ptr<const Wavetable> Wavetable::named (std::string name) { auto t = std::make_shared<Wavetable>(); t->title = std::move (name); return t; }
std::shared_ptr<const Wavetable> Wavetable::unpacked (const std::shared_ptr<const Wavetable>& p, const Wavetable* previous)
{
    if (! p || p->playable()) return p;
    auto t = std::make_shared<Wavetable>();
    t->title = p->title;
    std::unordered_map<const void*, Levels> known;
    if (previous) for (auto& i : previous->images) known.emplace (i.raw.get(), i.data);
    for (auto& i : p->images) { const auto it = known.find (i.raw.get()); t->images.push_back ({ i.raw, it == known.end() ? Levels() : it->second }); }
    t->ready();
    return t;
}
std::vector<float> Wavetable::source() const
{
    std::vector<float> all;
    all.reserve (images.size() * size_t (kFrameSize));
    for (auto& i : images) all.insert (all.end(), i.raw->begin(), i.raw->end());
    return all;
}

std::shared_ptr<const Wavetable> Wavetable::basicShapes()
{
    static const auto table = []
    {
        // Additive, so that nothing is above the 1023rd harmonic: sine, triangle, saw, square, then narrowing pulses.
        const int shapes = 8;
        const Fft f (kFrameSize);
        std::vector<float> s;
        for (int k = 0; k < shapes; ++k)
        {
            std::vector<Fft::C> x (kFrameSize);
            for (int h = 1; h < kFrameSize / 2; ++h)
            {
                Fft::C a = 0;
                const Fft::C sine (0, -0.5 * kFrameSize);
                if (k == 0) a = h == 1 ? sine : 0;
                else if (k == 1) a = h & 1 ? sine * (h & 2 ? -1.0 : 1.0) / double (h * h) : 0;
                else if (k == 2) a = -sine * (h & 1 ? -1.0 : 1.0) / double (h);
                else
                {
                    const double width = k == 3 ? 0.5 : k == 4 ? 0.35 : k == 5 ? 0.2 : k == 6 ? 0.1 : 0.04;
                    a = sine * (1.0 - std::polar (1.0, -2 * kPi * h * width)) / double (h);
                }
                x[size_t (h)] = a; x[size_t (kFrameSize - h)] = std::conj (a);
            }
            f.inverse (x.data());
            double peak = 0;
            for (auto& c : x) peak = std::max (peak, std::fabs (c.real()));
            for (auto& c : x) s.push_back (float (c.real() / peak));
        }
        return create ("Basic Shapes", std::move (s));
    }();
    return table;
}

std::shared_ptr<const Wavetable> Wavetable::subShapes()
{
    static const auto table = []
    {
        const Fft f (kFrameSize);
        std::vector<float> s;
        for (int k = 0; k < 6; ++k)
        {
            std::vector<Fft::C> x (kFrameSize);
            for (int h = 1; h < kFrameSize / 2; ++h)
            {
                const Fft::C sine (0, -0.5 * kFrameSize);
                Fft::C a = 0;
                const bool odd = h & 1;
                if (k == 0) a = h == 1 ? sine : 0;
                if (k == 1) a = odd ? sine / double (h) * same::exp (-0.35 * (h - 1)) : 0; // square, corners off
                if (k == 2) a = odd ? sine * (h & 2 ? -1.0 : 1.0) / double (h * h) : 0;
                if (k == 3) a = -sine * (odd ? -1.0 : 1.0) / double (h);
                if (k == 4) a = odd ? sine / double (h) : 0;
                if (k == 5) a = sine * (1.0 - std::polar (1.0, -2 * kPi * h * 0.2)) / double (h);
                x[size_t (h)] = a; x[size_t (kFrameSize - h)] = std::conj (a);
            }
            f.inverse (x.data());
            double peak = 0;
            for (auto& c : x) peak = std::max (peak, std::fabs (c.real()));
            for (auto& c : x) s.push_back (float (c.real() / peak));
        }
        return create ("Sub", std::move (s));
    }();
    return table;
}
}
