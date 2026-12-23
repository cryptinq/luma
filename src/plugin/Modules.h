#pragma once
#include "engine/Patch.h"

namespace houle
{
class Processor;
struct Sound;

// The parts of a sound that can be initialised, copied, pasted and swapped as a whole.
namespace module
{
enum : int { OscA, OscB, OscC, Sub, Noise, Filter1, Filter2, Env1, Lfo1 = Env1 + P::numEnvs, Arp1 = Lfo1 + P::numLfos, Clip1 = Arp1 + P::numArps, Fx1 = Clip1 + P::numClips, Count = Fx1 + kFxSlots };

struct Copy
{
    int from = -1;
    std::vector<float> values;                           // of its parameters
    std::shared_ptr<const Wavetable> table;
    std::shared_ptr<const Sample> noise;
    Recordings recordings;
    FxPatch::Slot effect;
    std::array<Shape, 2> curves;                         // Remap for an oscillator, the shape for an LFO
    Path path;                                           // of an LFO
    std::shared_ptr<const DrawnFilter> drawn;            // of a filter
    std::shared_ptr<const houle::Clip> clip;
    std::shared_ptr<const ArpPattern> pattern;
    struct Line { Route route; float amount; int offset; int drives = -1; }; // offset: which of its parameters is modulated; drives: or the amount of which of these lines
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

// Where a module is: in a rack, or in a lane of one of its splitters.
struct Place
{
    int rack = 0, splitter = -1, lane = 0;
    Place (int r = 0, int s = -1, int l = 0) : rack (r), splitter (s), lane (l) {}
    bool operator== (const Place&) const = default;
};
std::vector<int>& listOf (FxPatch&, const Place&);
bool placeOf (const FxPatch&, int slot, Place&, int& index); // false: nowhere

// Effects. at: position in the list, -1 for the end. They return the slot, or -1 when all are taken.
bool takes (const Processor&, int m, const Copy&); // whether it can be pasted there: a splitter does not go in a lane
int addEffect (Processor&, const Place&, int type, int at = -1); // a splitter goes in a rack only
void removeEffect (Processor&, int slot);                // with its modulations, and what its lanes hold
void moveEffect (Processor&, int slot, const Place&, int at); // at: before which module of the present list
int duplicateEffect (Processor&, int slot);              // right after it, modulations and lanes included
}
}
