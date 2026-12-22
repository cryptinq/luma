#pragma once
#include <juce_core/juce_core.h>
namespace houle { struct Sound; }

// Container: "HOUL", format version, then chunks (4-character tag, size, bytes).
//   JSON  structured data, parameters by identifier
//   WAVT  one embedded wavetable: index of the oscillator, name, 32-bit samples
// Unknown chunks are skipped, so that an older version opens a newer file as well as it can.
namespace houle::state
{
constexpr int formatVersion = 1;
void write (const Sound&, int editorWidth, juce::MemoryBlock&);
// False when the data is damaged: nothing is returned then. Missing values take their default.
bool read (const void*, int size, Sound&, int& editorWidth);
}
