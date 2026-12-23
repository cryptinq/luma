#include "core/FxParts.h"

namespace luma
{
using namespace FxP;
namespace
{
class FlangerFx final : public Effect
{
    void prepare (double rate) override { fs = rate; line.allocate (int (rate * 0.012) + 8); reset(); }
    void clear() noexcept override { line.clear(); lfo = {}; last = {}; }
    int64_t memory() const noexcept override { return line.longest(); }
    void design (const float* p, float, int n, const FxClock& c, const FxCurves*) noexcept override
    {
        lfo.design (p[FlangerSync] > 0.5f, p[FlangerRate], int (p[FlangerDivision]), n, fs, c);
        depth.to (p[FlangerDepth], n, fresh); feedback.to (p[FlangerFeedback] * 0.97f, n, fresh); phase.to (p[FlangerPhase] / 360, n, fresh);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const double t = lfo.next();
            const float d = depth.next(), f = feedback.next(), p = phase.next(), least = float (fs * 0.0004), span = float (fs * 0.0095) * d;
            const auto back = [&] (float s) { const float u = 0.5f + 0.5f * s; return least + span * u * u; }; // slower where it is short: that is where it is heard
            line.write (V (l[i], r[i]) + vtanh (last * f));
            last = { line.left (back (FxLfo::sine (t))), line.right (back (FxLfo::sine (t + double (p)))) };
            heard (peak (last));
            l[i] = last.l; r[i] = last.r;
        }
    }
    DelayLine line;
    FxLfo lfo;
    V last;
    Ramp depth, feedback, phase;
};

class PhaserFx final : public Effect
{
    static constexpr int most = 16;
    void prepare (double rate) override { fs = rate; reset(); }
    void clear() noexcept override { for (auto& x : s) x = {}; for (auto& w : weight) w = 0; lfo = {}; last = {}; }
    int64_t memory() const noexcept override { return int64_t (fs * 0.6); } // sixteen stages at 16 Hz hold the sound back by a third of a second
    void design (const float* p, float, int n, const FxClock& c, const FxCurves*) noexcept override
    {
        lfo.design (p[PhaserSync] > 0.5f, p[PhaserRate], int (p[PhaserDivision]), n, fs, c);
        depth.to (p[PhaserDepth] * 3, n, fresh); feedback.to (p[PhaserFeedback] * 0.95f, n, fresh); phase.to (p[PhaserPhase] / 360, n, fresh);
        centre.to (same::log2 (p[PhaserFreq]), n, fresh); // in octaves
        // The number of stages changes by a fade between the outputs of the chain.
        const int want = clamp (int (p[PhaserStages]), 2, most);
        for (int k = 0; k < most; ++k) { const float goal = k + 1 == want ? 1.0f : 0.0f; dweight[k] = fresh ? 0 : clamp ((goal - weight[k]) / float (n), -1 / float (fs * 0.005), 1 / float (fs * 0.005)); if (fresh) weight[k] = goal; }
        deepest = want;
        for (int k = 0; k < most; ++k) if (weight[k] > 0 || dweight[k] > 0) deepest = std::max (deepest, k + 1);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const double t = lfo.next();
            const float d = depth.next(), f = feedback.next(), p = phase.next(), c = centre.next();
            const auto coef = [&] (float x) { const float g = std::tan (float (kPi) * clamp (same::exp2 (c + d * x), 16.0f, float (fs) * 0.45f) / float (fs)); return (g - 1) / (g + 1); };
            const V a (coef (FxLfo::sine (t)), coef (FxLfo::sine (t + double (p))));
            V x = V (l[i], r[i]) + vtanh (last * f), y;
            for (int k = 0; k < deepest; ++k)
            {
                const V o = a * x + s[k]; // first-order all-pass
                s[k] = x - a * o;
                x = o;
                weight[k] = clamp (weight[k] + dweight[k], 0.0f, 1.0f);
                y += x * smooth (weight[k]);
            }
            last = y;
            heard (peak (y));
            l[i] = y.l; r[i] = y.r;
        }
    }
    V s[most], last;
    float weight[most] {}, dweight[most] {};
    int deepest = 6;
    FxLfo lfo;
    Ramp depth, feedback, phase, centre;
};

class ChorusFx final : public Effect
{
    void prepare (double rate) override { fs = rate; line.allocate (int (rate * 0.05) + 8); reset(); }
    void clear() noexcept override { line.clear(); lfo = {}; last = {}; low.s = {}; }
    int64_t memory() const noexcept override { return line.longest(); }
    void design (const float* p, float, int n, const FxClock& c, const FxCurves*) noexcept override
    {
        lfo.design (p[ChorusSync] > 0.5f, p[ChorusRate], int (p[ChorusDivision]), n, fs, c);
        first.to (p[ChorusDelay1] * float (fs), n, fresh); second.to (p[ChorusDelay2] * float (fs), n, fresh);
        depth.to (p[ChorusDepth] * float (fs) * 0.012f, n, fresh); feedback.to (p[ChorusFeedback] * 0.95f * 0.7071f, n, fresh); // the two delays of a side may agree
        cut.to (OnePole::coef (p[ChorusFilter], fs), n, fresh);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const double t = lfo.next();
            const float a = first.next(), b = second.next(), d = depth.next(), f = feedback.next();
            const auto back = [&] (float base, double p) { return 1 + base + d * (0.5f + 0.5f * FxLfo::sine (t + p)); };
            line.write (V (l[i], r[i]) + vtanh (last * f));
            // Four voices: two delays on each side, a quarter of a turn apart.
            const V y = V (line.left (back (a, 0)) + line.left (back (b, 0.25)), line.right (back (a, 0.5)) + line.right (back (b, 0.75))) * 0.7071f;
            last = low.tick (y, cut.next());
            heard (peak (last));
            l[i] = last.l; r[i] = last.r;
        }
    }
    DelayLine line;
    FxLfo lfo;
    OnePole low;
    V last;
    Ramp first, second, depth, feedback, cut;
};

