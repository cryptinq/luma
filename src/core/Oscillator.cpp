#include "core/Oscillator.h"
#include "core/Kernels.h"
#include "core/Shaper.h"
#include <vector>

namespace luma
{
UnisonLayout layoutUnison (const UnisonSettings& s) noexcept
{
    UnisonLayout o;
    const int n = o.voices = clamp (s.voices, 1, kMaxUnison);
    // Fixed draws: a patch sounds the same each time it is loaded.
    static constexpr float draws[kMaxUnison] = { -0.93f, 0.71f, -0.38f, 0.97f, 0.12f, -0.64f, 0.45f, -0.15f, 0.83f, -0.79f, 0.29f, -0.51f, 0.58f, -0.24f, 0.05f, -1.0f };
    const float centreGain = std::min (1.0f, (1 - s.blend) * 4), sideGain = std::min (1.0f, s.blend / 0.75f);
    float power = 0;
    for (int u = 0; u < n; ++u)
    {
        const float x = n == 1 ? 0 : 2 * float (u) / float (n - 1) - 1; // -1 .. 1
        const float a = std::fabs (x), sign = x < 0 ? -1.0f : 1.0f;
        float d = x;
        switch (s.law)
        {
            case Detune::Linear: break;
            case Detune::Super:  d = sign * a * (0.45f + 0.55f * a * a); break; // dense in the middle, uneven beatings
            case Detune::Exp:    d = sign * (same::exp2 (4 * a) - 1) / 15; break;
            case Detune::Inv:    d = sign * same::log2 (1 + 15 * a) / 4; break;
            case Detune::Random: d = n == 1 ? 0 : draws[u]; break;
        }
        const bool centre = u == (n - 1) / 2 || u == n / 2;
        o.semis[u] = d * s.detune * s.range * 0.5f;
        o.side[u] = x;
        // Neighbours in pitch go to opposite sides, and so do the two voices of a mirrored pair.
        const int pair = std::min (u, n - 1 - u);
        o.pan[u] = sign * (pair & 1 ? -1.0f : 1.0f) * a * s.width;
        o.gain[u] = n <= 2 || ! centre ? (n <= 2 ? 1.0f : sideGain) : centreGain;
        switch (s.stack)
        {
            case Stack::Off: break;
            case Stack::Octave1: o.semis[u] += float (u % 2) * 12; break;
            case Stack::Octave2: o.semis[u] += float (u % 3) * 12; break;
            case Stack::Fifth1:  { constexpr float t[] = { 0, 7, 12 }; o.semis[u] += t[u % 3]; break; }
            case Stack::Fifth2:  { constexpr float t[] = { 0, 7, 12, 19, 24 }; o.semis[u] += t[u % 5]; break; }
            case Stack::CentreDown12: if (centre) o.semis[u] -= 12; break;
            case Stack::CentreDown24: if (centre) o.semis[u] -= 24; break;
        }
        power += o.gain[u] * o.gain[u];
    }
    const float norm = power > 0 ? 1 / std::sqrt (power) : 0;
    for (int u = 0; u < n; ++u)
    {
        o.gain[u] *= norm;
        const float a = (o.pan[u] + 1) * float (kPi / 4), g = o.gain[u] * 1.41421356f; // equal power, 0 dB in the middle
        o.left[u] = g * std::cos (a); o.right[u] = g * std::sin (a);
    }
    return o;
}

void WavetableOsc::start (float phase, float random, Random& rnd) noexcept
{
    for (auto& p : phases)
    {
        const double x = double (phase) + double (random) * double (rnd.uni());
        p = uint32_t ((x - std::floor (x)) * 4294967296.0);
    }
    fresh = true; count = 0;
}

// The coefficients of the two slots for one voice, to be reached at the end of the step.
void WavetableOsc::designStages (int u, const OscTargets& to, int samples, bool jump) noexcept
{
    const float w = 1.0f / float (samples);
    for (int s = 0; s < 2; ++s)
    {
        const int m = mode[s];
        if (m == WarpMode::Off) continue;
        auto& g = stages[u][s];
        const float amount = clamp (to.warp.amount[s] + to.warp.spread * 0.5f * lanes[u].side, 0.0f, 1.0f), var = clamp (to.warp.var[s], 0.0f, 1.0f);
        const bool filter = m == WarpMode::LowPass || m == WarpMode::HighPass;
        if (amount != g.amount || var != g.wantedVar || (filter && to.frequency != g.frequency))
        {
            g.amount = amount; g.wantedVar = var; g.frequency = to.frequency;
            // Without spread, all the voices share what the first one computed.
            const auto& first = stages[0][s];
            if (u > 0 && first.amount == amount && first.wantedVar == var && first.frequency == to.frequency) g.goal = first.goal;
            else
            {
                const auto c = warpCoef (m, amount, double (to.frequency), rate);
                g.goal = { c.k, c.c, c.offset, var, 0, 0, 0 };
                if (filter)
                {
                    const float damp = lerp (1.41421356f, 0.06f, var), t = c.k, a1 = 1 / (1 + t * (t + damp));
                    g.goal = { damp, 1, 0, var, a1, t * a1, t * t * a1 };
                }
            }
        }
        for (int i = 0; i < Stage::size; ++i)
        {
            if (jump) { g.now[size_t (i)] = g.goal[size_t (i)]; g.d[size_t (i)] = 0; }
            else g.d[size_t (i)] = (g.goal[size_t (i)] - g.now[size_t (i)]) * w;
        }
    }
}

void WavetableOsc::step (const Wavetable& t, const UnisonLayout& u, const OscTargets& to, int samples) noexcept
{
    held = false;
    const float k = 1.0f / float (samples);
    const int last = t.frames() - 1, want = to.on ? u.voices : 0;
    const double fadeLength = rate * 0.005;
    if (fresh) { count = wanted = want; glideAt = fadeLength; }
    else if (glideAt >= fadeLength) count = wanted;
    const int before = fresh ? 0 : count;

    // Another mode is wanted: silence first, within 3 ms.
    // Those made for spectra do nothing here, whoever asks for them.
    const auto asked = [&] (int s) { return WarpMode::isSpectral (to.warp.mode[s]) ? int (WarpMode::Off) : to.warp.mode[s]; };
    const bool other = asked (0) != mode[0] || asked (1) != mode[1];
    const bool swap = other && (fresh || gate <= 0);
    if (swap)
    {
        for (int s = 0; s < 2; ++s) mode[s] = asked (s);
        for (auto& v : stages) for (auto& g : v) { g.clear(); g.amount = -1; }
        for (auto& x : echo) x = 0;
    }
    if (fresh || swap) for (auto& x : heldEcho) x = 0;
    if (fresh) { gate = 1; for (auto& v : stages) for (auto& g : v) g.clear(); for (auto& x : echo) x = 0; }
    dgate = float ((other && ! swap ? -1 : 1) / (rate * 0.003));
    if (want != wanted)
    {
        for (int i = 0; i < kMaxUnison; ++i) { auto& v = lanes[i]; v.fromL = i < count ? v.gl : 0; v.fromR = i < count ? v.gr : 0; v.fromM = i < count ? v.gm : 0; }
        count = std::max (count, want); wanted = want; glideAt = 0;
    }
    const float x01 = glideAt >= fadeLength ? 1.0f : float (std::min (1.0, (glideAt + samples) / fadeLength)), blend = x01 * x01 * (3 - 2 * x01);
    for (int i = 0; i < count; ++i)
    {
        auto& v = lanes[i];
        float gl = 0, gr = 0, gm = 0;
        if (i < u.voices)
        {
            v.semis = u.semis[i]; v.side = u.side[i];
            if (i < want) { gl = u.left[i]; gr = u.right[i]; gm = u.gain[i]; }
        }
        v.gl = blend >= 1 ? gl : lerp (v.fromL, gl, blend);
        v.gr = blend >= 1 ? gr : lerp (v.fromR, gr, blend);
        v.gm = blend >= 1 ? gm : lerp (v.fromM, gm, blend);
        const double f = clamp (double (to.frequency) * double (v.semis == 0 ? 1.0f : semitones (v.semis)) / rate, 0.0, 0.49);
        const int32_t inc = int32_t (f * 4294967296.0);
        const float l = to.left * v.gl, r = to.right * v.gr;
        float pos = clamp (to.position + 0.5f * to.positionSpread * v.side, 0.0f, float (last));
        if (! to.smooth) pos = std::floor (pos + 0.5f);
        if (fresh || i >= before)
        {
            v.inc = inc; v.dinc = 0; v.pos = pos; v.dpos = 0;
            v.l = fresh ? l : 0; v.r = fresh ? r : 0; v.dl = (l - v.l) * k; v.dr = (r - v.r) * k;
        }
        else
        {
            v.pos = std::min (v.pos, float (last)); // the table may have become shorter
            v.dinc = int32_t ((int64_t (inc) - v.inc) / samples);
            if (v.dinc == 0) v.inc = inc;
            v.dl = (l - v.l) * k; v.dr = (r - v.r) * k; v.dpos = (pos - v.pos) * k;
        }
        const bool born = fresh || i >= before;
        if (born) v.m = fresh ? v.gm : 0;
        v.dm = (v.gm - v.m) * k;
        designStages (i, to, samples, born || swap);
        // Highest level whose harmonics all stay under half the (oversampled) rate. The content of
        // the next one still covers the audible range, so passing from one to the other is not heard.
        // Chosen for the whole step: the host's blocks must not change it.
        const int32_t highest = std::max ({ v.inc, inc, 1 });
        if (highest == v.highest) continue;
        v.highest = highest;
        const float x = same::log2 (float (highest) * (1023 * 2.0f / 4294967296.0f)) + 0.02f;
        v.level = clamp (int (std::ceil (x)), 0, Wavetable::levels - 1);
        v.fade = v.level >= Wavetable::levels - 1 ? 0 : std::max (0.0f, (x - float (v.level - 1) - 0.9f) * 10);
    }
    fresh = false;
}

void WavetableOsc::lane (const Wavetable& t, int u, float* out, int n) noexcept
{
    auto& v = lanes[u];
    uint32_t ph[kMaxSegment];
    uint32_t p = phases[u];
    int32_t inc = v.inc;
    for (int i = 0; i < n; ++i) { ph[i] = p; p += uint32_t (inc); inc += v.dinc; }
    phases[u] = p;

    v.inc = inc;

    const auto& k = kernels();
    const int last = t.frames() - 1;
    for (int i = 0; i < n;)
    {
        // Runs that stay between two neighbouring images.
        const int a = clamp (v.dpos < 0 ? int (std::ceil (v.pos)) - 1 : int (v.pos), 0, last);
        const int b = std::min (a + 1, last);
        int len = n - i;
        if (v.dpos != 0)
        {
            const float room = v.dpos > 0 ? float (a + 1) - v.pos : v.pos - float (a);
            len = std::min (len, std::max (1, int (room / std::fabs (v.dpos)) + 1));
        }
        const float w = v.pos - float (a);
        const auto read = [&] (int frame, float g, float dg)
        {
            if (g == 0 && dg == 0) return;
            if (v.fade < 1) k.readRow (t.row (frame, v.level), Wavetable::bits (v.level), ph + i, g * (1 - v.fade), dg * (1 - v.fade), out + i, len);
            if (v.fade > 0) k.readRow (t.row (frame, v.level + 1), Wavetable::bits (v.level + 1), ph + i, g * v.fade, dg * v.fade, out + i, len);
        };
        read (a, 1 - w, -v.dpos);
        read (b, w, v.dpos);
        v.pos = clamp (v.pos + v.dpos * float (len), 0.0f, float (last));
        i += len;
    }
}

// What the stages need while a segment is rendered. The stages go from the last slot down to the
// table: slot 2 gives slot 1 a phase, slot 1 gives the table a phase, and the sound comes back up.
struct WavetableOsc::Reading
{
    const Wavetable& table;
    const Lane& lane;
    Stage* stage;
    const float* mod[2];     // for PD, AM and RM
    float previous[2];       // the sample before mod[s][0]
};

static inline float bend (float u, float s) noexcept { return u / (u + (1 - u) * s); }
static inline float bendSlope (float u, float s) noexcept { const float d = u + (1 - u) * s; return s / (d * d); }
static inline float wrap (float x) noexcept { x -= std::floor (x); return x < 1 ? x : 0; }
// Level of the table for a slope, in cycles for each sample: its position between two levels.
static inline float levelFor (float dx) noexcept
{
    union { float f; uint32_t i; } a { std::max (std::fabs (dx) * 2046.0f, 1e-3f) };
    const float e = float (int (a.i >> 23) - 127);
    a.i = (a.i & 0x7FFFFF) | 0x3F800000;
    // log2 of the mantissa, exact at both ends and never more than 0.01 below.
    const float m = a.f - 1;
    return e + m * (1.4249f + m * (-0.5828f + m * 0.1579f)) + 0.03f;
}
static inline float hermiteAt (const float* row, int bits, float x) noexcept
{
    const float p = x * float (1 << bits);
    const int i = std::min (int (p), (1 << bits) - 1);
    const float t = p - float (i), *y = row + i;
    const float c = 0.5f * (y[1] - y[-1]), v = y[0] - y[1], w = c + v, a = w + v + 0.5f * (y[2] - y[0]);
    return (((a * t) - (w + a)) * t + c) * t + y[0];
}

void WavetableOsc::readTable (const Reading& r, const float* x, const float* dx, float* out, int n) const noexcept
{
    const auto& t = r.table;
    const auto& v = r.lane;
    uint32_t ph[kMaxSegment];
    uint8_t low[kMaxSegment], high[kMaxSegment];
    float fade[kMaxSegment], w[kMaxSegment];
    float most = 0;
    for (int i = 0; i < n; ++i)
    {
        ph[i] = uint32_t (int32_t (x[i] * 2147483648.0f)) << 1;
        const float l = levelFor (dx[i]);
        const int c = clamp (int (l + 1), 0, Wavetable::levels - 1); // l >= 0: the next whole number
        low[i] = uint8_t (c); high[i] = uint8_t (std::min (c + 1, Wavetable::levels - 1));
        fade[i] = c >= Wavetable::levels - 1 ? 0.0f : clamp ((l - float (c - 1) - 0.9f) * 10, 0.0f, 1.0f);
        most = std::max (most, fade[i]);
        out[i] = 0;
    }
    const auto& k = kernels();
    const int last = t.frames() - 1;
    float pos = v.pos;
    int bits[Wavetable::levels];
    for (int l = 0; l < Wavetable::levels; ++l) bits[l] = Wavetable::bits (l);
    for (int i = 0; i < n;)
    {
        const int a = clamp (v.dpos < 0 ? int (std::ceil (pos)) - 1 : int (pos), 0, last), b = std::min (a + 1, last);
        int len = n - i;
        if (v.dpos != 0) len = std::min (len, std::max (1, int ((v.dpos > 0 ? float (a + 1) - pos : pos - float (a)) / std::fabs (v.dpos)) + 1));
        for (int f = 0; f < 2; ++f)
        {
            const float g = f ? pos - float (a) : 1 - (pos - float (a)), dg = f ? v.dpos : -v.dpos;
            if (g == 0 && dg == 0) continue;
            const float* rows[Wavetable::levels];
            for (int l = 0; l < Wavetable::levels; ++l) rows[l] = t.row (f ? b : a, l);
            for (int j = 0; j < len; ++j) w[j] = (g + dg * float (j)) * (1 - fade[i + j]);
            k.readRows (rows, bits, low + i, ph + i, w, out + i, len);
            if (most <= 0) continue;
            for (int j = 0; j < len; ++j) w[j] = (g + dg * float (j)) * fade[i + j];
            k.readRows (rows, bits, high + i, ph + i, w, out + i, len);
        }
        pos = clamp (pos + v.dpos * float (len), 0.0f, float (last));
        i += len;
    }
}

// The value at any point of the cycle, without touching what the stages remember: to know how high
// a jump is, and round it off.
float WavetableOsc::probe (int s, const Reading& r, float x, float dx, int i) const noexcept
{
    if (s < 0)
    {
        const int last = r.table.frames() - 1, l = clamp (int (levelFor (dx) + 1), 0, Wavetable::levels - 1), bits = Wavetable::bits (l);
        const float pos = clamp (r.lane.pos + r.lane.dpos * float (i), 0.0f, float (last));
        const int a = int (pos);
        const float y = hermiteAt (r.table.row (a, l), bits, x), t = pos - float (a);
        return t > 0 ? lerp (y, hermiteAt (r.table.row (std::min (a + 1, last), l), bits, x), t) : y;
    }
    using M = WarpMode;
    const int m = mode[s];
    const auto& g = r.stage[s];
    const auto at = [&] (int c) { return g.now[size_t (c)] + g.d[size_t (c)] * float (i + 1); };
    const float k = at (Stage::K);
    const auto next = [&] (float p, float dp) { return probe (s - 1, r, wrap (p), dp, i); };
    switch (m)
    {
        case M::Off: return probe (s - 1, r, x, dx, i);
        case M::Sync: case M::SoftSync: return next (x * k, dx * k);
        case M::BendIn: case M::BendOut: case M::Bend: return x < 0.5f ? next (0.5f * bend (2 * x, k), dx * bendSlope (2 * x, k)) : next (1 - 0.5f * bend (2 - 2 * x, k), dx * bendSlope (2 - 2 * x, k));
        case M::Pwm: return next (std::min (x * k, 1.0f), dx * k);
        case M::AsymUp: case M::AsymDown: case M::Asym: return next (bend (x, k), dx * bendSlope (x, k));
        case M::Mirror: { const float u = x < 0.5f ? 2 * x : 2 - 2 * x; return next (bend (u, k), 2 * dx * bendSlope (u, k)); }
        case M::Remap1: case M::Remap2: case M::Remap3: case M::Remap4:
            if (! remap (s)) return next (x, dx);
            return next (lerp (x, remap (s)->at (x), k), dx * lerp (1.0f, remap (s)->slopeAt (x), k));
        case M::Quantize: return next (k > 1e-6f ? std::floor (x / k) * k : x, dx);
        case M::Flip: return next (x, dx) * (x < k ? 1.0f : -1.0f);
        case M::OddEven: return next (x, dx) + k * next (x + 0.5f, dx);
        case M::LowPass: case M::Downsample: return 0; // no jump comes out of these
        default: break;
    }
    if (M::isShaper (m)) return (shapeSample (Shaper (m - M::Tube), next (x, dx) * k) - at (Stage::Offset)) * at (Stage::Gain);
    if (m >= M::Pd && m < M::Am) return next (x + k * r.mod[s][i], dx);
    if (m >= M::Am && m < M::Rm) return next (x, dx) * (1 - 0.5f * k + 0.5f * k * r.mod[s][i]);
    if (m >= M::Rm) return next (x, dx) * (1 - k + k * r.mod[s][i]);
    return next (x, dx); // high-pass, FM
}

// A jump of the given height at `edge`, for a phase that goes by dx each sample: what to add to the
// samples on both sides so that it stays within the band.
static inline float roundOff (float x, float edge, float dx) noexcept
{
    const float a = std::fabs (dx);
    float d = x - edge;
    d -= std::floor (d + 0.5f);
    if (std::fabs (d) >= a) return 0;
    const float t = d / a;
    return t >= 0 ? 0.5f * (2 * t - t * t - 1) : 0.5f * (t * t + 2 * t + 1);
}

void WavetableOsc::apply (int s, Reading& r, const float* x, const float* dx, float* out, int n, int branch) noexcept
{
    while (s >= 0 && (mode[s] == WarpMode::Off || (mode[s] >= WarpMode::Fm && mode[s] < WarpMode::Pd))) --s; // FM acts on the phase itself
    if (s < 0) { readTable (r, x, dx, out, n); return; }
    using M = WarpMode;
    const int m = mode[s];
    auto& g = r.stage[s];
    float y[kMaxSegment], dy[kMaxSegment], k[kMaxSegment];
    const float k0 = g.now[Stage::K], dk = g.d[Stage::K];
    for (int i = 0; i < n; ++i) k[i] = k0 + dk * float (i + 1);
    const auto below = [&] { apply (s - 1, r, y, dy, out, n, branch); };
    const auto straight = [&] { apply (s - 1, r, x, dx, out, n, branch); };
    const bool blind = s > 0 && (mode[s - 1] == M::LowPass || mode[s - 1] == M::HighPass || mode[s - 1] == M::Downsample);
    const auto nearby = [&] (int i, float edge) { float d = x[i] - edge; d -= std::floor (d + 0.5f); return std::fabs (d) < std::fabs (dx[i]) && std::fabs (dx[i]) < 0.25f; };
    switch (m)
    {
        case M::Sync: case M::SoftSync:
            for (int i = 0; i < n; ++i) { y[i] = wrap (x[i] * k[i]); dy[i] = dx[i] * k[i]; }
            below();
            for (int i = 0; i < n; ++i)
            {
                float weight = 1;
                if (m == M::SoftSync)
                {
                    const float soft = 0.02f + 0.98f * (g.now[Stage::Var] + g.d[Stage::Var] * float (i + 1)), u = (x[i] - 1 + soft) / soft;
                    if (u > 0) { weight = 0.5f + 0.5f * std::cos (float (kPi) * u); out[i] = lerp (probe (s - 1, r, 0, dy[i], i), out[i], weight); }
                }
                else if (nearby (i, 0)) out[i] += (probe (s - 1, r, 0, dy[i], i) - probe (s - 1, r, wrap (k[i] * 0.9999999f), dy[i], i)) * roundOff (x[i], 0, dx[i]);
            }
            return;
        case M::BendIn: case M::BendOut: case M::Bend:
            for (int i = 0; i < n; ++i)
            {
                const bool first = x[i] < 0.5f;
                const float u = first ? 2 * x[i] : 2 - 2 * x[i], v = 0.5f * bend (u, k[i]);
                y[i] = wrap (first ? v : 1 - v); dy[i] = dx[i] * bendSlope (u, k[i]);
            }
            below(); return;
        case M::Pwm:
            for (int i = 0; i < n; ++i) { const float v = x[i] * k[i]; y[i] = v < 1 ? v : 0; dy[i] = dx[i] * k[i]; }
            below(); return;
        case M::AsymUp: case M::AsymDown: case M::Asym:
            for (int i = 0; i < n; ++i) { y[i] = wrap (bend (x[i], k[i])); dy[i] = dx[i] * bendSlope (x[i], k[i]); }
            below(); return;
        case M::Mirror:
            for (int i = 0; i < n; ++i) { const float u = x[i] < 0.5f ? 2 * x[i] : 2 - 2 * x[i]; y[i] = wrap (bend (u, k[i])); dy[i] = 2 * dx[i] * bendSlope (u, k[i]); }
            below(); return;
        case M::Remap1: case M::Remap2: case M::Remap3: case M::Remap4:
            if (! remap (s)) { straight(); return; }
            for (int i = 0; i < n; ++i) { const auto& t = *remap (s); y[i] = wrap (lerp (x[i], t.at (x[i]), k[i])); dy[i] = dx[i] * lerp (1.0f, t.slopeAt (x[i]), k[i]); }
            below(); return;
        case M::Quantize:
            for (int i = 0; i < n; ++i) { y[i] = k[i] > std::fabs (dx[i]) ? wrap (std::floor (x[i] / k[i]) * k[i]) : x[i]; dy[i] = dx[i]; }
            below();
            for (int i = 0; i < n; ++i)
            {
                if (k[i] < 2 * std::fabs (dx[i])) continue; // the stairs are finer than the samples
                float edge = std::floor (x[i] / k[i] + 0.5f) * k[i], before = edge - k[i], after = edge;
                if (nearby (i, 0)) { edge = after = 0; before = std::floor (0.9999999f / k[i]) * k[i]; }
                else if (edge <= 0 || edge >= 1 || ! nearby (i, edge)) continue;
                out[i] += (probe (s - 1, r, wrap (after), dx[i], i) - probe (s - 1, r, wrap (before), dx[i], i)) * roundOff (x[i], edge, dx[i]);
            }
            return;
        case M::Flip:
            straight();
            for (int i = 0; i < n; ++i)
            {
                // What a filter underneath gives cannot be worked out: the present sample is close enough.
                const float now = out[i];
                const auto height = [&] (float at) { return blind ? now : probe (s - 1, r, at, dx[i], i); };
                if (x[i] >= k[i]) out[i] = -out[i];
                if (nearby (i, k[i])) out[i] -= 2 * height (wrap (k[i])) * roundOff (x[i], k[i], dx[i]);
                if (nearby (i, 0)) out[i] += 2 * height (0) * roundOff (x[i], 0, dx[i]);
            }
            return;
        case M::OddEven:
        {
            straight();
            float other[kMaxSegment];
            for (int i = 0; i < n; ++i) y[i] = wrap (x[i] + 0.5f);
            apply (s - 1, r, y, dx, other, n, 1);
            for (int i = 0; i < n; ++i) out[i] += k[i] * other[i];
            return;
        }
        case M::LowPass: case M::HighPass:
        {
            straight();
            auto* z = g.state[branch];
            float c[Stage::size];
            for (int i = 0; i < Stage::size; ++i) c[i] = g.now[size_t (i)];
            for (int i = 0; i < n; ++i)
            {
                for (int j = 0; j < Stage::size; ++j) c[j] += g.d[size_t (j)];
                const float v = out[i] - z[1], bp = z[0] * c[Stage::A1] + v * c[Stage::A2], lp = z[1] + z[0] * c[Stage::A2] + v * c[Stage::A3];
                z[0] = 2 * bp - z[0]; z[1] = 2 * lp - z[1];
                out[i] = m == M::LowPass ? lp : out[i] - c[Stage::K] * bp - lp;
            }
            return;
        }
        case M::Downsample:
            straight();
            for (int i = 0; i < n; ++i)
            {
                if ((g.clock[branch] += k[i]) >= 1) { g.clock[branch] -= std::floor (g.clock[branch]); g.hold[branch] = out[i]; }
                out[i] = g.hold[branch];
            }
            return;
        default: break;
    }
    if (M::isShaper (m))
    {
        straight();
        const auto shape = Shaper (m - M::Tube);
        const bool uneven = shape == Shaper::Tube || shape == Shaper::Rectify || shape == Shaper::Lopsided;
        const float slow = float (30 / rate);
        for (int i = 0; i < n; ++i)
        {
            const float t = float (i + 1);
            float v = (shapeSample (shape, out[i] * k[i]) - (g.now[Stage::Offset] + g.d[Stage::Offset] * t)) * (g.now[Stage::Gain] + g.d[Stage::Gain] * t);
            if (uneven) { auto& mean = g.mean[branch]; mean += (v - mean) * slow; v -= mean; }
            out[i] = v;
        }
        return;
    }
    if (m >= M::Pd && m < M::Am)
    {
        float before = r.previous[s];
        for (int i = 0; i < n; ++i) { const float v = r.mod[s][i]; y[i] = wrap (x[i] + k[i] * v); dy[i] = dx[i] + k[i] * (v - before); before = v; }
        below(); return;
    }
    straight();
    const float half = m < M::Rm ? 0.5f : 1.0f; // AM: the modulator goes from 0 to 1, RM: from -1 to 1
    for (int i = 0; i < n; ++i) out[i] *= 1 - half * k[i] + half * k[i] * r.mod[s][i];
}

// One voice of the unison, through the two slots. mod: null for the voice itself.
void WavetableOsc::warpedLane (const Wavetable& t, int u, float* out, int n, const std::array<const float*, 2>& mod) noexcept
{
    auto& v = lanes[u];
    auto* g = stages[u];
    using M = WarpMode;
    const auto fm = [&] (int s) { return mode[s] >= M::Fm && mode[s] < M::Pd; };
    bool self = false;
    for (int s = 0; s < 2; ++s) self |= M::source (mode[s]) >= 0 && ! mod[size_t (s)];
    for (int from = 0; from < n;)
    {
        const int len = self ? 1 : n - from; // its own last sample is needed for the next one
        Reading r { t, v, g, {}, {} };
        float x[kMaxSegment], dx[kMaxSegment];
        for (int s = 0; s < 2; ++s)
            if (M::source (mode[s]) >= 0) { r.mod[s] = mod[size_t (s)] ? mod[size_t (s)] + from : &echo[u]; r.previous[s] = g[s].before; }
        uint32_t p = phases[u];
        int32_t inc = v.inc;
        for (int i = 0; i < len; ++i)
        {
            x[i] = float (p >> 8) * (1.0f / 16777216.0f);
            float more = 0;
            for (int s = 0; s < 2; ++s)
                if (fm (s))
                {
                    // A constant in the modulator would put the note out of tune.
                    auto& mean = g[s].mean[0];
                    mean += (r.mod[s][i] - mean) * fmSlow;
                    more += (g[s].now[Stage::K] + g[s].d[Stage::K] * float (i + 1)) * (r.mod[s][i] - mean);
                }
            const float turn = float (inc) * (1.0f / 4294967296.0f);
            dx[i] = more == 0 ? turn : clamp (turn * (1 + more), -0.49f, 0.49f);
            p += more == 0 ? uint32_t (inc) : uint32_t (int32_t (dx[i] * 4294967296.0f));
            inc += v.dinc;
        }
        phases[u] = p; v.inc = inc;
        apply (1, r, x, dx, out + from, len, 0);
        for (int s = 0; s < 2; ++s)
        {
            if (r.mod[s]) g[s].before = r.mod[s][len - 1];
            for (int i = 0; i < Stage::size; ++i) g[s].now[size_t (i)] += g[s].d[size_t (i)] * float (len);
        }
        // Two samples together: a voice that feeds itself would otherwise ring at half the rate.
        const float y = clamp (out[from + len - 1], -2.0f, 2.0f);
        echo[u] = 0.5f * (y + heldEcho[u]); heldEcho[u] = y;
        v.pos = clamp (v.pos + v.dpos * float (len), 0.0f, float (t.frames() - 1));
        from += len;
    }
}

void WavetableOsc::render (const Wavetable& t, float* l, float* r, float* mono, int n, const std::array<const float*, 2>& mod) noexcept
{
    float x[kMaxSegment];
    const auto& k = kernels();
    const bool through = warped(), closing = gate < 1 || dgate < 0;
    for (int u = 0; u < count; ++u)
    {
        auto& v = lanes[u];
        if (through) warpedLane (t, u, x, n, mod);
        else { std::fill (x, x + n, 0.0f); lane (t, u, x, n); }
        if (closing) for (int i = 0; i < n; ++i) { const float g = clamp (gate + dgate * float (i + 1), 0.0f, 1.0f); x[i] *= g * g * (3 - 2 * g); }
        k.pan (x, v.l, v.dl, v.r, v.dr, l, r, n);
        v.l += v.dl * float (n); v.r += v.dr * float (n);
        if (mono) for (int i = 0; i < n; ++i) mono[i] += x[i] * (v.m + v.dm * float (i));
        v.m += v.dm * float (n);
    }
    gate = clamp (gate + dgate * float (n), 0.0f, 1.0f);
    glideAt += n;
}

void warpedCycle (const Wavetable& t, float position, bool smooth, const WarpSettings& w, const std::array<const RemapSet*, 2>& curves, float* out, int points) noexcept
{
    WavetableOsc o;
    Random r;
    const double rate = 96000;
    o.prepare (rate);
    o.start (0, 0, r);
    OscTargets to;
    to.frequency = float (rate / points); to.position = position; to.smooth = smooth; to.warp = w; to.warp.spread = 0; o.setCurves (curves[0], curves[1]);
    const auto one = layoutUnison ({});
    std::vector<float> silence (kMaxSegment, 0.0f), l (kMaxSegment), y (kMaxSegment);
    for (int i = 0; i < points * 3;) // the filters need a cycle or two to settle
    {
        const int n = std::min (kMaxSegment, points * 3 - i);
        std::fill (y.begin(), y.end(), 0.0f);
        o.step (t, one, to, n);
        o.render (t, l.data(), l.data(), y.data(), n, { silence.data(), silence.data() });
        for (int k = 0; k < n; ++k) if (i + k >= points * 2) out[i + k - points * 2] = y[size_t (k)];
        i += n;
    }
}
}
