#pragma once
#include "core/Math.h"

namespace luma
{
// Two-path polyphase half-band filter made of all-pass sections (elliptic, after Valenzuela and
// Constantinides). Minimum phase: it adds no latency that would have to be declared to the host.
template <int N> struct HalfbandCoefs
{
    double c[N];
    explicit HalfbandCoefs (double transition) // width of the transition, relative to the higher rate
    {
        double k = std::tan ((1 - transition * 2) * kPi / 4);
        k *= k;
        const double kk = same::pow (1 - k * k, 0.25), e = 0.5 * (1 - kk) / (1 + kk), e4 = e * e * e * e;
        const double q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4)));
        const int order = N * 2 + 1;
        for (int i = 0; i < N; ++i)
        {
            double num = 0, den = 0.5;
            for (int j = 0; j < 12; ++j) num += (j & 1 ? -1 : 1) * same::pow (q, j * (j + 1)) * std::sin ((2 * j + 1) * (i + 1) * kPi / order);
            for (int j = 1; j < 12; ++j) den += (j & 1 ? -1 : 1) * same::pow (q, j * j) * std::cos (2 * j * (i + 1) * kPi / order);
            const double w = num * same::pow (q, 0.25) / den, w2 = w * w;
            const double x = std::sqrt ((1 - w2 * k) * (1 - w2 / k)) / (1 + w2);
            c[i] = (1 - x) / (1 + x);
        }
    }
};

template <int N> class Halfband
{
public:
    void reset() noexcept { for (auto& v : x) v = 0; for (auto& v : y) v = 0; }
    // 2n samples in, n out. May work in place.
    void down (const HalfbandCoefs<N>& h, const float* in, float* out, int n) noexcept
    {
        for (int i = 0; i < n; ++i) { double a = in[2 * i + 1], b = in[2 * i]; run (h, a, b); out[i] = float (0.5 * (a + b)); }
    }
    void up (const HalfbandCoefs<N>& h, const float* in, float* out, int n) noexcept
    {
        for (int i = n; --i >= 0;) out[2 * i] = in[i]; // lets in == out
        for (int i = 0; i < n; ++i) { double a = out[2 * i], b = a; run (h, a, b); out[2 * i] = float (a); out[2 * i + 1] = float (b); }
    }

private:
    void run (const HalfbandCoefs<N>& h, double& a, double& b) noexcept
    {
        for (int k = 0; k < N; k += 2) a = section (k, h.c[k], a);
        for (int k = 1; k < N; k += 2) b = section (k, h.c[k], b);
    }
    double section (int k, double c, double in) noexcept
    {
        const double o = (in - y[k]) * c + x[k];
        x[k] = in; y[k] = o;
        return o;
    }
    double x[N] {}, y[N] {};
};
}
