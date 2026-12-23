#pragma once
#include "core/Fx.h"
#include "core/Pages.h"

namespace houle
{
inline V vtanh (V x) noexcept { return { std::tanh (x.l), std::tanh (x.r) }; }
inline float smooth (float x) noexcept { return x * x * (3 - 2 * x); } // a fade without corners
inline float peak (V x) noexcept { return std::max (std::fabs (x.l), std::fabs (x.r)); }

// A stereo delay line. Forgotten at once by clear(): what was not written since is read as silence.
class DelayLine
{
public:
    void allocate (int longest) { size = 1; while (size < longest + 8) size *= 2; data.assign (size_t (size), V()); clear(); }
    void clear() noexcept { head = 0; filled = 0; }
    void write (V x) noexcept { data[size_t (head)] = x; head = (head + 1) & (size - 1); if (filled < size) ++filled; }
    V at (int back) const noexcept { return back >= filled ? V() : data[size_t ((head - 1 - back) & (size - 1))]; } // 0: the last one written
    int longest() const noexcept { return size - 8; }
    float left (float back) const noexcept { return hermite (back, [this] (int i) { return at (i).l; }); }
    float right (float back) const noexcept { return hermite (back, [this] (int i) { return at (i).r; }); }
    V read (float back) const noexcept { return { left (back), right (back) }; }
    V linear (float back) const noexcept { const int i = int (back); const float f = back - float (i); return at (i) * (1 - f) + at (i + 1) * f; }

private:
    template <class Get> static float hermite (float back, Get&& get) noexcept
    {
        back = std::max (back, 1.0f);
        const int i = int (back);
        const float f = back - float (i), a = get (i - 1), b = get (i), c = get (i + 1), d = get (i + 2);
        const float m = 0.5f * (c - a), k = a - 2.5f * b + 2 * c - 0.5f * d, q = 0.5f * (d - a) + 1.5f * (b - c);
        return ((q * f + k) * f + m) * f + b;
    }
    PagedVector<V> data;
    int size = 8, head = 0, filled = 0;
};

// Two-pole filter whose frequency may move on every sample (after Zavalishin and Simper).
struct Svf
{
    V s1, s2;
    struct Out { V low, band, high; };
    void clear() noexcept { s1 = s2 = {}; }
    Out tick (V x, float g, float k) noexcept
    {
        const float a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const V v3 = x - s2, v1 = s1 * a1 + v3 * a2, v2 = s2 + s1 * a2 + v3 * a3;
        s1 = v1 * 2.0f - s1; s2 = v2 * 2.0f - s2;
        return { v2, v1, x - v1 * k - v2 };
    }
    static float warp (float hz, double rate) noexcept { return std::tan (float (kPi) * clamp (hz, 1.0f, float (rate) * 0.49f) / float (rate)); }
};
struct OnePole // low-pass
{
    V s;
    V tick (V x, float a) noexcept { s = s + (x - s) * a; return s; }
    static float coef (float hz, double rate) noexcept { return 1 - std::exp (-2 * float (kPi) * std::min (hz, float (rate) * 0.49f) / float (rate)); }
};

// The oscillator of flangers, phasers and choruses. In tempo, it leans on the position of the song, so
// that the same bar always sounds the same.
struct FxLfo
{
    double phase = 0, delta = 0;
    bool placed = false;
    void design (bool sync, float hz, int division, int n, double rate, const FxClock& c) noexcept
    {
        const double beats = fxDivisionBeats (division), seconds = beats * 60 / c.bpm;
        delta = sync ? 1 / (seconds * rate) : double (hz) / rate;
        if (sync && c.playing)
        {
            if (! placed) phase = c.ppq / beats - delta * n;
            double off = c.ppq / beats - (phase + delta * n);
            off -= std::floor (off + 0.5);
            delta += off * 0.05 / n; // after a jump of the song it comes back within a few milliseconds
        }
        placed = true;
    }
    double next() noexcept { phase += delta; phase -= std::floor (phase); return phase; }
    static float sine (double p) noexcept { return std::sin (float (2 * kPi * p)); }
    static float triangle (double p) noexcept { p -= std::floor (p); return float (p < 0.5 ? 4 * p - 1 : 3 - 4 * p); }
};

// Four times the rate (less when the host's is already high), for what saturates.
class Upsampler
{
public:
    int prepare (double rate) noexcept { stages = rate < 80000 ? 2 : rate < 160000 ? 1 : 0; clear(); return 1 << stages; }
    void clear() noexcept { for (auto& h : a) h.reset(); for (auto& h : b) h.reset(); }
    static constexpr int most = kTick * 4;
    void up (const float* const* in, float (*x)[most], int n) noexcept
    {
        for (int c = 0; c < 2; ++c)
        {
            if (stages == 0) { std::copy (in[c], in[c] + n, x[c]); continue; }
            a[c].up (fine, in[c], x[c], n);
            if (stages == 2) b[c].up (coarse, x[c], x[c], n * 2);
        }
    }
    void down (float (*x)[most], float* const* out, int n) noexcept
    {
        for (int c = 0; c < 2; ++c)
        {
            if (stages == 0) { std::copy (x[c], x[c] + n, out[c]); continue; }
            if (stages == 2) b[c + 2].down (coarse, x[c], x[c], n * 2);
            a[c + 2].down (fine, x[c], out[c], n);
        }
    }
private:
    int stages = 2;
    inline static const HalfbandCoefs<12> fine { 0.044 };
    inline static const HalfbandCoefs<6> coarse { 0.25 };
    Halfband<12> a[4];
    Halfband<6> b[4];
};

std::unique_ptr<Effect> makeDrive();
std::unique_ptr<Effect> makeFlanger();
std::unique_ptr<Effect> makePhaser();
std::unique_ptr<Effect> makeChorus();
std::unique_ptr<Effect> makeDelay();
std::unique_ptr<Effect> makeCompressor();
std::unique_ptr<Effect> makeReverb();
std::unique_ptr<Effect> makeEq();
std::unique_ptr<Effect> makeFxFilter();
std::unique_ptr<Effect> makeSwarm();
std::unique_ptr<Effect> makeShifter();
std::unique_ptr<Effect> makeConvolution();
std::unique_ptr<Effect> makeUtility();
std::unique_ptr<Effect> makeSplitter (int lanes, bool sides);
}
