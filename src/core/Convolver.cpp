#include "core/Convolver.h"
#include "core/Fft.h"
#include <mutex>

namespace houle
{
SplitFft::SplitFft (int size) : n (size), bits (0), order (size_t (size)), wr (size_t (size)), wi (size_t (size))
{
    while (1 << bits < n) ++bits;
    for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) r |= (i >> b & 1) << (bits - 1 - b); order[size_t (i)] = r; }
    for (int half = 1; half < n; half *= 2)
        for (int k = 0; k < half; ++k) { wr[size_t (half + k)] = float (std::cos (kPi * k / half)); wi[size_t (half + k)] = float (-std::sin (kPi * k / half)); }
}

// Stages of a known, small size: the compiler lays them out flat.
template <int half> static void shortStage (float* __restrict re, float* __restrict im, const float* __restrict cr, const float* __restrict ci, int n) noexcept
{
    for (int i = 0; i < n; i += half * 2)
    {
        float br[half], bi[half], tr[half], ti[half];
        for (int k = 0; k < half; ++k) { br[k] = re[i + half + k]; bi[k] = im[i + half + k]; }
        for (int k = 0; k < half; ++k) { tr[k] = br[k] * cr[k] - bi[k] * ci[k]; ti[k] = br[k] * ci[k] + bi[k] * cr[k]; }
        for (int k = 0; k < half; ++k) { const float a = re[i + k]; re[i + k] = a + tr[k]; re[i + half + k] = a - tr[k]; }
        for (int k = 0; k < half; ++k) { const float a = im[i + k]; im[i + k] = a + ti[k]; im[i + half + k] = a - ti[k]; }
    }
}
void SplitFft::piece (int which, float* re, float* im) const noexcept
{
    if (which == 0)
    {
        for (int i = 0; i < n; ++i) if (const int j = order[size_t (i)]; i < j) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
        return;
    }
    const int half = 1 << (which - 1);
    const float* __restrict cr = wr.data() + half;
    const float* __restrict ci = wi.data() + half;
    if (half == 1) { for (int i = 0; i < n; i += 2) { const float a = re[i], b = re[i + 1], c = im[i], d = im[i + 1]; re[i] = a + b; re[i + 1] = a - b; im[i] = c + d; im[i + 1] = c - d; } return; }
    if (half == 2) return shortStage<2> (re, im, cr, ci, n);
    if (half == 4) return shortStage<4> (re, im, cr, ci, n);
    if (half == 8) return shortStage<8> (re, im, cr, ci, n);
    for (int i = 0; i < n; i += half * 2)
    {
        float *__restrict ar = re + i, *__restrict ai = im + i, *__restrict br = ar + half, *__restrict bi = ai + half;
        for (int k = 0; k < half; ++k)
        {
            const float tr = br[k] * cr[k] - bi[k] * ci[k], ti = br[k] * ci[k] + bi[k] * cr[k];
            br[k] = ar[k] - tr; bi[k] = ai[k] - ti;
            ar[k] += tr; ai[k] += ti;
        }
    }
}

// Reads a recording at another rate, with a windowed sinc.
static std::vector<float> resampled (const float* x, int length, double from, double to, int most)
{
    const double step = from / to, cut = std::min (1.0, to / from) * 0.97;
    const int n = int (std::min (double (most), std::ceil (length / step)));
    std::vector<float> y (size_t (std::max (1, n)));
    if (from == to) { std::copy (x, x + std::min (length, n), y.begin()); return y; }
    const int half = int (std::ceil (24 / cut));
    for (int i = 0; i < n; ++i)
    {
        const double at = i * step; const int c = int (at);
        double sum = 0;
        for (int k = std::max (0, c - half + 1); k <= std::min (length - 1, c + half); ++k)
        {
            const double t = at - k, w = 0.5 + 0.5 * std::cos (kPi * clamp (t / half, -1.0, 1.0)), a = kPi * t * cut;
            sum += double (x[k]) * w * cut * (std::fabs (a) < 1e-9 ? 1.0 : std::sin (a) / a);
        }
        y[size_t (i)] = float (sum);
    }
    return y;
}

