#pragma once
#include "core/Lfo.h"
#include "core/Math.h"

namespace houle
{
// What can be heard inside a voice, and used to modulate an oscillator.
enum Node { NodeA, NodeB, NodeC, NodeSub, NodeNoise, NodeFilter1, NodeFilter2, numNodes };

struct WarpMode
{
    enum : int
    {
        Off, Sync, SoftSync, BendIn, BendOut, Bend, Pwm, AsymUp, AsymDown, Asym, Flip, Mirror, Remap1, Remap2, Remap3, Remap4,
        Quantize, OddEven, LowPass, HighPass, Tube, Soft, Hard, Diode, Fold, SineFold, Rectify, Lopsided, Downsample,
        Fm, Pd = Fm + numNodes, Am = Pd + numNodes, Rm = Am + numNodes, SpecBend = Rm + numNodes, SpecShift, SpecSmear, SpecGate, Count // the last ones for spectra only
    };
    static constexpr bool isRemap (int m) { return m >= Remap1 && m <= Remap4; }
    static constexpr bool isSpectral (int m) { return m >= SpecBend; }
    static constexpr bool isShaper (int m) { return m >= Tube && m <= Lopsided; }
    static constexpr int source (int m) { return m >= Fm && m < SpecBend ? (m - Fm) % numNodes : -1; } // the modulating node
};
struct WarpInfo { const char* id; const char* name; const char* group; const char* var; float amount; }; // var: name of the second setting; amount: where it starts
const WarpInfo& warpInfo (int mode);

// A curve drawn for Remap, ready for the audio thread: phase and slope. The variants fold it.
struct RemapTable
{
    static constexpr int size = 1024;
    std::array<float, size + 1> y {}, slope {};
    RemapTable() : RemapTable (Shape { { { 0, 0, 0 }, { 1, 1, 0 } } }, 0) {}
    float at (float x) const noexcept { const float p = x * size; const int i = std::min (int (p), size - 1); return lerp (y[size_t (i)], y[size_t (i + 1)], p - float (i)); }
    float slopeAt (float x) const noexcept { return slope[size_t (std::min (int (x * size), size))]; }
    RemapTable (const Shape&, int variant); // 0: as drawn, 1: mirrored, 2: along a cosine, 3: four times
};

using RemapSet = std::array<RemapTable, 4>; // the four variants of a curve
struct WarpSettings
{
    int mode[2] {};
    float amount[2] {}, var[2] {}, spread = 0; // spread: from one side of the unison to the other
};
// The main coefficient of a mode, and its make-up gain. Both glide linearly within a step.
struct WarpCoef { float k = 0, c = 1, offset = 0; };
WarpCoef warpCoef (int mode, float amount, double frequency, double rate) noexcept;
void prepareWarps(); // tables filled once, away from the audio thread
}
