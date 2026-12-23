#include "core/Warp.h"
#include "core/Shaper.h"

namespace houle
{
static const WarpInfo table[] = {
    { "off", "Off", "", "", 0 },
    { "sync", "Sync", "Sync", "", 0 }, { "soft_sync", "Soft Sync", "Sync", "SOFT", 0 },
    { "bend_in", "Bend +", "Phase", "", 0 }, { "bend_out", "Bend -", "Phase", "", 0 }, { "bend", "Bend +/-", "Phase", "", 0.5f },
    { "pwm", "PWM", "Phase", "", 0 }, { "asym_up", "Asym +", "Phase", "", 0 }, { "asym_down", "Asym -", "Phase", "", 0 }, { "asym", "Asym +/-", "Phase", "", 0.5f },
    { "flip", "Flip", "Phase", "", 0 }, { "mirror", "Mirror", "Phase", "", 0 },
    { "remap1", "Remap 1", "Remap", "", 0 }, { "remap2", "Remap 2 (mirrored)", "Remap", "", 0 }, { "remap3", "Remap 3 (sine)", "Remap", "", 0 }, { "remap4", "Remap 4 (x4)", "Remap", "", 0 },
    { "quantize", "Quantize", "Phase", "", 0 }, { "odd_even", "Odd/Even", "Phase", "", 0.5f },
    { "low_pass", "Low-pass", "Filter", "RES", 1 }, { "high_pass", "High-pass", "Filter", "RES", 0 },
    { "tube", "Tube", "Distortion", "", 0 }, { "soft", "Soft", "Distortion", "", 0 }, { "hard", "Hard", "Distortion", "", 0 }, { "diode", "Diode", "Distortion", "", 0 },
    { "fold", "Fold", "Distortion", "", 0 }, { "sine_fold", "Sine Fold", "Distortion", "", 0 }, { "rectify", "Rectify", "Distortion", "", 0 }, { "lopsided", "Lopsided", "Distortion", "", 0 },
    { "downsample", "Downsample", "Distortion", "", 0 },
#define HOULE_NODES(kind, Name) \
    { kind "_a", Name " (Osc A)", Name, "", 0 }, { kind "_b", Name " (Osc B)", Name, "", 0 }, { kind "_c", Name " (Osc C)", Name, "", 0 }, { kind "_sub", Name " (Sub)", Name, "", 0 }, \
    { kind "_noise", Name " (Noise)", Name, "", 0 }, { kind "_filter1", Name " (Filter 1)", Name, "", 0 }, { kind "_filter2", Name " (Filter 2)", Name, "", 0 }
    HOULE_NODES ("fm", "FM"), HOULE_NODES ("pd", "PD"), HOULE_NODES ("am", "AM"), HOULE_NODES ("rm", "RM"),
    { "spec_bend", "Spectral Bend +/-", "Spectral", "", 0.5f }, { "spec_shift", "Spectral Shift", "Spectral", "", 0.5f }, { "spec_smear", "Smear", "Spectral", "", 0 }, { "spec_gate", "Spectral Gate", "Spectral", "", 0 }
#undef HOULE_NODES
};
static_assert (sizeof table / sizeof *table == WarpMode::Count);
const WarpInfo& warpInfo (int m) { return table[m >= 0 && m < WarpMode::Count ? m : 0]; }

static float shaperGain (Shaper s, float a) noexcept 
{
    if (s == Shaper::Rectify) return 1 + 2 * a;      // pushed further, a rectified wave is flat
    return std::exp2 (6 * a) - (s == Shaper::Diode ? 0.0f : 0.9f); // almost nothing of a quiet sound goes through a diode
}
using MakeUps = std::array<std::array<MakeUp, 129>, 8>;
static const MakeUps& makeUps()
{
    static const auto t = []
    {
        MakeUps m;
        for (size_t s = 0; s < m.size(); ++s) for (size_t i = 0; i < m[s].size(); ++i) m[s][i] = shaperMakeUp (Shaper (s), shaperGain (Shaper (s), float (i) / 128));
        return m;
    }();
    return t;
}
void prepareWarps() { makeUps(); }

RemapTable::RemapTable (const Shape& s, int variant)
{
    const auto c = [&] (float x)
    {
        x = clamp (x, 0.0f, 1.0f);
        switch (variant)
        {
            case 1: return x < 0.5f ? 0.5f * s.at (2 * x) : 1 - 0.5f * s.at (2 - 2 * x);
            case 2: return s.at (0.5f - 0.5f * std::cos (float (kPi) * x));
            case 3: { const float n = std::min (3.0f, std::floor (4 * x)); return (n + s.at (4 * x - n)) / 4; }
            default: return s.at (x);
        }
    };
    for (int i = 0; i <= size; ++i) y[size_t (i)] = c (float (i) / size);
    for (int i = 0; i <= size; ++i)
    {
        // The steepest side: what matters is not to read too many harmonics.
        const float a = i > 0 ? y[size_t (i)] - y[size_t (i - 1)] : 0, b = i < size ? y[size_t (i + 1)] - y[size_t (i)] : 0;
        slope[size_t (i)] = size * (std::fabs (a) > std::fabs (b) ? a : b);
    }
}

WarpCoef warpCoef (int mode, float a, double frequency, double rate) noexcept
{
    a = clamp (a, 0.0f, 1.0f);
    using M = WarpMode;
    switch (mode)
    {
        case M::Off: return {};
        case M::Sync: case M::SoftSync: return { std::exp2 (4 * a) };
        case M::BendIn: case M::AsymUp: case M::Mirror: return { std::exp2 (3 * a) };
        case M::BendOut: case M::AsymDown: return { std::exp2 (-3 * a) };
        case M::Bend: case M::Asym: return { std::exp2 (6 * a - 3) };
        case M::Pwm: return { 1 / (1 - std::min (a, 0.98f)) };
        case M::Quantize: return { 0.5f * a * a }; // width of a stair
        case M::OddEven: return { 2 * a - 1 };
        // From one octave under the note to ten above.
        case M::LowPass: case M::HighPass: return { float (std::tan (kPi * clamp (frequency * double (std::exp2 (11 * a - 1)), 8.0, std::min (22000.0, rate * 0.45)) / rate)) };
        case M::Downsample: return { float (std::pow (400 / rate, double (a))) };
        default: break;
    }
    if (M::isShaper (mode))
    {
        const auto& t = makeUps()[size_t (mode - M::Tube)];
        const float p = a * 128; const int i = std::min (127, int (p));
        const auto &x = t[size_t (i)], &y = t[size_t (i + 1)];
        return { shaperGain (Shaper (mode - M::Tube), a), lerp (x.gain, y.gain, p - float (i)), lerp (x.offset, y.offset, p - float (i)) };
    }
    if (mode >= M::Fm && mode < M::Pd) return { 12 * a * a };
    if (mode >= M::Pd && mode < M::Am) return { 2 * a * a };
    return { a };
}
}
