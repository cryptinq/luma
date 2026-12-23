#include "core/Convolver.h"
#include "core/FxParts.h"

namespace luma
{
using namespace FxP;
namespace
{
// Two outputs a quarter of a turn apart, whatever the frequency: the all-pass paths of a half-band filter, turned.
class Quadrature
{
public:
    void clear() noexcept { for (auto& s : state) for (auto& v : s) v = {}; late = {}; }
    void tick (V x, V& a, V& b) noexcept
    {
        struct D { double l, r; };
        D p { double (x.l), double (x.r) }, q { double (late.l), double (late.r) };
        late = x;
        const auto section = [&] (int k, D& v)
        {
            auto& s = state[k];
            const double c = design.c[k];
            const D y { c * (v.l + s[1].l) - s[3].l, c * (v.r + s[1].r) - s[3].r };
            s[3] = s[2]; s[2] = { v.l, v.r }; s[1] = s[0]; s[0] = { y.l, y.r };
            v = y;
        };
        for (int k = 0; k < N; k += 2) section (k, p);
        for (int k = 1; k < N; k += 2) section (k, q);
        a = { float (p.l), float (p.r) }; b = { float (q.l), float (q.r) };
    }
private:
    static constexpr int N = 16;
    struct Two { double l = 0, r = 0; };
    inline static const HalfbandCoefs<N> design { 0.0004 };
    Two state[N][4];                             // y one and two samples ago, x one and two samples ago
    V late;
};

class ShifterFx final : public Effect
{
    static constexpr double longest = 2;
    void prepare (double rate) override { fs = rate; line.allocate (int (rate * longest) + 16); reset(); }
    void clear() noexcept override { line.clear(); quarter.clear(); phase[0] = phase[1] = 0; }
    int64_t memory() const noexcept override { return int64_t (time.v) + int64_t (fs * 0.1); }
    void design (const float* p, float, int n, const FxClock& c, const FxCurves*) noexcept override
    {
        if (c.notes != notes) { if (p[ShiftRetrigger] > 0.5f) phase[0] = phase[1] = 0; notes = c.notes; }
        const float hz = p[ShiftAmount] * p[ShiftRange];
        speed[0].to (hz / float (fs), n, fresh); speed[1].to (hz * (1 - 2 * p[ShiftSpread]) / float (fs), n, fresh);
        // Equal power between the two bands.
        up.to (std::sqrt (p[ShiftBalance]), n, fresh); down.to (std::sqrt (1 - p[ShiftBalance]), n, fresh);
        double s = p[ShiftSync] > 0.5f ? fxDivisionBeats (int (p[ShiftDivision]) + delayDivisions) * 60 / c.bpm : double (p[ShiftTime]);
        while (s > longest) s /= 2;
        const float to = std::max (2.0f, float (s * fs)), k = 1 - same::exp (-float (n) / float (fs * 0.06));
        time.to (fresh || std::fabs (to - time.v) < 0.5f ? to : time.v + (to - time.v) * k, n, fresh);
        // Both bands together can be louder than what came in: the repeats never grow, and they end.
        feedback.to (p[ShiftFeedback] * 0.99f / (std::sqrt (p[ShiftBalance]) + std::sqrt (1 - p[ShiftBalance])), n, fresh);
        gain.to (dbToGain (p[ShiftLevel]), n, fresh);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            // What comes back goes through again: each repeat is further away.
            const V x = V (l[i], r[i]) + line.read (time.next() - 1) * feedback.next();
            V a, b; quarter.tick (x, a, b);
            float c[2], s[2];
            for (int e = 0; e < 2; ++e)
            {
                phase[e] += double (speed[e].next()); phase[e] -= std::floor (phase[e]);
                c[e] = std::cos (float (2 * kPi * phase[e])); s[e] = std::sin (float (2 * kPi * phase[e]));
            }
            const V p = a * V (c[0], c[1]), q = b * V (s[0], s[1]), y = (p - q) * up.next() + (p + q) * down.next();
            line.write (y);
            heard (peak (y));
            const float g = gain.next();
            l[i] = y.l * g; r[i] = y.r * g;
        }
    }
    DelayLine line;
    Quadrature quarter;
    double phase[2] {};
    Ramp speed[2], up, down, time, feedback, gain;
    uint32_t notes = 0;
};

class ConvolutionFx final : public Effect
{
    void prepare (double rate) override { fs = rate; engine.prepare (rate); line.allocate (int (rate * 0.5) + 16); reset(); }
    void clear() noexcept override { engine.clear(); line.clear(); now = nullptr; swing = 0; for (auto& c : cut) c.clear(); }
    int64_t memory() const noexcept override { return int64_t (before.v) + int64_t (fs * 0.1) + (now ? engine.memory (*now) : 0); }
    void design (const float* p, float, int n, const FxClock&, const FxCurves* c) noexcept override
    {
        const Impulse* want = c ? c->impulse.get() : nullptr;
        if (fresh) { now = want; swing = 1; feed = 1; } // from the start: the attack is whole
        if (want != now && swing <= 0) { if (now) feed = 0; now = want; engine.clear(); }
        dswing = (want != now ? -1.0f : 1.0f) / float (fs * 0.005); // another response: this one goes out first
        engine.setLength (p[ConvLength]);
        const float to = float (double (p[ConvPre]) * fs), k = 1 - same::exp (-float (n) / float (fs * 0.06));
        before.to (fresh || std::fabs (to - before.v) < 0.5f ? to : before.v + (to - before.v) * k, n, fresh);
        low.to (Svf::warp (p[ConvLow], fs), n, fresh); high.to (Svf::warp (p[ConvHigh], fs), n, fresh);
        gain.to (dbToGain (p[ConvGain]), n, fresh);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const float back = before.next();
            line.write ({ l[i], r[i] });
            const V x = back < 1 ? line.linear (back) : line.read (back);
            // What enters a new response does so gradually: a sound cut in two would click at each of its echoes.
            feed = std::min (1.0f, feed + 1 / float (fs * 0.01));
            const float g = smooth (feed);
            l[i] = x.l * g; r[i] = x.r * g;
        }
        if (now) engine.process (*now, l, r, n);
        else { std::fill (l, l + n, 0.0f); std::fill (r, r + n, 0.0f); }
        for (int i = 0; i < n; ++i)
        {
            swing = clamp (swing + dswing, 0.0f, 1.0f);
            V x = cut[0].tick ({ l[i], r[i] }, low.next(), 1.41421356f).high;
            x = cut[1].tick (x, high.next(), 1.41421356f).low;
            const float g = gain.next() * smooth (swing);
            l[i] = x.l * g; r[i] = x.r * g;
        }
    }
    Convolver engine;
    DelayLine line;
    Svf cut[2];
    Ramp before, low, high, gain;
    const Impulse* now = nullptr;                // kept alive by the rack until the change is over
    float swing = 0, dswing = 0, feed = 1;
};

