#pragma once
#include "core/Fft.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Measurements shared by luma-render and the tests.
namespace analysis
{
struct Level { double peak = 0, rms = 0, dc = 0; int nan = 0; };
inline Level level (const float* x, size_t n)
{
    Level r; double s = 0, q = 0;
    for (size_t i = 0; i < n; ++i)
    {
        if (! std::isfinite (x[i])) { ++r.nan; continue; }
        r.peak = std::max (r.peak, double (std::fabs (x[i]))); s += x[i]; q += double (x[i]) * x[i];
    }
    if (n) { r.dc = s / double (n); r.rms = std::sqrt (q / double (n)); }
    return r;
}
inline double db (double g) { return 20 * std::log10 (std::max (g, 1e-15)); }

// Amplitude spectrum in dB-ready linear units, 7-term Blackman-Harris window (sidelobes below -180 dB).
inline std::vector<double> spectrum (const float* x, size_t n)
{
    static const double a[] = { 0.27105140069342, 0.43329793923448, 0.21812299954311, 0.06592544638803, 0.01081174209837, 0.00077658482522, 0.00001388721735 };
    std::vector<std::complex<double>> b (n);
    for (size_t i = 0; i < n; ++i)
    {
        double w = 0;
        for (int k = 0; k < 7; ++k) w += (k & 1 ? -1 : 1) * a[k] * std::cos (2 * 3.14159265358979323846 * k * double (i) / double (n));
        b[i] = std::isfinite (x[i]) ? x[i] * w : 0;
    }
    luma::Fft (n).forward (b.data());
    std::vector<double> m (n / 2);
    for (size_t i = 0; i < m.size(); ++i) m[i] = std::abs (b[i]) * 2 / (double (n) * a[0]);
    return m;
}

// Precise frequency of the strongest partial near a guess (or anywhere when guess <= 0).
inline double peakFrequency (const std::vector<double>& m, double rate, double guess = 0, double cents = 100)
{
    const double bin = rate / double (m.size() * 2);
    size_t lo = 2, hi = m.size() - 2;
    if (guess > 0)
    {
        lo = std::max<size_t> (2, size_t (guess * std::exp2 (-cents / 1200) / bin) - 1);
        hi = std::min (hi, size_t (guess * std::exp2 (cents / 1200) / bin) + 2);
    }
    size_t best = lo;
    for (size_t i = lo; i < hi; ++i) if (m[i] > m[best]) best = i;
    const double a = std::log (m[best - 1] + 1e-30), b = std::log (m[best] + 1e-30), c = std::log (m[best + 1] + 1e-30);
    const double den = a - 2 * b + c;
    return (double (best) + (std::fabs (den) > 1e-12 ? 0.5 * (a - c) / den : 0)) * bin;
}

inline double cents (double f, double reference) { return 1200 * std::log2 (std::max (f, 1e-9) / reference); }
// Precise frequency of the partial within a semitone of a guess, on the longest power of two that fits.
inline double pitch (const float* x, size_t n, double rate, double nearby)
{
    size_t size = 1024; while (size * 2 <= n) size *= 2;
    return n < size ? 0 : peakFrequency (spectrum (x, size), rate, nearby);
}

// Pitch by autocorrelation (via FFT), refined on the spectrum: finds weak or missing fundamentals too.
inline double fundamental (const float* x, size_t n, double rate)
{
    size_t size = 1; while (size < 2 * n) size *= 2;
    std::vector<std::complex<double>> b (size);
    double mean = 0; for (size_t i = 0; i < n; ++i) mean += x[i]; mean /= double (n);
    for (size_t i = 0; i < n; ++i) b[i] = x[i] - mean;
    const luma::Fft f (size);
    f.forward (b.data());
    for (auto& c : b) c = std::norm (c);
    f.inverse (b.data());
    const double r0 = b[0].real();
    if (r0 <= 1e-12) return 0;
    const size_t minLag = size_t (rate / 8000), maxLag = std::min (n / 2, size_t (rate / 15));
    size_t i = minLag;
    while (i < maxLag && b[i].real() > 0) ++i; // leaves the main lobe
    double top = 0;
    for (size_t k = i; k < maxLag; ++k) top = std::max (top, b[k].real() / double (n - k));
    for (; i + 1 < maxLag; ++i)
    {
        const auto v = [&] (size_t k) { return b[k].real() / double (n - k); };
        if (v (i) > 0.93 * top && v (i) >= v (i - 1) && v (i) >= v (i + 1))
        {
            const double a0 = v (i - 1), b0 = v (i), c0 = v (i + 1), den = a0 - 2 * b0 + c0;
            return rate / (double (i) + (den != 0 ? 0.5 * (a0 - c0) / den : 0));
        }
    }
    return 0;
}

struct Inharmonic { double db = -300, frequency = 0, reference = 0; };
// Strongest component that is not a multiple of f0, relative to the fundamental, below a limit.
inline Inharmonic worstInharmonic (const std::vector<double>& m, double rate, double f0, double limit, double guardBins = 9)
{
    const double bin = rate / double (m.size() * 2);
    Inharmonic r;
    for (int k = -3; k <= 3; ++k) r.reference = std::max (r.reference, m[size_t (std::max (0.0, std::round (f0 / bin) + k))]);
    double worst = 0;
    for (size_t i = size_t (guardBins) + 1; i < m.size() && double (i) * bin < limit; ++i)
    {
        const double f = double (i) * bin, h = std::round (f / f0);
        if (std::fabs (f - h * f0) > guardBins * bin && m[i] > worst) { worst = m[i]; r.frequency = f; }
    }
    r.db = db (worst / std::max (r.reference, 1e-15));
    return r;
}

inline double differenceDb (const std::vector<float>& a, const std::vector<float>& b) // peak of a - b
{
    double d = 0;
    const size_t n = std::max (a.size(), b.size());
    for (size_t i = 0; i < n; ++i) d = std::max (d, std::fabs (double (i < a.size() ? a[i] : 0) - (i < b.size() ? b[i] : 0)));
    return db (d);
}
}
