#pragma once
#include "core/Math.h"
#include "core/Wavetable.h"

namespace houle
{
constexpr int kMaxUnison = 16;
constexpr int kMaxSegment = kTick * 4; // a step, at the highest oversampling

enum class Detune { Linear, Super, Exp, Inv, Random };
enum class Stack { Off, Octave1, Octave2, Fifth1, Fifth2, CentreDown12, CentreDown24 };

// How a note is spread over its unison voices.
struct UnisonSettings
{
    int voices = 1;
    float detune = 0.25f;        // 0 to 1, of range
    float range = 2;             // semitones, at full detune, from one side to the other
    float blend = 0.75f, width = 1;
    Detune law = Detune::Linear;
    Stack stack = Stack::Off;
    bool operator== (const UnisonSettings&) const = default;
};
struct UnisonLayout { int voices = 1; float semis[kMaxUnison] {}, gain[kMaxUnison] {}, pan[kMaxUnison] {}, side[kMaxUnison] {}; };
UnisonLayout layoutUnison (const UnisonSettings&) noexcept;

// What the oscillator must reach at the end of a step. Everything glides there linearly.
struct OscTargets
{
    float frequency = 440;       // Hz, before the unison
    float left = 1, right = 1;   // gains, level and pan included
    float position = 0;          // image, 0 to frames - 1
    float positionSpread = 0;    // images, from one side to the other
    bool smooth = false;         // between images, instead of one image at a time
    bool on = true;              // switched on and off within a few milliseconds
};

// A wavetable oscillator for one note, unison included.
class WavetableOsc
{
public:
    void prepare (double oversampledRate) noexcept { rate = oversampledRate; }
    // phase in cycles; random in [0, 1] is a share of a cycle, drawn for each unison voice.
    void start (float phase, float random, Random&) noexcept;
    void setPhases (const uint32_t* p) noexcept { std::copy (p, p + kMaxUnison, phases); fresh = true; count = 0; }
    const uint32_t* phase() const noexcept { return phases; }
    bool sounding() const noexcept { return count > 0; }
    void rest() noexcept { fresh = false; count = wanted = 0; } // off, and it was already silent

    void step (const Wavetable&, const UnisonLayout&, const OscTargets&, int samples) noexcept; // begins a step
    void render (const Wavetable&, float* left, float* right, float* mono, int n) noexcept;       // may split a step

private:
    struct Lane { int32_t inc = 0, dinc = 0; float l = 0, dl = 0, r = 0, dr = 0, pos = 0, dpos = 0, fade = 0; int level = 0; int32_t highest = 0; float gl = 0, gr = 0, fromL = 0, fromR = 0, semis = 0, side = 0; };
    void lane (const Wavetable&, int u, float* out, int n) noexcept;

    double rate = 96000;
    uint32_t phases[kMaxUnison] {};
    Lane lanes[kMaxUnison];
    int count = 0, wanted = 0;   // voices heard, voices asked for: the others fade in or out
    double glideAt = 0;          // since the number of voices changed, in samples
    bool fresh = true;
};
}
