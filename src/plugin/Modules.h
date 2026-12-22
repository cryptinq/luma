#pragma once
#include "engine/Patch.h"

namespace houle
{
class Processor;
struct Sound;

// The parts of a sound that can be initialised, copied, pasted and swapped as a whole.
namespace module
{
enum : int { OscA, OscB, OscC, Sub, Noise, Filter1, Filter2, Env1, Lfo1 = Env1 + P::numEnvs, Fx1 = Lfo1 + P::numLfos, Count = Fx1 + kFxSlots };

struct Copy
{
    int from = -1;
    std::vector<float> values;                           // of its parameters
    std::shared_ptr<const Wavetable> table;
    std::shared_ptr<const Sample> noise;
    FxPatch::Slot effect;
    std::array<Shape, 2> curves;                         // Remap for an oscillator, the shape for an LFO
    struct Line { Route route; float amount; int offset; }; // offset: which of its parameters is modulated
    std::vector<Line> lines;
};

const char* name (int);
int first (int);                                         // its parameters
int size (int);
bool alike (int a, int b);                               // a copy of one fits the other
Copy copy (const Processor&, int);
Copy copy (const Sound&, int);
// Each is one step of undo.
void paste (Processor&, int, const Copy&, bool withModulations);
void initialise (Processor&, int);                       // also removes its modulations
void swapOscs (Processor&, int a, int b);                // whoever used one uses the other: the sound stays the same
void swapWarps (Processor&, int osc);

// Effects. at: position in the rack, -1 for the end. They return the slot, or -1 when all are taken.
int addEffect (Processor&, int rack, int type, int at = -1);
void removeEffect (Processor&, int slot);                // and its modulations
void moveEffect (Processor&, int slot, int rack, int at); // at: before which module of the present list
int duplicateEffect (Processor&, int slot);              // right after it, modulations included
}
}
