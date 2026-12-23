#pragma once
#include "core/Instrument.h"
#include <juce_core/juce_core.h>

namespace houle::state
{
constexpr double longestSample = 600;              // seconds
constexpr double largestInstrument = 3e9;          // bytes in memory
constexpr double largestEmbedded = 128e6;          // above that, a project only says where the instrument is; a preset or a pack still carries it
inline juce::File sampleFolder();
inline juce::File instrumentFolder();

struct LoadedInstrument
{
    std::shared_ptr<const Instrument> instrument;  // null when nothing can be played
    juce::String error;                            // why
    juce::StringArray missing, ignored;            // files that could not be read; opcodes this version does not follow
};
// also: another folder where the recordings may be, looked through down to its last folder.
LoadedInstrument loadInstrument (const juce::File& sfz, const juce::File& also = {}, const std::function<void (float)>& progress = {});
// The file that an instrument was read from: as a sound writes it, and back. None when it is nowhere to be found.
juce::String placeOfInstrument (const juce::File&);
juce::File findInstrument (const juce::String& place);
juce::File findFolder (const juce::String& place);     // where its recordings were, when it was elsewhere
// The whole of it, for a sound that carries what it needs.
bool encodeInstrument (const Instrument&, juce::MemoryBlock&);
std::shared_ptr<const Instrument> decodeInstrument (const void*, size_t);

juce::File userFolder();
inline juce::File sampleFolder() { return userFolder().getChildFile ("Samples"); }
inline juce::File instrumentFolder() { return userFolder().getChildFile ("Multisamples"); }
}
