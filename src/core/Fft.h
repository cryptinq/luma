#pragma once
#include <cmath>
#include <complex>
#include <stdexcept>
#include <vector>

namespace luma
{
// Plain radix-2 transform in double precision, for analysis and table preparation. Not for the audio thread.
class Fft
{
public:
    using C = std::complex<double>;
    explicit Fft (size_t size) : n (size), twiddle (size / 2)
    {
        if (n < 1 || (n & (n - 1)) != 0) throw std::invalid_argument ("Fft: not a power of two");
        for (size_t i = 0; i < n / 2; ++i) twiddle[i] = std::polar (1.0, -2 * 3.14159265358979323846 * double (i) / double (n));
    }
    size_t size() const { return n; }
    void forward (C* x) const { run (x, false); }
    void inverse (C* x) const { run (x, true); for (size_t i = 0; i < n; ++i) x[i] /= double (n); }

private:
    void run (C* x, bool inv) const
    {
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (x[i], x[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const size_t half = len / 2, step = n / len;
            for (size_t i = 0; i < n; i += len)
                for (size_t k = 0; k < half; ++k)
                {
                    const C w = inv ? std::conj (twiddle[k * step]) : twiddle[k * step], a = x[i + k], b = x[i + k + half];
                    const C t (b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                    x[i + k + half] = a - t;
                    x[i + k] = a + t;
                }
        }
    }
    size_t n;
    std::vector<C> twiddle;
};
}
