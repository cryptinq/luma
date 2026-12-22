#pragma once
#include "core/Sample.h"
#include <juce_core/juce_core.h>

namespace houle::state
{
constexpr double longestNoise = 120; // seconds

// WAV, AIFF, FLAC, Ogg Vorbis, MP3. Null when it cannot be read or is longer than `longest`; error says why.
std::shared_ptr<const Sample> loadSample (const juce::File&, juce::String& error, double longest = longestNoise);
std::shared_ptr<const Sample> decodeSample (const void*, size_t size, const juce::String& name);
// 24-bit FLAC: what is loaded is already rounded to 24 bits, so nothing is lost.
bool encodeSample (const Sample&, juce::MemoryBlock&);
}
