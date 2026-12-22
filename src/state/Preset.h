#pragma once
#include "engine/Patch.h"
#include <juce_core/juce_core.h>

namespace houle { struct Sound; }

// Presets on disk: the state of the sound (State.h), preceded by what is said about it.
namespace houle::state
{
juce::File presetFolder();

// Only what is said about it, without its sound: a folder of thousands is listed quickly.
struct PresetHead { juce::String name; About about; };
bool readHead (const juce::File&, PresetHead&);

// embed: the wavetables and the noise of the user go with it. Otherwise those that are files of
// Houle's folder are only named, and the others go with it all the same.
juce::Result savePreset (const juce::File&, const Sound&, bool embed);
// An error says what to do; `missing` names what the preset asks for and cannot find: it plays without.
juce::Result loadPreset (const juce::File&, Sound&, juce::StringArray& missing);

// The category of the presets of a module or of a rack, so that they are not taken for sounds.
inline constexpr const char* moduleMark = "Module";
inline juce::Result isModule (const juce::String& name) { return juce::Result::fail ("\"" + name + "\" is the preset of a module: load it from the menu of that module."); }
}