static std::shared_ptr<const Impulse> make (const Sample& s, double rate)
{
    auto r = std::make_shared<Impulse>();
    std::vector<float> h[2];
    double energy = 0;
    for (int c = 0; c < 2; ++c)
    {
        h[c] = resampled (s.channel (c), s.length(), s.rate(), rate, int (Impulse::longest * rate));
        double e = 0;
        for (auto& v : h[c]) { if (! std::isfinite (v)) v = 0; e += double (v) * double (v); }
        energy = std::max (energy, e);
    }
    // Every response is about as loud as the sound that enters it.
    const float g = energy > 1e-20 ? float (1 / std::sqrt (energy)) : 0;
    for (auto& c : h) for (auto& v : c) v *= g;
    // Silence at the end costs as much as the rest.
    int n = int (h[0].size());
    while (n > 1 && std::fabs (h[0][size_t (n - 1)]) < 1e-7f && std::fabs (h[1][size_t (n - 1)]) < 1e-7f) --n;
    r->length = n;
    const auto at = [&] (int c, int i) { return i < n ? h[c][size_t (i)] : 0.0f; };
    for (int c = 0; c < 2; ++c) for (int i = Impulse::head; --i >= 0;) r->first[c].push_back (at (c, i));
    int start = Impulse::head;
    for (int k = 0; k < Impulse::numStages; ++k)
    {
        auto& stage = r->stages[k];
        const int size = Impulse::sizes[k];
        const int end = k + 1 < Impulse::numStages ? Impulse::sizes[k + 1] * 2 : n; // the next one has the time of one of its blocks to work
        stage.start = start;
        stage.parts = n > start ? (std::min (end, n) - start + size - 1) / size : 0;
        const Fft fft (size_t (size) * 2);
        std::vector<Fft::C> x (size_t (size) * 2);
        for (int which = 0; which < 2; ++which)
            for (int c = 0; c < 2; ++c)
            {
                auto& bins = which ? stage.rising : stage.flat;
                bins.re[c].resize (size_t (stage.parts * (size + 1))); bins.im[c].resize (bins.re[c].size());
                for (int p = 0; p < stage.parts; ++p)
                {
                    std::fill (x.begin(), x.end(), Fft::C());
                    for (int i = 0; i < size; ++i) x[size_t (i)] = double (at (c, start + p * size + i)) * (which ? double (i) / size : 1.0);
                    fft.forward (x.data());
                    for (int i = 0; i <= size; ++i)
                    {
                        // The inverse is not scaled: it is done here.
                        bins.re[c][size_t (p * (size + 1) + i)] = float (x[size_t (i)].real() / (2 * size));
                        bins.im[c][size_t (p * (size + 1) + i)] = float (x[size_t (i)].imag() / (2 * size));
                    }
                }
            }
        start = end;
    }
    return r;
}

std::shared_ptr<const Impulse> Impulse::of (const std::shared_ptr<const Sample>& s, double rate)
{
    if (! s || s->length() < 1) return {};
    struct Made { std::weak_ptr<const Sample> from; std::weak_ptr<const Impulse> what; double rate; };
    static std::mutex lock;
    static std::vector<Made> all;
    {
        const std::lock_guard<std::mutex> g (lock);
        for (auto& m : all) if (m.rate == rate && m.from.lock() == s) if (auto i = m.what.lock()) return i;
    }
    auto made = make (*s, rate);
    const std::lock_guard<std::mutex> g (lock);
    all.erase (std::remove_if (all.begin(), all.end(), [] (auto& m) { return m.what.expired() || m.from.expired(); }), all.end());
    all.push_back ({ s, made, rate });
    return made;
}

void Convolver::prepare (double rate)
{
    for (int k = 0; k < Impulse::numStages; ++k)
    {
        auto& s = stages[k];
        const size_t size = size_t (Impulse::sizes[k]);
        s.size = int (size);
        const int start = k == 0 ? Impulse::head : s.size * 2, end = k + 1 < Impulse::numStages ? Impulse::sizes[k + 1] * 2 : int (std::ceil (rate * Impulse::longest)) + 1;
        s.most = std::max (1, (end - start + s.size - 1) / s.size + 1);
        if (! s.fft) s.fft = std::make_unique<SplitFft> (s.size * 2);
        s.re.assign (size * 2, 0); s.im.assign (size * 2, 0);
        for (int c = 0; c < 2; ++c)
        {
            for (auto* v : { &s.in[c], &s.out[c], &s.before[c], &s.ready[c] }) v->assign (size, 0);
            s.sumRe[c].assign (size + 1, 0); s.sumIm[c].assign (size + 1, 0);
            s.pastRe[c].assign (size_t (s.most) * (size + 1), 0); s.pastIm[c].assign (size_t (s.most) * (size + 1), 0);
        }
    }
    clear();
}

void Convolver::clear() noexcept
{
    for (auto& s : stages)
    {
        s.seen = s.newest = s.at = s.done = s.total = 0; s.busy = false;
        for (int c = 0; c < 2; ++c) for (auto* v : { &s.out[c], &s.before[c], &s.ready[c] }) std::fill (v->begin(), v->end(), 0.0f);
    }
    for (auto& c : recent) std::fill (std::begin (c), std::end (c), 0.0f);
    where = 0; still = true;
}

