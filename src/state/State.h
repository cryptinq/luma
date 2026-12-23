#pragma once
#include "core/Lfo.h"
#include <juce_core/juce_core.h>
#include <array>
namespace luma { struct Sound; struct About; }

// Container: "LUMA" ("HOUL" under the first name of the project, read all the same), format version, then chunks (4-character tag, size, bytes).
//   META  always the first one: name, category, tags, author, notes, in JSON
//   JSON  structured data, parameters by identifier
//   WAVT  one embedded wavetable: index of the oscillator, name, 32-bit samples
//   SAMP  the recording of an oscillator, INST its instrument: index of the oscillator, then what it is made of
//   NOIS  the noise, when it comes from a file: name, FLAC
// Unknown chunks are skipped, so that an older version opens a newer file as well as it can.
namespace luma::state
{
inline constexpr const char* notInThisVersion = " (unknown to this version)"; // after the name of a content of ours that is missing
// 1: every value from 0 to 1.
// 2: lists by name, whole numbers as they are, the others as [0 to 1, real value]. The first of the
//    two is exact; the second takes over when the range of the parameter has changed since.
constexpr int formatVersion = 2;
inline bool isOurs (const void* start) { return std::memcmp (start, "LUMA", 4) == 0 || std::memcmp (start, "HOUL", 4) == 0; } // the first 4 bytes of a file
// What is saved has the extension of today; what is read may still have that of the first name.
inline constexpr const char* presetFiles = "*." LUMA_PRESET_EXTENSION ";*.houle";
inline bool isPreset (const juce::String& name) { return name.endsWithIgnoreCase ("." LUMA_PRESET_EXTENSION) || name.endsWithIgnoreCase (".houle"); }
struct Extras // saved with the project, not with the sound
{
    int editorWidth = 0;
    std::array<int, 128> controllers;
    juce::StringArray locks;             // names of the locked modules
    bool embed = true;                   // writing: wavetables and noises that are files of the user's folder too
    bool complete = false;               // writing: instruments too large for a project go inside as well
    juce::StringArray missing;           // reading: what the sound asks for and cannot be found
    Extras() { controllers.fill (-1); }
};
void write (const Sound&, const Extras&, juce::MemoryBlock&);
// False when the data is damaged: nothing is returned then. Missing values take their default.
bool read (const void*, int size, Sound&, Extras&);

bool readAbout (const void*, size_t, juce::String& name, About&); // the META chunk

juce::var fromJson (const juce::String&); // void when it is not JSON, or holds a number nobody writes
juce::String shapeToText (const Shape&);
bool textToShape (const juce::String&, Shape&);
juce::File usualFolder(); // for the user's content, when the preferences name no other
juce::File userFolder(); // where the user's content lives, or $LUMA_USER_DIR
}
