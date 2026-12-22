#pragma once
#include "state/Factory.h"
#include "state/State.h"
#include "plugin/Processor.h"

// A file (preset or state of a project), or the name of a preset that comes with Houle.
inline bool findPreset (const juce::String& what, const juce::File& file, houle::Processor& p)
{
    if (file.existsAsFile())
    {
        juce::MemoryBlock d;
        houle::Sound s;
        houle::state::Extras x;
        if (! file.loadFileAsData (d) || ! houle::state::read (d.getData(), int (d.getSize()), s, x)) return false;
        p.setStateInformation (d.getData(), int (d.getSize()));
        return true;
    }
    for (size_t i = 0; i < houle::factory::presets().size(); ++i)
        if (what.equalsIgnoreCase (juce::String (houle::factory::presets()[i].name))) { p.setSound (houle::factory::preset (i)); return true; }
    return false;
}