int64_t Convolver::memory (const Impulse& h) const noexcept { return h.length + Impulse::sizes[Impulse::numStages - 1] * 2; }

// Untouched at 1. Shorter, it fades out over a zone that shrinks with it.
float Convolver::level (float t, float p) noexcept
{
    if (p >= 1) return 1;
    const float from = p * p, to = p * (2 - p);
    return t <= from ? 1 : t >= to ? 0 : 1 - (t - from) / (to - from);
}

void Convolver::begin (Stage& s, const Impulse::Stage& h) noexcept
{
    s.newest = s.newest == 0 ? s.most - 1 : s.newest - 1;
    s.seen = std::min (s.seen + 1, s.most);
    s.from = s.share; s.share = share;
    s.done = 0;
    s.parts = std::min (h.parts, s.seen);
    const int pass = s.parts + 2 + s.fft->pieces();
    s.total = s.fft->pieces() + 1 + pass * (s.from == s.share ? 1 : 2);
    s.busy = true;
    // Both channels in one transform: the last block, then this one. What comes out of the second half is exact
    // whatever was computed before, so that two lengths can be faded into one another.
    std::copy (s.before[0].begin(), s.before[0].end(), s.re.begin()); std::copy (s.in[0].begin(), s.in[0].end(), s.re.begin() + s.size);
    std::copy (s.before[1].begin(), s.before[1].end(), s.im.begin()); std::copy (s.in[1].begin(), s.in[1].end(), s.im.begin() + s.size);
    for (int c = 0; c < 2; ++c) std::swap (s.before[c], s.in[c]);
}

void Convolver::work (Stage& s, const Impulse::Stage& h, const Impulse& whole, int until) noexcept
{
    for (; s.busy && s.done < until; ++s.done) piece (s, h, whole, s.done);
    if (s.done >= s.total) s.busy = false;
}

void Convolver::piece (Stage& s, const Impulse::Stage& h, const Impulse& whole, int which) noexcept
{
    const int n = s.size * 2, bins = s.size + 1, turns = s.fft->pieces();
    if (which < turns) { s.fft->piece (which, s.re.data(), s.im.data()); return; }
    which -= turns;
    if (which == 0)
    {
        float* to[] { s.pastRe[0].data() + s.newest * bins, s.pastIm[0].data() + s.newest * bins, s.pastRe[1].data() + s.newest * bins, s.pastIm[1].data() + s.newest * bins };
        for (int k = 0; k < bins; ++k)
        {
            const size_t a = size_t (k), b = size_t ((n - k) & (n - 1));
            to[0][k] = 0.5f * (s.re[a] + s.re[b]); to[1][k] = 0.5f * (s.im[a] - s.im[b]);
            to[2][k] = 0.5f * (s.im[a] + s.im[b]); to[3][k] = 0.5f * (s.re[b] - s.re[a]);
        }
        return;
    }
    --which;
    // First the length it had, then what the new one changes.
    const int pass = s.parts + 2 + turns;
    const bool second = which >= pass;
    if (second) which -= pass;
    if (which == 0)
    {
        for (int c = 0; c < 2; ++c) { std::fill (s.sumRe[c].begin(), s.sumRe[c].end(), 0.0f); std::fill (s.sumIm[c].begin(), s.sumIm[c].end(), 0.0f); }
        return;
    }
    --which;
    if (which < s.parts)
    {
        const auto t = [&] (int part) { const float at = float (h.start + part * s.size) / float (std::max (1, whole.length)); return second ? level (at, s.share) - level (at, s.from) : level (at, s.from); };
        const float g = t (which), dg = t (which + 1) - g;
        if (g == 0 && dg == 0) return;
        const int from = (s.newest + which) % s.most;
        for (int c = 0; c < 2; ++c)
        {
            const float *xr = s.pastRe[c].data() + from * bins, *xi = s.pastIm[c].data() + from * bins;
            const float *hr = h.flat.re[c].data() + which * bins, *hi = h.flat.im[c].data() + which * bins;
            float *yr = s.sumRe[c].data(), *yi = s.sumIm[c].data();
            if (dg == 0)
                for (int k = 0; k < bins; ++k) { const float a = hr[k] * g, b = hi[k] * g; yr[k] += xr[k] * a - xi[k] * b; yi[k] += xr[k] * b + xi[k] * a; }
            else
            {
                const float *ur = h.rising.re[c].data() + which * bins, *ui = h.rising.im[c].data() + which * bins;
                for (int k = 0; k < bins; ++k) { const float a = hr[k] * g + ur[k] * dg, b = hi[k] * g + ui[k] * dg; yr[k] += xr[k] * a - xi[k] * b; yi[k] += xr[k] * b + xi[k] * a; }
            }
        }
        return;
    }
    which -= s.parts;
    if (which == 0)
    {
        // left + i right, whose transform is not symmetric
        for (int k = 0; k < bins; ++k)
        {
            const size_t a = size_t (k), b = size_t ((n - k) & (n - 1)); const float lr = s.sumRe[0][a], li = s.sumIm[0][a], rr = s.sumRe[1][a], ri = s.sumIm[1][a];
            s.re[b] = lr + ri; s.im[b] = rr - li;
            s.re[a] = lr - ri; s.im[a] = li + rr;
        }
        return;
    }
    --which;
    s.fft->piece (which, s.im.data(), s.re.data()); // backwards: the two parts are exchanged
    if (which == turns - 1)
        for (int c = 0; c < 2; ++c)
        {
            const float* y = c ? s.im.data() : s.re.data();
            if (! second) std::copy (y + s.size, y + n, s.ready[c].begin());
            else for (int i = 0; i < s.size; ++i) { const float t = float (i + 1) / float (s.size); s.ready[c][size_t (i)] += y[s.size + i] * t * t * (3 - 2 * t); }
        }
}

