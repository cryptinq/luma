#include "core/Wavetable.h"
#include "core/Fft.h"
#include "core/Math.h"

namespace houle
{
std::shared_ptr<const Wavetable> Wavetable::create (std::string name, std::vector<float> samples)
{
    auto t = std::make_shared<Wavetable>();
    t->title = std::move (name);
    t->count = clamp (int ((samples.size() + kFrameSize - 1) / kFrameSize), 1, kMaxFrames);
    samples.resize (size_t (t->count) * kFrameSize);
    for (auto& s : samples) if (! std::isfinite (s)) s = 0;
    t->raw = std::move (samples);
    for (int l = 0; l < levels; ++l) { t->offset[l] = t->stride + 1; t->stride += (size_t (1) << bits (l)) + 4; }
    t->data.assign (t->stride * size_t (t->count), 0.0f);

    const Fft f (kFrameSize);
    std::vector<Fft> inv;
    for (int b = 8; b <= 13; ++b) inv.emplace_back (size_t (1) << b);
    std::vector<Fft::C> spec (kFrameSize), x;
    for (int k = 0; k < t->count; ++k)
    {
        const float* in = t->frame (k);
        for (int i = 0; i < kFrameSize; ++i) spec[size_t (i)] = in[i];
        f.forward (spec.data());
        for (int l = 0; l < levels; ++l)
        {
            const size_t n = size_t (1) << bits (l);
            const double scale = double (n) / kFrameSize;
            x.assign (n, 0);
            x[0] = spec[0].real() * scale;
            for (size_t h = 1; h <= size_t (harmonics (l)); ++h) { x[h] = spec[h] * scale; x[n - h] = std::conj (x[h]); }
            inv[size_t (bits (l) - 8)].inverse (x.data());
            float* out = t->data.data() + size_t (k) * t->stride + t->offset[l];
            for (int i = -1; i < int (n) + 3; ++i) out[i] = float (x[size_t (i + int (n)) % n].real());
        }
    }
    return t;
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
                if (k == 1) a = odd ? sine / double (h) * std::exp (-0.35 * (h - 1)) : 0; // square, corners off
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
