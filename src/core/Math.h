#pragma once
#include <algorithm>
#if defined(_MSC_VER)
 #include <intrin.h>
#endif
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#if defined(__SSE2__) || defined(_M_X64)
 #include <immintrin.h>
#endif

namespace luma
{
// The same result on every system. The last bit of the functions of the C library for `float` is not the same on Windows, macOS
// and Linux, and where a comparison decides (how many grains, which partial), a bit is enough for another sound. Through a
// `double`, what is left of the difference is rounded away.
namespace same
{
// 2^x, on 1e-12: nothing but sums and products, which every processor does alike, and no call.
inline float raise (double x) noexcept
{
    if (! (x > -160 && x < 140)) return float (std::exp2 (x));
    const int whole = int (x + (x < 0 ? -0.5 : 0.5));
    const double r = (x - whole) * 0.693147180559945309417, q = r * r, f = q * q;
    const double low = 1 + r + q * (0.5 + r * (1.0 / 6)), mid = (1.0 / 24 + r * (1.0 / 120)) + q * (1.0 / 720 + r * (1.0 / 5040)), high = 1.0 / 40320 + r * (1.0 / 362880) + q * (1.0 / 3628800);
    const uint64_t bits = uint64_t (whole + 1023) << 52;
    double scale; std::memcpy (&scale, &bits, sizeof scale);
    return float ((low + f * (mid + f * high)) * scale);
}
template <class T> auto exp2 (T x) noexcept { if constexpr (std::is_same_v<T, float>) return raise (double (x)); else return std::exp2 (double (x)); }
template <class T> auto exp (T x) noexcept { if constexpr (std::is_same_v<T, float>) return raise (double (x) * 1.44269504088896340736); else return std::exp (double (x)); }
template <class T> auto log (T x) noexcept { if constexpr (std::is_same_v<T, float>) return float (std::log (double (x))); else return std::log (double (x)); }
template <class T> auto log2 (T x) noexcept { if constexpr (std::is_same_v<T, float>) return float (std::log2 (double (x))); else return std::log2 (double (x)); }
template <class T> auto log10 (T x) noexcept { if constexpr (std::is_same_v<T, float>) return float (std::log10 (double (x))); else return std::log10 (double (x)); }
template <class T, class U> auto pow (T x, U y) noexcept
{
    if constexpr (std::is_same_v<T, float> && std::is_same_v<U, float>) return float (std::pow (double (x), double (y)));
    else return std::pow (double (x), double (y));
}
}

constexpr double kPi = 3.14159265358979323846;
constexpr int kTick = 16; // modulation step, in samples at the host's rate

inline float dbToGain (float db) noexcept { return db <= -96 ? 0.0f : same::exp (db * 0.11512925464970229f); }
inline float gainToDb (float g) noexcept { return g <= 1.6e-5f ? -96.0f : 8.685889638065036f * same::log (g); }
inline float semitones (float s) noexcept { return same::exp2 (s * (1.0f / 12)); }
inline float lerp (float a, float b, float t) noexcept { return a + (b - a) * t; }
template <class T> T clamp (T v, T lo, T hi) noexcept { return v < lo ? lo : v > hi ? hi : v; }

// Small, fast and reproducible on every platform.
struct Random
{
    uint64_t s = 0x9E3779B97F4A7C15ull;
    void seed (uint64_t v) noexcept { s = v * 0x9E3779B97F4A7C15ull + 0xD1B54A32D192ED03ull; next(); }
    uint32_t next() noexcept
    {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return uint32_t ((z ^ (z >> 31)) >> 32);
    }
    float uni() noexcept { return float (next() >> 8) * (1.0f / 16777216.0f); } // [0, 1[
    float bi() noexcept { return uni() * 2 - 1; }
};

// Denormals off for the time of a block, then the host's setting back.
struct NoDenormals
{
#if defined(__SSE2__) || defined(_M_X64)
    unsigned saved = _mm_getcsr();
    NoDenormals() noexcept { _mm_setcsr (saved | 0x8040); }
    ~NoDenormals() { _mm_setcsr (saved); }
#elif defined(__aarch64__)
    uint64_t saved;
    NoDenormals() noexcept { asm volatile ("mrs %0, fpcr" : "=r" (saved)); asm volatile ("msr fpcr, %0" : : "r" (saved | (1ull << 24))); }
    ~NoDenormals() { asm volatile ("msr fpcr, %0" : : "r" (saved)); }
#endif
};
}
