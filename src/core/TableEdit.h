#pragma once
#include "core/Formula.h"
#include "core/Wavetable.h"
#include <cstdint>

namespace houle::table
{
// The images of a wavetable one after the other: a multiple of 2048 samples, from 1 to 256 images.
// Everything here belongs to the editor: never on the audio thread.
using Frames = std::vector<float>;
struct Range { int first = 0, last = 0; };
inline int count (const Frames& f) { return int (f.size() / size_t (kFrameSize)); }
inline float* frame (Frames& f, int k) { return f.data() + size_t (k) * kFrameSize; }
inline const float* frame (const Frames& f, int k) { return f.data() + size_t (k) * kFrameSize; }

// --- Order of the images
void insert (Frames&, int at, const Frames& what);      // as many as there is room for
void remove (Frames&, Range);                           // one image always stays
void keep (Frames&, Range);
void move (Frames&, Range, int before);                 // before which image of the present order
void reduce (Frames&, int wanted);                      // evenly spread
void reverse (Frames&);
enum class SortBy { PeakHarmonic, Brightness, PeakAmount, Richness, HighestHarmonic, Fundamental, Shuffle, Count };
void sort (Frames&, SortBy, uint64_t seed = 1);

// --- Drawing, from sample a to sample b excluded, y0 and y1 at the two ends
enum class Pen { Flat, RampUp, RampDown, Line, Sine, HalfSine, CurveUp, CurveDown, Noise, Smooth, Count };
void draw (float* frame, int a, int b, Pen, float y0, float y1, uint64_t seed = 1);

// --- Harmonics: x = sum of amplitude[h] * sin (2 pi h t + phase[h])
struct Spectrum { std::vector<float> amplitude, phase; }; // 1025 values, [0] is the offset
Spectrum analyse (const float* frame);
void synthesise (const Spectrum&, float* frame);
enum class Harmonics { Saw, ClearLow, ClearHigh, KeepOdd, KeepEven, OctaveUp, RandomAmplitude, RandomPhase, ZeroPhase, Fade, Count };
void change (float* frame, Harmonics, int harmonic, uint64_t seed = 1); // harmonic: from where, for the two "clear"

// --- Processes. size: what the grid is worth, in samples
enum class Process
{
    Normalise, NormaliseTogether, RemoveOffset, RemoveFundamental, FadeEdges, CrossfadeEdges, FlipVertical, FlipHorizontal,
    ZeroCrossing, LowPass, HighPass, Reduce, Silence, AlignPhases, SamePhases, SameSpectrum, BlurHarmonics, BlurFrames, Halve, Double, Pwm, Count
};
bool wholeTable (Process);                              // changes the number of images: the range is not used
void apply (Frames&, Range, Process, int size, int selected);

enum class Morph { Crossfade, Spectral, SpectralZeroFundamental, SpectralZeroPhases, Count };
void morph (Frames&, Morph, int wanted = kMaxFrames);   // the images there become landmarks

// The formula writes the selected image, or all of them if it speaks of y or z. An empty table becomes 256 images.
void apply (Frames&, const Formula&, int selected, uint64_t seed = 1);
}