void Convolver::process (const Impulse& h, float* l, float* r, int n) noexcept
{
    constexpr int grain = Impulse::sizes[0];
    float* io[] { l, r };
    if (still) { still = false; share = last = goal; for (auto& s : stages) s.share = s.from = goal; }
    for (int pos = 0; pos < n;)
    {
        const int len = std::min (n - pos, grain - stages[0].at);
        float y[2][grain] {};
        // The long stages: what is heard, what comes in, then their share of work.
        for (int k = 0; k < Impulse::numStages; ++k)
        {
            auto& s = stages[k];
            for (int c = 0; c < 2; ++c)
            {
                const float* o = s.out[c].data() + s.at; float* in = s.in[c].data() + s.at;
                for (int i = 0; i < len; ++i) { y[c][i] += o[i]; in[i] = io[c][pos + i]; }
            }
            s.at += len;
        }
        // The first samples of the response, straight away.
        const float edge = float (Impulse::head) / float (std::max (1, h.length));
        const float g0 = level (0, last), g1 = level (edge, last), to0 = level (0, share), to1 = level (edge, share);
        const bool even = g0 == g1 && to0 == to1;
        const int begun = stages[0].at - len;
        for (int i = 0; i < len; ++i)
        {
            for (int c = 0; c < 2; ++c) recent[c][where] = recent[c][where + Impulse::head] = io[c][pos + i];
            const int at = where + 1;
            where = (where + 1) & (Impulse::head - 1);
            for (int c = 0; c < 2; ++c)
            {
                const float *x = recent[c] + at, *b = h.first[c].data();
                float sum[4] {}, rising[4] {};
                for (int j = 0; j < Impulse::head; j += 4) for (int q = 0; q < 4; ++q) sum[q] += x[j + q] * b[j + q];
                if (! even) for (int j = 0; j < Impulse::head; ++j) rising[j & 3] += x[j] * b[j] * float (Impulse::head - 1 - j);
                const float t = float (begun + i + 1) / float (grain), m = t * t * (3 - 2 * t), a = g0 + (to0 - g0) * m, b1 = g1 + (to1 - g1) * m;
                y[c][i] += (sum[0] + sum[1] + sum[2] + sum[3]) * a + (rising[0] + rising[1] + rising[2] + rising[3]) * (b1 - a) / float (Impulse::head);
            }
        }
        for (int k = 0; k < Impulse::numStages; ++k)
        {
            auto& s = stages[k];
            const auto& hs = h.stages[k];
            if (k > 0 && s.busy) work (s, hs, h, int (int64_t (s.total) * s.at / s.size));
            if (s.at < s.size) continue;
            s.at = 0;
            if (k == 0)
            {
                last = share;
                share += clamp (goal - share, -0.1f, 0.1f); // a jump of the length takes a few blocks
                if (hs.parts > 0) { begin (s, hs); work (s, hs, h, s.total); }
                for (int c = 0; c < 2; ++c) std::swap (s.out[c], s.ready[c]);
            }
            else
            {
                // What was computed during this block is heard during the next one.
                for (int c = 0; c < 2; ++c) std::swap (s.out[c], s.ready[c]);
                if (hs.parts > 0) begin (s, hs);
            }
        }
        std::copy (y[0], y[0] + len, l + pos); std::copy (y[1], y[1] + len, r + pos);
        pos += len;
    }
}
}
