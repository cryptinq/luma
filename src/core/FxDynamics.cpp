#include "core/FxParts.h"

namespace luma
{
using namespace FxP;
namespace
{
class CompressorFx final : public Effect
{
public:
    float meter (int band) const noexcept override { return band < 3 ? shown[size_t (band)].load (std::memory_order_relaxed) : 0; } // change of level, dB
private:
    void prepare (double rate) override { fs = rate; reset(); }
    void clear() noexcept override
    {
        for (auto& f : cut) f.clear();
        for (auto& b : bands) b = {};
        for (auto& s : shown) s.store (0, std::memory_order_relaxed);
    }
    int64_t memory() const noexcept override { return int64_t (fs * 0.05); }
    void design (const float* p, float, int n, const FxClock&, const FxCurves*) noexcept override
    {
        threshold.to (p[CompThreshold], n, fresh);
        slope.to (p[CompRatio] >= 99.5f ? 1 : 1 - 1 / p[CompRatio], n, fresh);
        attack = 1 - same::exp (-1 / float (fs * double (p[CompAttack])));
        release = 1 - same::exp (-1 / float (fs * double (p[CompRelease])));
        gain.to (dbToGain (p[CompGain]), n, fresh);
        up.to (p[CompUp], n, fresh);
        const float goal = p[CompBands], most = float (n) / float (fs * 0.02); // see render()
        many.to (fresh ? goal : many.v + clamp (goal - many.v, -most, most), n, fresh);
        if (many.v <= 0 && many.d <= 0) for (auto& f : cut) f.clear();
        for (int b = 0; b < 3; ++b) level[b].to (dbToGain (p[CompLow + b]), n, fresh);
        split1.to (Svf::warp (p[CompSplit1], fs), n, fresh); split2.to (Svf::warp (p[CompSplit2], fs), n, fresh);
    }
    struct Band { float change = 0; }; // dB
    // Fourth-order crossovers: the three bands add up to an all-pass.
    void divide (V x, float g1, float g2, V* y) noexcept
    {
        constexpr float k = 1.41421356f;
        const auto a = cut[0].tick (x, g1, k);
        const V low = cut[1].tick (a.low, g1, k).low, rest = cut[2].tick (a.high, g1, k).high;
        const auto b = cut[3].tick (rest, g2, k);
        y[1] = cut[4].tick (b.low, g2, k).low; y[2] = cut[5].tick (b.high, g2, k).high;
        const auto c = cut[6].tick (low, g2, k); // the low band turns with the others
        y[0] = c.low - c.band * k + c.high;
    }
    V squeeze (Band& b, V x, float t, float s, float raise) noexcept
    {
        const float db = 20 * same::log10 (std::max (peak (x), 1e-6f)), over = db - t;
        // A knee of 6 dB. Above the threshold the level comes down, below it is lifted.
        const float above = over > 3 ? over : over > -3 ? (over + 3) * (over + 3) / 12 : 0, below = -over > 3 ? -over : -over > -3 ? (3 - over) * (3 - over) / 12 : 0;
        float want = -above * s;
        if (raise > 0) want += std::min (below * s, 36.0f) * raise * clamp ((db + 90) / 30, 0.0f, 1.0f); // silence stays silent
        b.change += (want - b.change) * (want < b.change ? attack : release);
        return x * same::exp (b.change * 0.11512925f);
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            const V x (l[i], r[i]);
            const float t = threshold.next(), s = slope.next(), g = gain.next(), u = up.next(), m = many.next(), g1 = split1.next(), g2 = split2.next();
            float each[3]; for (int b = 0; b < 3; ++b) each[b] = level[b].next();
            V y;
            // From one band to three: the crossovers are fed little by little, then they take over.
            const float w = smooth (clamp (2 * m - 1, 0.0f, 1.0f));
            if (w < 1) y += squeeze (bands[3], x, t, s, 0) * (1 - w);
            if (m > 0)
            {
                V part[3];
                divide (x * smooth (std::min (1.0f, 2 * m)), g1, g2, part);
                for (int b = 0; b < 3; ++b) y += squeeze (bands[b], part[b], t, s, u) * (each[b] * w);
            }
            l[i] = y.l * g; r[i] = y.r * g;
        }
        for (size_t b = 0; b < 3; ++b) shown[b].store (many.v > 0.5f ? bands[b].change : bands[3].change, std::memory_order_relaxed);
    }
    Svf cut[7];
    Band bands[4];                    // three, then the whole
    Ramp threshold, slope, gain, up, many, level[3], split1, split2;
    float attack = 0.1f, release = 0.01f;
    std::array<std::atomic<float>, 3> shown {};
};

// The two bands of the EQ, after Simper: the same circuit for every shape.
struct EqBand
{
    float g = 0, k = 1, m0 = 1, m1 = 0, m2 = 0;
    static EqBand make (int kind, bool top, float hz, float q, float db, double rate) noexcept
    {
        EqBand b;
        const float a = same::pow (10.0f, db / 40);
        b.g = Svf::warp (hz, rate); b.k = 1 / q;
        if (kind == 1) { b.k = 1 / (q * a); b.m1 = b.k * (a * a - 1); return b; }                 // bell
        if (kind == 2) { if (top) { b.m0 = 0; b.m2 = 1; } else { b.m1 = -b.k; b.m2 = -1; } return b; } // cut
        if (top) { b.g *= std::sqrt (a); b.m0 = a * a; b.m1 = b.k * (1 - a) * a; b.m2 = 1 - a * a; }
        else { b.g /= std::sqrt (a); b.m1 = b.k * (a - 1); b.m2 = a * a - 1; }
        return b;
    }
};

class EqFx final : public Effect
{
public:
    bool scope (float* out, int n) const noexcept override
    {
        const uint32_t end = written.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i) out[i] = seen[size_t (end - uint32_t (n - i)) % seen.size()].load (std::memory_order_relaxed);
        return true;
    }
private:
    void prepare (double rate) override { fs = rate; reset(); }
    void clear() noexcept override { for (auto& s : state) s.clear(); }
    int64_t memory() const noexcept override { return int64_t (fs * 0.5); }
    void design (const float* p, float, int n, const FxClock&, const FxCurves*) noexcept override
    {
        for (int b = 0; b < 2; ++b)
        {
            const float* q = p + b * EqHighKind;
            const auto e = EqBand::make (int (q[EqLowKind]), b == 1, q[EqLowFreq], q[EqLowQ], q[EqLowGain], fs);
            // A change of type glides over a few steps instead of one.
            const float to[] = { e.g, e.k, e.m0, e.m1, e.m2 };
            const bool turn = ! fresh && int (q[EqLowKind]) != kind[b];
            if (turn) slow[b] = std::max (2, int (fs * 0.02) / n);
            kind[b] = int (q[EqLowKind]);
            for (int i = 0; i < 5; ++i) c[b][i].to (slow[b] > 1 ? c[b][i].v + (to[i] - c[b][i].v) / float (slow[b]) : to[i], n, fresh);
            if (slow[b] > 0) --slow[b];
        }
    }
    void render (float* l, float* r, int n) noexcept override
    {
        for (int i = 0; i < n; ++i)
        {
            V x (l[i], r[i]);
            for (int b = 0; b < 2; ++b)
            {
                const float g = c[b][0].next(), k = c[b][1].next(), m0 = c[b][2].next(), m1 = c[b][3].next(), m2 = c[b][4].next();
                const auto o = state[b].tick (x, g, k);
                x = x * m0 + o.band * m1 + o.low * m2;
            }
            heard (peak (x)); // a narrow band rings for long
            l[i] = x.l; r[i] = x.r;
            seen[at++ % seen.size()].store ((x.l + x.r) * 0.5f, std::memory_order_relaxed);
        }
        written.store (at, std::memory_order_release);
    }
    std::array<std::atomic<float>, 4096> seen {};
    std::atomic<uint32_t> written { 0 };
    uint32_t at = 0;
    Svf state[2];
    Ramp c[2][5];
    int kind[2] {}, slow[2] {};
};
}
std::unique_ptr<Effect> makeCompressor() { return std::make_unique<CompressorFx>(); }
std::unique_ptr<Effect> makeEq() { return std::make_unique<EqFx>(); }

void eqResponse (const float* p, double rate, const float* f, float* db, int count)
{
    for (int i = 0; i < count; ++i)
    {
        double total = 0;
        for (int b = 0; b < 2; ++b)
        {
            const float* q = p + b * EqHighKind;
            const auto e = EqBand::make (int (q[EqLowKind]), b == 1, q[EqLowFreq], q[EqLowQ], q[EqLowGain], rate);
            const double t = double (Svf::warp (f[i], rate)) / double (e.g), re = 1 - t * t, im = double (e.k) * t, norm = re * re + im * im; // low = 1 / (1 + kjt - t²), band = jt · low
            const double lr = re / norm, li = -im / norm, a = double (e.m0) + double (e.m2) * lr - double (e.m1) * t * li, c = double (e.m2) * li + double (e.m1) * t * lr;
            total += 10 * same::log10 (std::max (1e-30, a * a + c * c));
        }
        db[i] = float (total);
    }
}
}