class UtilityFx final : public Effect
{
    void prepare (double rate) override { fs = rate; reset(); }
    void clear() noexcept override { for (auto& c : cut) c.clear(); under = {}; }
    int64_t memory() const noexcept override { return int64_t (fs * 0.1); }
    void design (const float* p, float, int n, const FxClock&, const FxCurves*) noexcept override
    {
        const float g = dbToGain (p[UtilGain]), pan = p[UtilPan], w = p[UtilWidth], a = std::min (1.0f, 1 - pan), b = std::min (1.0f, 1 + pan);
        const float il = p[UtilInvertLeft] > 0.5f ? -1.0f : 1.0f, ir = p[UtilInvertRight] > 0.5f ? -1.0f : 1.0f;
        const float same = 0.5f * (1 + w), other = 0.5f * (1 - w);
        // One matrix for polarity, exchange, width, balance and gain: a switch glides through it.
        float m[4] { same * il, other * ir, other * il, same * ir };
        if (p[UtilSwap] > 0.5f) { std::swap (m[0], m[1]); std::swap (m[2], m[3]); }
        const float k = fresh ? 1 : 1 - same::exp (-float (n) / float (fs * 0.004));
        const auto glide = [&] (Ramp& r, float to) { r.to (r.v + (to - r.v) * k, n, fresh); };
        for (int i = 0; i < 4; ++i) glide (matrix[i], m[i] * g * (i < 2 ? a : b));
        glide (mono, p[UtilMono]); glide (direct, p[UtilDc]);
        // At the ends of their course the filters are not there at all.
        glide (lows, p[UtilLow] > 20.01f ? 1.0f : 0.0f); glide (highs, p[UtilHigh] < 19990.0f ? 1.0f : 0.0f);
        monoAt.to (Svf::warp (p[UtilMonoFreq], fs), n, fresh);
        low.to (Svf::warp (p[UtilLow], fs), n, fresh); high.to (Svf::warp (p[UtilHigh], fs), n, fresh);
        slowly = 1 - same::exp (-2 * float (kPi) * 5 / float (fs));
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            V x (l[i], r[i]);
            // The level around which the signal swings
            under = under + (x - under) * slowly;
            x = x - under * direct.next();
            const auto mix = [] (V a, V b, float t) { return a + (b - a) * t; };
            x = mix (x, cut[0].tick (x, low.next(), 1.41421356f).high, lows.next());
            x = mix (x, cut[1].tick (x, high.next(), 1.41421356f).low, highs.next());
            const float side = (x.l - x.r) * 0.5f, mid = (x.l + x.r) * 0.5f, s = side + (cut[2].tick (V (side), monoAt.next(), 1.41421356f).high.l - side) * mono.next();
            x = { mid + s, mid - s };
            const float a = matrix[0].next(), b = matrix[1].next(), c = matrix[2].next(), d = matrix[3].next();
            l[i] = x.l * a + x.r * b; r[i] = x.l * c + x.r * d;
        }
    }
    Ramp matrix[4], mono, direct, lows, highs, monoAt, low, high;
    Svf cut[3];
    V under;
    float slowly = 0;
};

