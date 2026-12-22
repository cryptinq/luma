#pragma once
#include <string>
#include <string_view>
#include <vector>

// The single source of truth for parameters. The interface, the matrix, the presets and the
// tests all derive from it. A published identifier is never renamed nor reused.
namespace houle
{
enum class Curve { Linear, Exponential, Power, Integer, Choice, Toggle };
enum class Unit { None, Percent, Bipolar, Gain, Hertz, Seconds, Decibels, Semitones, Cents, Degrees, Octaves, Pan, Ratio, Bpm, Key };
enum class Scope { Voice, Global };

struct ParamInfo
{
    std::string id, name;
    float min = 0, max = 1, def = 0;
    int digits = -1;                     // after the point, when the unit does not say
    Curve curve = Curve::Linear;
    float octaves = 0;           // Exponential: log (max / min), kept because the audio thread needs it at every step
    float skew = 1;              // Power: real = min + (max - min) * norm^skew
    Unit unit = Unit::None;
    Scope scope = Scope::Global;
    float decibels = 0;          // Percent: exponent from the value to a gain, 0 when it is not a level
    bool modulatable = true, automatable = true;
    std::vector<std::string> choices;

    bool discrete() const { return curve == Curve::Integer || curve == Curve::Choice || curve == Curve::Toggle; }
    int steps() const { return discrete() ? int (max - min + 1.5f) : 0; }
    float toReal (float norm) const noexcept;
    float toNorm (float real) const noexcept;
    float defaultNorm() const noexcept { return toNorm (def); }
    float snap (float norm) const noexcept { return discrete() ? toNorm (toReal (norm)) : norm; }
    std::string text (float norm) const;
    // Accepts units ("440 Hz", "1.2 k", "-6 dB", "250 ms") and note values ("1/8", "1/4t", "1/2d",
    // "2 bar") at the given tempo. Returns false when it cannot be read.
    bool parse (std::string_view text, float& norm, double bpm = 120) const;
};

const std::vector<ParamInfo>& registry();
int findParam (std::string_view id); // -1 when unknown
}
