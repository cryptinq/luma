#include "core/FxParts.h"

namespace houle
{
using namespace FxP;
namespace
{
class DelayFx final : public Effect
{
public:
    DelayFx() { mixing = Mixing::Send; }
private:
    static constexpr double longest = 6; // seconds
    void prepare (double rate) override { fs = rate; line.allocate (int (rate * longest) + 16); tap.allocate (int (rate * longest) + 16); reset(); }
    void clear() noexcept override { line.clear(); tap.clear(); svf.clear(); mode = -1; swing = 1; }
    int64_t memory() const noexcept override { return int64_t (std::max (left.v, right.v)) + (mode == 2 ? int64_t (left.v) : 0) + int64_t (fs * 0.1); }
    void design (const float* p, float, int n, const FxClock& c, const FxCurves*) noexcept override
    {
        const auto time = [&] (int free, int division, int offset)
        {
            double s = (p[DelaySync] > 0.5f ? fxDivisionBeats (int (p[division]) + delayDivisions) * 60 / c.bpm : double (p[free])) * double (p[offset]);
            while (s > longest) s /= 2; // a very slow tempo: it stays in time
            return clamp (float (s * fs), 4.0f, float (fs * longest));
        };
        const bool link = p[DelayLink] > 0.5f;
        const float l = time (DelayLeft, DelayDivLeft, DelayOffLeft), r = link ? l : time (DelayRight, DelayDivRight, DelayOffRight);
        // The heads slide to their new place, as on a tape.
        const float k = 1 - std::exp (-float (n) / float (fs * 0.06));
        const auto slide = [&] (Ramp& x, float to) { x.to (fresh || std::fabs (to - x.v) < 0.5f ? to : x.v + (to - x.v) * k, n, fresh); };
        slide (left, l); slide (right, r);
        const int want = int (p[DelayMode]);
        if (mode < 0) mode = want;
        if (want != mode && swing <= 0) { mode = want; line.clear(); tap.clear(); }
        dswing = (want != mode ? -1.0f : 1.0f) / float (fs * 0.005);
        feedback.to (p[DelayFeedback], n, fresh);
        warp.to (Svf::warp (p[DelayFreq], fs), n, fresh); damp.to (1 / p[DelayQ], n, fresh);
        fine.to (p[DelayHq], n, fresh);
    }
    V filtered (V x) noexcept { const float k = damp.next(); return svf.tick (x, warp.next(), k).band * k; }
    // HQ: a longer reading, that keeps the top of the sound when the delay is not a whole number of samples.
    float head (const DelayLine& d, float back, bool isRight, float hq) const noexcept
    {
        float y = 0;
        if (hq < 1) { const int i = int (back); const float f = back - float (i); const V a = d.at (i), b = d.at (i + 1); y += (1 - hq) * (isRight ? a.r + (b.r - a.r) * f : a.l + (b.l - a.l) * f); }
        if (hq > 0)
        {
            // Lagrange, six points.
            const int i = int (back); const float t = back - float (i);
            const float a = t + 2, b = t + 1, c = t, e = t - 1, g = t - 2, h = t - 3;
            const float w[] = { -b * c * e * g * h / 120, a * c * e * g * h / 24, -a * b * e * g * h / 12, a * b * c * g * h / 12, -a * b * c * e * h / 24, a * b * c * e * g / 120 };
            float s = 0;
            for (int j = 0; j < 6; ++j) { const V v = d.at (i - 2 + j); s += w[j] * (isRight ? v.r : v.l); }
            y += hq * s;
        }
        return y;
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const float a = left.next(), b = right.next(), f = feedback.next(), hq = fine.next();
            swing = clamp (swing + dswing, 0.0f, 1.0f);
            const V in (l[i] * swing, r[i] * swing);
            V out;
            // What was written last is one sample old: the head is one sample closer.
            if (mode == 0)
            {
                out = { head (line, a - 1, false, hq), head (line, b - 1, true, hq) };
                line.write (filtered (in + out * f));
            }
            else if (mode == 1)
            {
                // Everything enters on the left, then goes from one side to the other.
                out = { head (line, a - 1, false, hq), head (line, b - 1, true, hq) };
                line.write (filtered ({ (in.l + in.r) * 0.5f + out.r * f, out.l }));
            }
            else
            {
                // A first tap, alone; the repeats start from it.
                const V first (head (tap, a - 1, false, hq), head (tap, a - 1, true, hq));
                const V repeats (head (line, b - 1, false, hq), head (line, b - 1, true, hq));
                tap.write (filtered (in));
                line.write (first * 0.7071f + repeats * f);
                out = first + repeats;
            }
            heard (peak (out) * (f > 0 || mode != 0 ? 1.0f : 0.0f));
            l[i] = out.l * swing; r[i] = out.r * swing;
        }
    }
    DelayLine line, tap;
    Svf svf;
    Ramp left, right, feedback, warp, damp, fine;
    int mode = -1;
    float swing = 1, dswing = 0;
};
}
std::unique_ptr<Effect> makeDelay() { return std::make_unique<DelayFx>(); }
}
