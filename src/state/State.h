#pragma once
#include <juce_core/juce_core.h>
namespace houle { class Processor; }

// Container: "HOUL", format version, then chunks (4-character tag, size, bytes).
// Chunk "JSON" holds the structured data. Unknown chunks are skipped, so that an older version
// opens a newer file as well as it can.
namespace houle::state
{
constexpr int formatVersion = 1;
void save (Processor&, juce::MemoryBlock&);
bool load (Processor&, const void*, int size); // false, and nothing changed, when the data is damaged
}
