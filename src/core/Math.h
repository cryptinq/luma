#pragma once
#include <algorithm>
#if defined(_MSC_VER)
 #include <intrin.h>
#endif
#include <cmath>
#include <cstdint>
#if defined(__SSE2__) || defined(_M_X64)
 #include <immintrin.h>
#endif

namespace houle
{
constexpr double kPi = 3.14159265358979323846;
constexpr int kTick = 16; // modulation step, in samples at the host's rate

inline float dbToGain (float db) noexcept { return db <= -96 ? 0.0f : std::exp (db * 0.11512925464970229f); }
inline float gainToDb (float g) noexcept { return g <= 1.6e-5f ? -96.0f : 8.685889638065036f * std::log (g); }
inline float semitones (float s) noexcept { return std::exp2 (s * (1.0f / 12)); }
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