// Cuts the sound into lanes, each with its own modules: see Racks. Fourth-order crossovers, whose lanes
// add up to an all-pass; mid and side add up to what came in.
class SplitterFx final : public Effect
{
public:
    explicit SplitterFx (int lanes, bool sides) : count (lanes), ms (sides) { mixing = Mixing::Own; }
    int lanes() const noexcept override { return count; }
    void divide (const float* l, const float* r, Lanes& to, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const V x (l[i], r[i]);
            V y[3];
            if (ms) { const float m = (x.l + x.r) * 0.5f, s = (x.l - x.r) * 0.5f; y[0] = V (m); y[1] = { s, -s }; }
            else
            {
                constexpr float k = 1.41421356f;
                const float g1 = at[0].next(), g2 = at[1].next();
                const auto a = cut[0].tick (x, g1, k);
                V low = cut[1].tick (a.low, g1, k).low, high = cut[2].tick (a.high, g1, k).high;
                if (count == 2) { y[0] = low; y[1] = high; }
                else
                {
                    const auto b = cut[3].tick (high, g2, k);
                    y[1] = cut[4].tick (b.low, g2, k).low; y[2] = cut[5].tick (b.high, g2, k).high;
                    const auto c = cut[6].tick (low, g2, k); // the low lane turns with the others
                    y[0] = c.low - c.band * k + c.high;
                }
            }
            V sum;
            for (int e = 0; e < count; ++e) { to[e][0][i] = y[e].l; to[e][1][i] = y[e].r; sum += y[e]; }
            whole[0][i] = sum.l; whole[1][i] = sum.r;
        }
    }
    void join (const Lanes& from, float* l, float* r, int n) noexcept override
    {
        float top = 0;
        for (int i = 0; i < n; ++i)
        {
            V sum;
            for (int e = 0; e < count; ++e) sum += V (from[e][0][i], from[e][1][i]) * each[e].next();
            const float a = straight.next(), b = through.next(); // both turned the same way: the mix does not hollow the sound
            l[i] = whole[0][i] * a + sum.l * b; r[i] = whole[1][i] * a + sum.r * b;
            top = std::max (top, peak (sum));
        }
        heard (top);
    }
private:
    void prepare (double rate) override { fs = rate; reset(); }
    void clear() noexcept override { for (auto& c : cut) c.clear(); }
    int64_t memory() const noexcept override { return int64_t (fs * 0.05); }
    void design (const float* p, float mix, int n, const FxClock&, const FxCurves*) noexcept override
    {
        if (! ms) for (int k = 0; k + 1 < count; ++k) at[k].to (Svf::warp (p[k], fs), n, fresh);
        const float* q = p + (ms ? 0 : count - 1);
        const float all = dbToGain (q[count]);
        for (int e = 0; e < count; ++e) each[e].to (dbToGain (q[e]) * all, n, fresh);
        straight.to (1 - mix, n, fresh); through.to (mix, n, fresh);
    }
    void render (float*, float*, int) noexcept override {}
    const int count; const bool ms;
    Svf cut[7];
    Ramp at[2], each[3], straight, through;
    float whole[2][kTick] {};
};
}
std::unique_ptr<Effect> makeShifter() { return std::make_unique<ShifterFx>(); }
std::unique_ptr<Effect> makeConvolution() { return std::make_unique<ConvolutionFx>(); }
std::unique_ptr<Effect> makeUtility() { return std::make_unique<UtilityFx>(); }
std::unique_ptr<Effect> makeSplitter (int lanes, bool sides) { return std::make_unique<SplitterFx> (lanes, sides); }
}
