#pragma once
#include "core/Math.h"

namespace houle
{
// Waveshapers, shared by the warps and the distortion effect. All of them are bounded to about
// [-1, 1]. The gain is applied before.
enum class Shaper { Tube, Soft, Hard, Diode, Fold, SineFold, Rectify, Lopsided };

inline float shapeSample (Shaper s, float x) noexcept
{
    switch (s)
    {
        case Shaper::Tube:     return x >= 0 ? 1 - 1 / (1 + x + 0.5f * x * x) : std::tanh (x); // rounder above than below
        case Shaper::Soft:     return std::tanh (x);
        case Shaper::Hard:     return clamp (x, -1.0f, 1.0f);
        case Shaper::Diode:    { const float a = std::fabs (x), y = a < 0.3f ? a * a / 0.6f : a - 0.15f; return std::copysign (y / (1 + 0.6f * y), x); } // nothing passes near zero
        case Shaper::Fold:     { const float p = 0.25f * x + 0.25f; return 4 * std::fabs (p - std::floor (p + 0.5f)) - 1; }
        case Shaper::SineFold: return std::sin (x * 1.5707963f);
        case Shaper::Rectify:  return 2 * std::tanh (std::fabs (x)) - 1;
        case Shaper::Lopsided: return x > 0 ? std::tanh (x) : std::tanh (0.25f * x);
    }
    return x;
}
// Gain that gives back to a sine at -3 dB the level it had.
struct MakeUp { float gain = 1, offset = 0; }; // offset: what an uneven shape adds to that sine
inline MakeUp shaperMakeUp (Shaper s, float gain) noexcept
{
    float in = 0, out = 0, mean = 0;
    float y[64];
    for (int i = 0; i < 64; ++i)
    {
        const float x = 0.7f * std::sin ((float (i) + 0.5f) * float (kPi / 32));
        y[i] = shapeSample (s, x * gain);
        in += x * x; mean += y[i] / 64;
    }
    for (float v : y) out += (v - mean) * (v - mean);
    return { clamp (std::sqrt (in / std::max (out, 1e-9f)), 0.1f, 32.0f), mean };
}
}