// Many slightly detuned copies, then four lines in opposite phase that open the image and vanish in mono.
class SwarmFx final : public Effect
{
    static constexpr int most = 7;
    void prepare (double rate) override { fs = rate; line.allocate (int (rate * 0.12) + 8); wide.allocate (int (rate * 0.06) + 8); reset(); }
    void clear() noexcept override { line.clear(); wide.clear(); place(); for (auto& g : level) g = 0; notes = 0; duck = 1; restart = false; }
    void place() noexcept { for (int v = 0; v < most; ++v) phase[v] = v * 0.618034 - std::floor (v * 0.618034); }
    int64_t memory() const noexcept override { return line.longest() + wide.longest(); }
    void design (const float* p, float, int n, const FxClock& c, const FxCurves*) noexcept override
    {
        const int want = int (p[SwarmVoices]);
        const float slope = 1 / float (fs * 0.005);
        for (int v = 0; v < most; ++v)
        {
            const float goal = v < want ? 1.0f : 0.0f;
            dlevel[v] = fresh ? 0 : clamp ((goal - level[v]) / float (n), -slope, slope);
            if (fresh) level[v] = goal;
            // A triangle on the delay is a constant detuning, up then down.
            speed[v] = double (p[SwarmRate]) * (1 + 0.13 * v) / fs;
        }
        if (p[SwarmRetrigger] > 0.5f && ! fresh && c.notes != notes) restart = true;
        notes = c.notes;
        if (restart && duck <= 0) { place(); restart = false; }
        dduck = (restart ? -1.0f : 1.0f) / float (fs * 0.002);
        const float cents = p[SwarmDetune] * p[SwarmDetune] * 100;
        // Depth in samples so that the slope is the wanted detuning, within what the line can hold.
        depth.to (std::min (float (fs) * 0.05f, float (cents * 0.00057762 * fs / (4 * double (p[SwarmRate])))), n, fresh);
        amount.to (p[SwarmMix], n, fresh); open.to (p[SwarmWide], n, fresh); size.to (float (fs) * (0.002f + 0.012f * p[SwarmSize]), n, fresh);
        const float gain = want > 0 ? 1 / std::sqrt (float (want)) : 1;
        norm.to (fresh ? gain : norm.v + (gain - norm.v) * std::min (1.0f, float (n) / float (fs * 0.004)), n, fresh);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const V in (l[i], r[i]);
            line.write (in);
            const float d = depth.next(), m = amount.next(), g = norm.next();
            duck = clamp (duck + dduck, 0.0f, 1.0f);
            V sum;
            for (int v = 0; v < most; ++v)
            {
                level[v] = clamp (level[v] + dlevel[v], 0.0f, 1.0f);
                phase[v] += speed[v]; phase[v] -= std::floor (phase[v]);
                if (level[v] <= 0) continue;
                const float back = 8 + float (v) * 3 + d * (1 + FxLfo::triangle (phase[v])), side = most > 1 ? (v % 2 ? 1.0f : -1.0f) * (0.4f + 0.6f * float (v) / (most - 1)) : 0;
                const V y = line.read (back);
                sum += V (y.l * (1 - std::max (0.0f, side)), y.r * (1 - std::max (0.0f, -side))) * smooth (level[v]);
            }
            V y = in * (1 - m) + sum * (g * m * smooth (duck) * 1.2f);
            wide.write (V ((y.l + y.r) * 0.5f));
            const float w = open.next(), s = size.next();
            const float side = (wide.left (s) - wide.left (s * 1.61f) + wide.left (s * 2.33f) - wide.left (s * 3.07f)) * 0.5f * w;
            l[i] = y.l + side; r[i] = y.r - side;
        }
    }
    DelayLine line, wide;
    double phase[most] {}, speed[most] {};
    float level[most] {}, dlevel[most] {}, duck = 1, dduck = 0;
    uint32_t notes = 0;
    bool restart = false;
    Ramp depth, amount, open, size, norm;
};
}
std::unique_ptr<Effect> makeFlanger() { return std::make_unique<FlangerFx>(); }
std::unique_ptr<Effect> makePhaser() { return std::make_unique<PhaserFx>(); }
std::unique_ptr<Effect> makeChorus() { return std::make_unique<ChorusFx>(); }
std::unique_ptr<Effect> makeSwarm() { return std::make_unique<SwarmFx>(); }
}
