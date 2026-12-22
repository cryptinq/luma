#include "core/Oscillator.h"
#include "core/Kernels.h"

namespace houle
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
            case Detune::Exp:    d = sign * (std::exp2 (4 * a) - 1) / 15; break;
            case Detune::Inv:    d = sign * std::log2 (1 + 15 * a) / 4; break;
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
    for (int u = 0; u < n; ++u) o.gain[u] *= norm;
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

void WavetableOsc::step (const Wavetable& t, const UnisonLayout& u, const OscTargets& to, int samples) noexcept
{
    const float k = 1.0f / float (samples);
    const int last = t.frames() - 1, want = to.on ? u.voices : 0;
    const double fadeLength = rate * 0.005;
    if (fresh) { count = wanted = want; glideAt = fadeLength; }
    else if (glideAt >= fadeLength) count = wanted;
    const int before = fresh ? 0 : count;
    if (want != wanted)
    {
        for (int i = 0; i < kMaxUnison; ++i) { auto& v = lanes[i]; v.fromL = i < count ? v.gl : 0; v.fromR = i < count ? v.gr : 0; }
        count = std::max (count, want); wanted = want; glideAt = 0;
    }
    const float x01 = glideAt >= fadeLength ? 1.0f : float (std::min (1.0, (glideAt + samples) / fadeLength)), blend = x01 * x01 * (3 - 2 * x01);
    for (int i = 0; i < count; ++i)
    {
        auto& v = lanes[i];
        float gl = 0, gr = 0;
        if (i < u.voices)
        {
            v.semis = u.semis[i]; v.side = u.side[i];
            // Equal power, 0 dB in the middle.
            const float a = (u.pan[i] + 1) * float (kPi / 4), g = u.gain[i] * 1.41421356f;
            if (i < want) { gl = g * std::cos (a); gr = g * std::sin (a); }
        }
        v.gl = blend >= 1 ? gl : lerp (v.fromL, gl, blend);
        v.gr = blend >= 1 ? gr : lerp (v.fromR, gr, blend);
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
        // Highest level whose harmonics all stay under half the (oversampled) rate. The content of
        // the next one still covers the audible range, so passing from one to the other is not heard.
        // Chosen for the whole step: the host's blocks must not change it.
        const int32_t highest = std::max ({ v.inc, inc, 1 });
        if (highest == v.highest) continue;
        v.highest = highest;
        const float x = std::log2 (float (highest) * (1023 * 2.0f / 4294967296.0f)) + 0.02f;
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

void WavetableOsc::render (const Wavetable& t, float* l, float* r, float* mono, int n) noexcept
{
    float x[kMaxSegment];
    const auto& k = kernels();
    for (int u = 0; u < count; ++u)
    {
        std::fill (x, x + n, 0.0f);
        lane (t, u, x, n);
        auto& v = lanes[u];
        k.pan (x, v.l, v.dl, v.r, v.dr, l, r, n);
        v.l += v.dl * float (n); v.r += v.dr * float (n);
        if (mono) for (int i = 0; i < n; ++i) mono[i] += x[i];
    }
    glideAt += n;
}
}
