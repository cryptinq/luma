#pragma once
#include "state/Preset.h"
#include <vector>

namespace houle::state
{
// Every preset that can be loaded: those that come with Houle, then those of the disk.
struct Entry
{
    int factory = -1;                    // its index, or
    juce::File file;
    juce::String id, name, folder;       // id: "factory/Name" or the path from the folder of presets, always with "/"
    About about;
    bool favourite = false;
    juce::String searched;               // everything written about it, in lower case
};
std::vector<Entry> scan();               // reads the disk: on a thread of its own
juce::Result load (const Entry&, Sound&, juce::StringArray& missing);

// Every word must be found somewhere. "tag:dark", "author:x", "in:bass" ask for one place only.
bool matches (const Entry&, const juce::String& lowerCaseSearch);

juce::StringArray favourites();
bool setFavourite (const juce::String& id, bool on);

// Packs: a zip of presets, with the wavetables and noises they name. Nothing is ever written outside
// Houle's folder, nor over a file that is already there.
struct Imported { int added = 0, kept = 0; juce::String error; }; // kept: a file of that name was there, and it is another one
Imported importPack (const juce::File& zip);
juce::Result exportPack (const juce::File& zip, const std::vector<Entry>&, const juce::String& packName);
}
