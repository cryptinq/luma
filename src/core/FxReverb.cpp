#include "core/FxParts.h"

namespace luma
{
using namespace FxP;
namespace
{
// A network of eight delay lines that feed each other. The five characters differ by their lengths,
// by what happens before the network (first echoes, diffusion) and by what happens in the loop.
class ReverbFx final : public Effect
{
public:
    ReverbFx() { mixing = Mixing::Send; }
private:
    enum Kind { Plate, Hall, Vintage, Abyss, Fog };
    static constexpr int lines = 8, stages = 6;
    struct Character { float least, most; float spread[lines]; float diffusion, smear, early, bright; };
    static const Character& character (int k) noexcept
    {
        // least and most: milliseconds, the longest line at the two ends of Size. smear: length of the diffusion, in milliseconds.
        static constexpr Character all[] = {
            { 12, 70, { 0.361f, 0.443f, 0.519f, 0.607f, 0.701f, 0.797f, 0.899f, 1.0f }, 0.70f, 9, 0.0f, 1.0f },
            { 30, 170, { 0.421f, 0.503f, 0.587f, 0.659f, 0.743f, 0.827f, 0.911f, 1.0f }, 0.62f, 23, 0.5f, 0.8f },
            { 22, 110, { 0.299f, 0.347f, 0.461f, 0.557f, 0.683f, 0.761f, 0.887f, 1.0f }, 0.50f, 14, 0.7f, 0.35f },
            { 40, 210, { 0.387f, 0.479f, 0.571f, 0.641f, 0.733f, 0.821f, 0.907f, 1.0f }, 0.68f, 40, 0.0f, 0.9f },
            { 60, 260, { 0.503f, 0.577f, 0.647f, 0.719f, 0.787f, 0.857f, 0.929f, 1.0f }, 0.78f, 120, 0.0f, 0.7f } };
        return all[clamp (k, 0, 4)];
    }
    void prepare (double rate) override
    {
        fs = rate;
        for (auto& d : net) d.allocate (int (rate * 0.3));
        for (auto& d : diffuser) d.allocate (int (rate * 0.14));
        before.allocate (int (rate * 0.62));
        shifter.allocate (int (rate * 0.14));
        reset();
    }
    void clear() noexcept override
    {
        for (auto& d : net) d.clear();
        for (auto& d : diffuser) d.clear();
        for (auto& s : damp) s = {};
        for (auto& s : dc) s = {};
        before.clear(); shifter.clear(); low.s = high.s = high2.s = {};
        kind = -1; open = 1; turn = 0; for (int i = 0; i < lines; ++i) phase[i] = 0.127 * i;
        shift = 0; crush = {}; held = {}; tick = 0;
    }
    int64_t memory() const noexcept override { return int64_t (fs * (0.32 + 0.62 + 0.15)); }
    void design (const float* p, float, int n, const FxClock&, const FxCurves*) noexcept override
    {
        const int want = int (p[ReverbKind]);
        slow = float (2 * kPi * 4.6 / fs);
        if (kind < 0) kind = want;
        // Another character: the old one closes, everything is forgotten, the new one opens.
        const bool other = want != kind;
        if (other && open <= 0)
        {
            const int keep = want; const auto wasFresh = fresh;
            clear(); kind = keep; open = 0; fresh = wasFresh;
            settle = true;
        }
        dopen = (want != kind ? -1.0f : 1.0f) / float (fs * 0.008);
        const bool snap = fresh || settle;
        const auto& c = character (kind);
        const float longest = c.least + (c.most - c.least) * p[ReverbSize];
        const float k = 1 - same::exp (-float (n) / float (fs * 0.15)); // the walls move slowly
        for (int i = 0; i < lines; ++i)
        {
            const float to = longest * c.spread[i] * 0.001f * float (fs);
            length[i].to (snap ? to : length[i].v + (to - length[i].v) * k, n, snap);
            // -60 dB after Decay.
            loop[i].to (same::pow (10.0f, -3 * length[i].v / (float (fs) * p[ReverbDecay])), n, snap);
        }
        pre.to (snap ? p[ReverbPre] * float (fs) : pre.v + (p[ReverbPre] * float (fs) - pre.v) * k, n, snap);
        // Damping: what the walls take from the top, on each turn.
        const float top = 18000 * same::pow (0.045f, p[ReverbDamp]) * (0.4f + 0.6f * c.bright);
        soft.to (OnePole::coef (top, fs), n, snap);
        // The diffusion rings by itself: it must stop before the room does.
        const float widest = std::min (c.smear, -500 * p[ReverbDecay] * same::log10 (c.diffusion) / 3) * 0.001f * float (fs);
        smear.to (snap ? widest : smear.v + (widest - smear.v) * k, n, snap);
        cutLow.to (OnePole::coef (p[ReverbLowCut], fs), n, snap); cutHigh.to (OnePole::coef (p[ReverbHighCut], fs), n, snap);
        width.to (p[ReverbWidth], n, snap);
        depth.to (p[ReverbDepth] * float (fs) * (kind == Fog ? 0.0022f : 0.0011f), n, snap);
        dphase = double (p[ReverbRate]) / fs;
        settle = false;
    }
    void render (float* l, float* r, int n) noexcept override
    {
        const auto& c = character (kind);
        const float ms = 0.001f * float (fs);
        static constexpr float place[stages] = { 0.137f, 0.211f, 0.379f, 0.557f, 0.773f, 1.0f };
        for (int i = 0; i < n; ++i)
        {
            open = clamp (open + dopen, 0.0f, 1.0f);
            const float d = depth.next(), a = soft.next(), w = width.next(), cl = cutLow.next(), ch = cutHigh.next(), pr = pre.next();
            before.write (V (l[i], r[i]) * open);
            V x = before.read (pr + 1);
            if (kind == Vintage)
            {
                // Its converters were slow and coarse.
                crush = crush + (x - crush) * std::min (1.0f, 2 * float (kPi) * 9000 / float (fs));
                if ((tick += 24000 / fs) >= 1) { tick -= 1; held = { std::round (crush.l * 2048) / 2048, std::round (crush.r * 2048) / 2048 }; }
                x = held;
            }
            V early;
            const float spread = smear.next();
            if (c.early > 0)
                for (int e = 0; e < 5; ++e)
                {
                    static constexpr float at[] = { 7.1f, 13.7f, 19.3f, 29.9f, 41.3f }, gain[] = { 0.8f, 0.66f, 0.55f, 0.43f, 0.33f };
                    const V q = before.linear (pr + 2 + at[e] * ms * (0.5f + 0.012f * length[7].v / ms));
                    early += (e % 2 ? V (q.r, q.l) : q) * gain[e];
                }
            for (int s = 0; s < stages; ++s) // all-passes: they thicken the attack without colouring it
            {
                const float back = spread * place[s];
                const V old = diffuser[s].linear (back), y = old - x * c.diffusion;
                diffuser[s].write (x + y * c.diffusion);
                x = y;
            }
            if (kind == Abyss)
            {
                // An octave above, taken from the loop: each turn climbs.
                const float span = 0.11f * float (fs);
                shift += 1 / double (span); if (shift >= 1) shift -= 1;
                const float q = float (shift), q2 = q < 0.5f ? q + 0.5f : q - 0.5f;
                const float g1 = std::sin (float (kPi) * q), g2 = std::sin (float (kPi) * q2);
                x += (shifter.read (2 + span * (1 - q)) * (g1 * g1) + shifter.read (2 + span * (1 - q2)) * (g2 * g2)) * 0.42f;
            }
            // The lines, their losses, then a reflection that sends each one into all the others.
            float y[lines], sum = 0;
            for (int k = 0; k < lines; ++k)
            {
                phase[k] += dphase * (0.7 + 0.1 * k); if (phase[k] >= 1) phase[k] -= 1;
                const float back = std::max (4.0f, length[k].next() + d * FxLfo::sine (phase[k]));
                const float v = net[k].left (back) * loop[k].next();
                damp[k] += (v - damp[k]) * a;
                dc[k] += (damp[k] - dc[k]) * slow;
                y[k] = damp[k] - dc[k];
                sum += y[k];
            }
            sum *= 2.0f / lines;
            float top = 0;
            for (int k = 0; k < lines; ++k)
            {
                const float in = (k % 2 ? x.r : x.l) * (k % 4 < 2 ? 0.5f : -0.5f) + y[k] - sum;
                net[k].write (V (in));
                top = std::max (top, std::fabs (in));
            }
            heard (top * 0.5f);
            V out (y[0] - y[2] + y[4] - y[6], y[1] - y[3] + y[5] - y[7]);
            out = out * 0.75f;
            if (kind == Abyss) shifter.write (out);
            out += early * c.early;
            low.tick (out, cl); out = out - low.s;
            out = high2.tick (high.tick (out, ch), ch);
            const float mid = (out.l + out.r) * 0.5f, side = (out.l - out.r) * 0.5f * w;
            l[i] = (mid + side) * open; r[i] = (mid - side) * open;
        }
    }
    DelayLine net[lines], diffuser[stages], before, shifter;
    float damp[lines] {}, dc[lines] {};
    double phase[lines] {}, dphase = 0, shift = 0, tick = 0;
    OnePole low, high, high2;
    V crush, held;
    Ramp length[lines], loop[lines], pre, smear, soft, cutLow, cutHigh, width, depth;
    float slow = 0;                              // removes the offset inside the loop
    int kind = -1, turn = 0;
    float open = 1, dopen = 0;
    bool settle = false;
};
}
std::unique_ptr<Effect> makeReverb() { return std::make_unique<ReverbFx>(); }
}
