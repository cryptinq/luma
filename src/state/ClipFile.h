#pragma once
#include "engine/Patch.h"
#include <juce_core/juce_core.h>

// Clips to and from MIDI files, and from a recording cut into slices.
namespace houle::state
{
constexpr const char* midiFiles = "*.mid;*.midi";
bool isMidi (const juce::File&);
juce::Result readMidi (const juce::File&, Clip&);        // every track at once; the name of the file becomes that of the clip
juce::Result writeMidi (const juce::File&, const Clip&);
Clip clipOfSlices (const Recordings&, int firstKey, double bpm); // each slice at its own time, on its own key
}
