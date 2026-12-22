#pragma once
#include "core/Math.h"
#include "core/Warp.h"
#include "core/Wavetable.h"
#include <utility>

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
struct UnisonLayout { int voices = 1; float semis[kMaxUnison] {}, gain[kMaxUnison] {}, pan[kMaxUnison] {}, side[kMaxUnison] {}, left[kMaxUnison] {}, right[kMaxUnison] {}; }; // left, right: gain and pan together
UnisonLayout layoutUnison (const UnisonSettings&) noexcept;

// What the oscillator must reach at the end of a step. Everything glides there linearly.
struct OscTargets
{
    float frequency = 440;       // Hz, before the unison
    float left = 1, right = 1;   // gains, level and pan included
    float position = 0;          // image, 0 to frames - 1
    float positionSpread = 0;    // images, from one side to the other
    bool smooth = false;         // between images, instead of one image at a time
    WarpSettings warp;
    bool on = true;              // switched on and off within a few milliseconds
};

// A wavetable oscillator for one note, unison included.
class WavetableOsc
{
public:
    void prepare (double oversampledRate) noexcept { rate = oversampledRate; fmSlow = float (12 / rate); }
    // phase in cycles; random in [0, 1] is a share of a cycle, drawn for each unison voice.
    void start (float phase, float random, Random&) noexcept;
    void setPhases (const uint32_t* p) noexcept { std::copy (p, p + kMaxUnison, phases); fresh = true; count = 0; }
    const uint32_t* phase() const noexcept { return phases; }
    bool sounding() const noexcept { return count > 0; }
    // Nothing glides any more: with the same targets, the next steps need not be prepared. hold() then keeps it all where it is.
    bool steady() const noexcept { return ! fresh && ! warped() && count == wanted && gate >= 1 && glideAt >= rate * 0.005; }
    void hold() noexcept { if (std::exchange (held, true)) return; for (int i = 0; i < count; ++i) { auto& v = lanes[i]; v.dinc = 0; v.dl = v.dr = v.dm = v.dpos = 0; } }
    bool closing() const noexcept { return gate < 1; } // its warp is about to change
    void rest() noexcept { fresh = false; count = wanted = 0; } // off, and it was already silent

    void step (const Wavetable&, const UnisonLayout&, const OscTargets&, int samples) noexcept; // begins a step
    // May split a step. mono: the whole note, whatever its level. mod: for each slot, the sound
    // that modulates it, or null for the oscillator itself (one sample late).
    void render (const Wavetable&, float* left, float* right, float* mono, int n, const std::array<const float*, 2>& mod = {}) noexcept;
    void setCurves (const RemapSet* one, const RemapSet* two) noexcept { curves[0] = one; curves[1] = two; } // drawn for each slot
    bool warped() const noexcept { return mode[0] || mode[1]; }
    int warpMode (int slot) const noexcept { return mode[slot]; } // the one being heard

private:
    struct Lane { int32_t inc = 0, dinc = 0; float l = 0, dl = 0, r = 0, dr = 0, pos = 0, dpos = 0, fade = 0; int level = 0; int32_t highest = 0; float gl = 0, gr = 0, fromL = 0, fromR = 0, semis = 0, side = 0, gm = 0, fromM = 0, m = 0, dm = 0; };
    // One slot for one unison voice: coefficients gliding within the step, and what it remembers.
    struct Stage
    {
        enum { K, Gain, Offset, Var, A1, A2, A3, size };
        std::array<float, size> now {}, d {}, goal {};
        float state[2][2] {};    // filter, two readings for Odd/Even
        float hold[2] {}, clock[2] { 1, 1 }, mean[2] {}, before = 0; // before: last sample of the modulator
        float amount = -1, wantedVar = -1, frequency = 0;            // what goal was computed for
        void clear() noexcept { for (auto& b : state) b[0] = b[1] = 0; for (int i = 0; i < 2; ++i) { hold[i] = mean[i] = 0; clock[i] = 1; } before = 0; }
    };
    struct Reading; // what the stages need while a segment is rendered
    void lane (const Wavetable&, int u, float* out, int n) noexcept;
    void warpedLane (const Wavetable&, int u, float* out, int n, const std::array<const float*, 2>& mod) noexcept;
    void designStages (int u, const OscTargets&, int samples, bool jump) noexcept;
    void apply (int stage, Reading&, const float* x, const float* dx, float* out, int n, int branch) noexcept;
    float probe (int stage, const Reading&, float x, float dx, int i) const noexcept;
    void readTable (const Reading&, const float* x, const float* dx, float* out, int n) const noexcept;

    double rate = 96000;
    uint32_t phases[kMaxUnison] {};
    Lane lanes[kMaxUnison];
    int count = 0, wanted = 0;   // voices heard, voices asked for: the others fade in or out
    double glideAt = 0;          // since the number of voices changed, in samples
    bool fresh = true, held = false;

    int mode[2] {};
    const RemapTable* remap (int s) const noexcept { return curves[s] ? &(*curves[s])[size_t (mode[s] - WarpMode::Remap1)] : nullptr; }
    const RemapSet* curves[2] {};
    Stage stages[kMaxUnison][2];
    float echo[kMaxUnison] {}, heldEcho[kMaxUnison] {};   // last sample of each voice, for those that modulate themselves
    float gate = 1, dgate = 0, fmSlow = 0; // closed for a moment while a mode changes
};
// One cycle as the interface shows it: warps applied, modulators silent.
void warpedCycle (const Wavetable&, float position, bool smooth, const WarpSettings&, const std::array<const RemapSet*, 2>& curves, float* out, int points) noexcept;
}
