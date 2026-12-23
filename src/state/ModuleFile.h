#pragma once
#include "plugin/Modules.h"
#include "state/State.h"
#include <juce_core/juce_core.h>

namespace luma { struct Sound; }

// Presets of one module, or of a whole rack: a preset file in which everything else is as in Init.
namespace luma::state
{
juce::File moduleFolder (int module, int effectType = -1); // by kind: an oscillator of A fits B
juce::File rackFolder();
juce::Array<juce::File> filesOf (const juce::File& folder, const juce::String& kind = presetFiles);

juce::Result saveModule (const juce::File&, const Sound&, int module);
juce::Result loadModule (const juce::File&, module::Copy&, juce::StringArray& missing); // to be pasted
juce::File bankFolder (bool clips);                        // the twelve clips, or the twelve arpeggios
juce::Result saveBank (const juce::File&, const Sound&, bool clips);
juce::Result loadBank (const juce::File&, Processor&, bool clips, juce::StringArray& missing);
void setBank (Processor&, const Sound&, bool clips);       // one step of undo, like the next one
void clearBank (Processor&, bool clips);
juce::Result saveRack (const juce::File&, const Sound&, int rack);
juce::Result loadRack (const juce::File&, Processor&, int rack, juce::StringArray& missing); // one step of undo; it replaces what is there
}
