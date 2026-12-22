#pragma once
#include "plugin/Modules.h"
#include <array>
#include <atomic>

namespace houle::module
{
// A locked module stays as it is when another sound is loaded, made at random or mixed. Locks belong to
// the project, not to the sound.
constexpr int Arpeggiator = Arp1, Clips = Arp1 + 1, Effects = Arp1 + 2, NumLocks = Arp1 + 3; // these are locked as a whole
using Locks = std::array<bool, NumLocks>;
const char* lockName (int);
int lockOfModule (int);
int lockOf (int param); // of a parameter, -1 when nothing locks it

// Writes the locked modules of `now` into `next`: settings, content and the modulations that make sense
// there, those whose source is neither a macro nor something that is not locked. Modulations of `next`
// that would move a locked module are left out.
void keepLocked (const Sound& now, const Locks&, Sound& next);
}
