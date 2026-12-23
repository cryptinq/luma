#include "core/FxParts.h"
#include "core/Shaper.h"

namespace luma
{
using namespace FxP;
namespace
{
enum Shape { Tube, Soft, Hard, Diode1, Diode2, Fold, SineFold, ZeroSquare, Downsample, Lopsided, Rectify, SineShaper, Overdrive, Drawn, DrawnTwo, numShapes };

float bend (int s, float x, float blend, const FxCurves* c) noexcept
{
    switch (s)
    {
        case Tube: return shapeSample (Shaper::Tube, x);
        case Soft: return std::tanh (x);
        case Hard: return clamp (x, -1.0f, 1.0f);
        case Diode1: return shapeSample (Shaper::Diode, x);
        case Diode2: { const float a = std::fabs (x), y = 1 - same::exp (-1.5f * a); return x > 0 ? y : -0.6f * std::tanh (1.6f * a); } // one diode each way, not the same
        case Fold: return shapeSample (Shaper::Fold, x);
        case SineFold: return shapeSample (Shaper::SineFold, x);
        case ZeroSquare: return 0.5f * (std::tanh (6 * (x - 0.4f)) + std::tanh (6 * (x + 0.4f))); // a square with a step at zero
        case Lopsided: return shapeSample (Shaper::Lopsided, x);
        case Rectify: return shapeSample (Shaper::Rectify, x);
        case SineShaper: return std::sin (float (kPi) * std::tanh (0.7f * x)); // comes back down when pushed, never folds twice
        case Overdrive: { const float a = std::fabs (x), y = a < 1.0f / 3 ? 2 * a : a < 2.0f / 3 ? 1 - (2 - 3 * a) * (2 - 3 * a) / 3 : 1.0f; return std::copysign (y, x); }
        case Drawn: return c ? std::copysign (c->a.at (std::min (std::fabs (x), 1.0f)), x) : clamp (x, -1.0f, 1.0f); // the same on both sides
        case DrawnTwo: { const float p = clamp (0.5f + 0.5f * x, 0.0f, 1.0f); return c ? 2 * lerp (c->a.at (p), c->b.at (p), blend) - 1 : 2 * p - 1; }
        default: return x;
    }
}
float driveGain (int s, float a) noexcept { return s == Rectify ? 1 + 2 * a : s == Downsample ? 1 : same::exp2 (6 * a); }
// Gives back to a sine at -3 dB the level it had, and says what an uneven shape adds to it.
MakeUp makeUp (int s, float g, float offset, float blend, const FxCurves* c) noexcept
{
    float in = 0, out = 0, mean = 0, y[16];
    for (int i = 0; i < 16; ++i)
    {
        const float x = 0.7f * std::sin ((float (i) + 0.5f) * float (kPi / 8));
        y[i] = bend (s, x * g + offset, blend, c); in += x * x; mean += y[i] / 16;
    }
    for (float v : y) out += (v - mean) * (v - mean);
    return { clamp (std::sqrt (in / std::max (out, 1e-6f)), 0.05f, 4.0f), mean };
}

class DriveFx final : public Effect
{
public:
    DriveFx() { mixing = Mixing::Own; }
    void prepare (double rate) override { fs = rate; over = resampler.prepare (rate); reset(); }
private:
    void clear() noexcept override { resampler.clear(); svf.clear(); held = {}; count = 0; block[0] = block[1] = 0; gate = 1; shape = -1; curves = before = nullptr; swap = 1; dswap = 0; }
    int64_t memory() const noexcept override { return int64_t (fs * 0.05); }
    void design (const float* p, float m, int n, const FxClock&, const FxCurves* c) noexcept override
    {
        const int k = n * over, want = int (p[DriveShape]), place = int (p[DriveFilter]);
        // A curve that has just been redrawn takes over within 6 ms. The rack keeps the old one that long.
        if (fresh) curves = before = c;
        else if (c != curves) { before = curves; curves = c; swap = 0; }
        dswap = 1 / float (0.006 * fs * over);
        if (shape < 0) { shape = want; where = place; }
        // A shape is changed while it cannot be heard.
        const bool other = want != shape || place != where;
        if (other && gate <= 0) { shape = want; where = place; }
        if (shape < Drawn) { before = curves; swap = 1; } // nobody hears the old curve any more
        dgate = (want != shape || place != where ? -1.0f : 1.0f) / float (0.003 * fs * over);
        const float a = p[DriveAmount], g = driveGain (shape, a), o = p[DriveOffset];
        auto up = shape == Downsample ? MakeUp {} : makeUp (shape, g, o, p[DriveBlend], c);
        if (swap < 1 && shape >= Drawn)
        {
            const auto was = makeUp (shape, g, o, p[DriveBlend], before);
            const float t = smooth (std::min (1.0f, swap + dswap * float (k)));
            up = { was.gain + (up.gain - was.gain) * t, was.offset + (up.offset - was.offset) * t };
        }
        gain.to (g, k, fresh); offset.to (o, k, fresh); after.to (up.gain * dbToGain (p[DriveLevel]), k, fresh); mean.to (shape == Downsample ? 0 : up.offset, k, fresh);
        blend.to (p[DriveBlend], k, fresh); mix.to (m, k, fresh);
        warp.to (Svf::warp (p[DriveFreq], fs * over), k, fresh); damp.to (1 / p[DriveQ], k, fresh); mode.to (p[DriveMode], k, fresh);
        hold = float (over) * same::exp2 (a * float (7 + same::log2 (std::max (1.0, fs / 48000)))); // from the host's rate down to a few hundred hertz
        leak = 2 * kPi * 5 / (fs * over);
    }
    V filter (V x) noexcept
    {
        const float g = warp.next(), k = damp.next(), m = mode.next() * 2;
        const auto o = svf.tick (x, g, k);
        return o.low * std::max (0.0f, 1 - m) + o.band * (k * std::max (0.0f, 1 - std::fabs (m - 1))) + o.high * std::max (0.0f, m - 1);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        float x[2][Upsampler::most];
        float* const io[2] { l, r };
        resampler.up (io, x, n);
        for (int i = 0; i < n * over; ++i)
        {
            const V in (x[0][i], x[1][i]);
            V y = where == 1 ? filter (in) : in;
            const float g = gain.next(), o = offset.next(), b = blend.next(), m = mix.next(), up = after.next(), dc = mean.next();
            gate = clamp (gate + dgate, 0.0f, 1.0f);
            if (shape == Downsample)
            {
                if ((count += 1) >= hold) { count -= hold; if (count >= hold) count = 0; held = y; }
                y = held + V (o * 0.5f);
            }
            else
            {
                const V u (y.l * g + o, y.r * g + o);
                y = V (bend (shape, u.l, b, curves), bend (shape, u.r, b, curves));
                if (swap < 1 && shape >= Drawn) { const V was (bend (shape, u.l, b, before), bend (shape, u.r, b, before)); y = was + (y - was) * smooth (swap); swap = std::min (1.0f, swap + dswap); }
                y = y - V (dc);
            }
            y = y * up;
            if (where == 2) y = filter (y);
            // An uneven shape leaves an offset: it goes away, and that of the original stays its own.
            block[0] += (double (y.l) - block[0]) * leak; block[1] += (double (y.r) - block[1]) * leak;
            y = V (float (double (y.l) - block[0]), float (double (y.r) - block[1]));
            const float w = m * smooth (gate);
            x[0][i] = in.l * (1 - w) + y.l * w; x[1][i] = in.r * (1 - w) + y.r * w;
        }
        resampler.down (x, io, n);
        for (int i = 0; i < n; ++i) heard (std::max (std::fabs (l[i]), std::fabs (r[i]))); // the offset takes a while to go away
    }
    Upsampler resampler;
    int over = 4, shape = -1, where = 0;
    const FxCurves *curves = nullptr, *before = nullptr;
    Svf svf;
    V held;
    double block[2] {};                          // in single precision it would stop short of the offset
    Ramp gain, offset, after, mean, blend, mix, warp, damp, mode;
    float swap = 1, dswap = 0, gate = 1, dgate = 0, count = 0, hold = 1;
    double leak = 0;
};

class FilterFx final : public Effect
{
public:
    FilterFx() { mixing = Mixing::Own; }
    void prepare (double rate) override
    {
        fs = rate; over = resampler.prepare (rate);
        lines.assign (Filter::memoryNeeded (rate * over), 0.0f);
        reset();
    }
private:
    void clear() noexcept override { resampler.clear(); filter.prepare (fs * over, lines.data(), lines.size()); alone = 0; most = 1; }
    int64_t memory() const noexcept override { return int64_t (fs); }
    void design (const float* p, float m, int n, const FxClock&, const FxCurves* c) noexcept override
    {
        FilterSettings s;
        s.type = int (p[FxFltType]); s.cutoff = p[FxFltCutoff]; s.resonance = std::min (p[FxFltRes], most); s.drive = p[FxFltDrive]; s.clean = p[FxFltClean] > 0.5f; s.var = p[FxFltVar];
        s.y = p[FxFltY]; s.drawn = c ? c->drawn.get() : nullptr;
        s.spread = p[FxFltSpread] * 0.5f; s.level = p[FxFltLevel]; s.mix = m;
        filter.step (s, n * over);
        // At full resonance it sings by itself: two seconds after the last sound it is made to stop.
        most = alone > int64_t (fs * 2) ? std::max (0.7f, most - float (n) / float (fs)) : std::min (1.0f, most + float (n) / float (fs * 0.01));
    }
    void render (float* l, float* r, int n) noexcept override
    {
        float x[2][Upsampler::most];
        float* const io[2] { l, r };
        float in = 0; for (int i = 0; i < n; ++i) in = std::max (in, std::fabs (l[i]) + std::fabs (r[i]));
        alone = in > 1e-5f ? 0 : alone + n;
        resampler.up (io, x, n);
        filter.render (x[0], x[1], n * over);
        float top = 0; for (int i = 0; i < n * over; ++i) top = std::max (top, std::fabs (x[0][i]) + std::fabs (x[1][i]));
        if (top > 1e-5f) heard (top); // it may sing for long
        resampler.down (x, io, n);
    }
    Upsampler resampler;
    int over = 4;
    PagedVector<float> lines;
    Filter filter;
    int64_t alone = 0;                           // samples since something came in
    float most = 1;                              // resonance allowed
};
}
std::unique_ptr<Effect> makeDrive() { return std::make_unique<DriveFx>(); }
std::unique_ptr<Effect> makeFxFilter() { return std::make_unique<FilterFx>(); }

float driveCurve (const float* p, const FxCurves* c, float x) noexcept
{
    const int s = int (p[DriveShape]);
    if (s == Downsample) { const float n = std::max (1.0f, 32 * (1 - p[DriveAmount])); return std::floor (x * n + 0.5f) / n; }
    const float g = driveGain (s, p[DriveAmount]);
    const auto up = makeUp (s, g, p[DriveOffset], p[DriveBlend], c);
    return (bend (s, x * g + p[DriveOffset], p[DriveBlend], c) - up.offset) * up.gain;
}
}
