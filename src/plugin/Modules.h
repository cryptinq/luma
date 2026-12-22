#pragma once
#include "engine/Patch.h"

namespace houle
{
class Processor;

// The parts of a sound that can be initialised, copied, pasted and swapped as a whole.
namespace module
{
enum : int { OscA, OscB, OscC, Sub, Noise, Filter1, Filter2, Env1, Lfo1 = Env1 + P::numEnvs, Count = Lfo1 + P::numLfos };

struct Copy
{
    int from = -1;
    std::vector<float> values;                           // of its parameters
    std::shared_ptr<const Wavetable> table;
    std::shared_ptr<const Sample> noise;
    std::array<Shape, 2> curves;                         // Remap for an oscillator, the shape for an LFO
    struct Line { Route route; float amount; int offset; }; // offset: which of its parameters is modulated
    std::vector<Line> lines;
};

const char* name (int);
int first (int);                                         // its parameters
int size (int);
bool alike (int a, int b);                               // a copy of one fits the other
Copy copy (const Processor&, int);
// Each is one step of undo.
void paste (Processor&, int, const Copy&, bool withModulations);
void initialise (Processor&, int);                       // also removes its modulations
void swapOscs (Processor&, int a, int b);                // whoever used one uses the other: the sound stays the same
void swapWarps (Processor&, int osc);
}
}
