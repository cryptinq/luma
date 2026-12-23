#include "core/PostWarp.h"
#include "core/Shaper.h"

namespace houle
{
using M = WarpMode;
void PostWarp::clear() noexcept
{
    for (auto& s : slots) { for (auto& c : s.state) c[0] = c[1] = 0; s.hold[0] = s.hold[1] = s.mean[0] = s.mean[1] = s.slow = 0; s.clock = 1; }
    own = held = 0;
}

void PostWarp::step (const WarpSettings& to, float frequency, float side, int samples, bool jump) noexcept
{
    int want[2];
    for (int s = 0; s < 2; ++s) want[s] = fits (to.mode[s]) ? to.mode[s] : int (M::Off);
    // Another mode: silence first, within 3 ms, as for a wavetable.
    const bool other = want[0] != mode[0] || want[1] != mode[1], swap = other && (jump || gate <= 0);
    if (swap) { mode[0] = want[0]; mode[1] = want[1]; clear(); }
    if (jump) { gate = 1; clear(); }
    dgate = float ((other && ! swap ? -1 : 1) / (rate * 0.003));
    const float w = 1.0f / float (samples);
    for (int s = 0; s < 2; ++s)
    {
        const int m = mode[s];
        if (m == M::Off) continue;
        auto& g = slots[s];
        const float amount = clamp (to.amount[s] + to.spread * 0.5f * side, 0.0f, 1.0f), var = clamp (to.var[s], 0.0f, 1.0f);
        const auto c = warpCoef (m, amount, double (frequency), rate);
        std::array<float, size> goal { c.k, c.c, c.offset, 0, 0, 0, 0 };
        if (m == M::LowPass || m == M::HighPass) { const float damp = lerp (1.41421356f, 0.06f, var), t = c.k, a = 1 / (1 + t * (t + damp)); goal = { c.k, 1, 0, damp, a, t * a, t * t * a }; }
        for (size_t i = 0; i < size; ++i) { if (jump || swap) { g.now[i] = goal[i]; g.d[i] = 0; } else g.d[i] = (goal[i] - g.now[i]) * w; }
    }
}

void PostWarp::before (float* faster, float* ahead, int n, const Mods& mods) noexcept
{
    std::fill (faster, faster + n, 1.0f); std::fill (ahead, ahead + n, 0.0f);
    const float slow = float (12 / rate);
    for (int s = 0; s < 2; ++s)
    {
        if (! place (mode[s])) continue;
        auto& g = slots[s];
        for (int i = 0; i < n; ++i)
        {
            const float m = mods[size_t (s)] ? mods[size_t (s)][i] : own, k = g.now[K] + g.d[K] * float (i + 1);
            if (mode[s] >= M::Pd) ahead[i] += k * m;
            else { g.slow += (m - g.slow) * slow; faster[i] += k * (m - g.slow); } // a constant would put the note out of tune
        }
    }
}

void PostWarp::after (float* l, float* r, int n, const Mods& mods) noexcept
{
    float* const x[2] { l, r };
    for (int s = 0; s < 2; ++s)
    {
        const int m = mode[s];
        if (m == M::Off) continue;
        auto& g = slots[s];
        const auto at = [&] (int c, int i) { return g.now[size_t (c)] + g.d[size_t (c)] * float (i + 1); };
        if (m == M::LowPass || m == M::HighPass)
            for (int i = 0; i < n; ++i)
            {
                const float a1 = at (A1, i), a2 = at (A2, i), a3 = at (A3, i), damp = at (Damp, i);
                for (int e = 0; e < 2; ++e)
                {
                    auto* z = g.state[e];
                    const float v = x[e][i] - z[1], bp = z[0] * a1 + v * a2, lp = z[1] + z[0] * a2 + v * a3;
                    z[0] = 2 * bp - z[0]; z[1] = 2 * lp - z[1];
                    x[e][i] = m == M::LowPass ? lp : x[e][i] - damp * bp - lp;
                }
            }
        else if (m == M::Downsample)
            for (int i = 0; i < n; ++i)
            {
                if ((g.clock += at (K, i)) >= 1) { g.clock -= std::floor (g.clock); g.hold[0] = l[i]; g.hold[1] = r[i]; }
                l[i] = g.hold[0]; r[i] = g.hold[1];
            }
        else if (M::isShaper (m))
        {
            const auto shape = Shaper (m - M::Tube);
            const bool uneven = shape == Shaper::Tube || shape == Shaper::Rectify || shape == Shaper::Lopsided;
            const float slow = float (30 / rate);
            for (int i = 0; i < n; ++i)
                for (int e = 0; e < 2; ++e)
                {
                    float v = (shapeSample (shape, x[e][i] * at (K, i)) - at (Offset, i)) * at (Gain, i);
                    if (uneven) { g.mean[e] += (v - g.mean[e]) * slow; v -= g.mean[e]; }
                    x[e][i] = v;
                }
        }
        else if (m >= M::Am)
        {
            const float half = m < M::Rm ? 0.5f : 1.0f;
            for (int i = 0; i < n; ++i) { const float k = at (K, i), v = mods[size_t (s)] ? mods[size_t (s)][i] : own, q = 1 - half * k + half * k * v; l[i] *= q; r[i] *= q; }
        }
    }
    for (auto& g : slots) for (size_t i = 0; i < size; ++i) g.now[i] += g.d[i] * float (n);
    if (n > 0) { const float y = clamp (0.5f * (l[n - 1] + r[n - 1]), -2.0f, 2.0f); own = 0.5f * (y + held); held = y; }
    if (gate < 1 || dgate < 0)
        for (int i = 0; i < n; ++i) { gate = clamp (gate + dgate, 0.0f, 1.0f); const float q = gate * gate * (3 - 2 * gate); l[i] *= q; r[i] *= q; }
}
}
