#pragma once
#include "state/Factory.h"
#include "state/State.h"
#include "plugin/Processor.h"

// A file (preset or state of a project), or the name of a preset that comes with Luma.
inline bool findPreset (const juce::String& what, const juce::File& file, luma::Processor& p)
{
    if (file.existsAsFile())
    {
        juce::MemoryBlock d;
        luma::Sound s;
        luma::state::Extras x;
        if (! file.loadFileAsData (d) || ! luma::state::read (d.getData(), int (d.getSize()), s, x)) return false;
        p.setStateInformation (d.getData(), int (d.getSize()));
        return true;
    }
    for (size_t i = 0; i < luma::factory::presets().size(); ++i)
        if (what.equalsIgnoreCase (juce::String (luma::factory::presets()[i].name))) { p.setSound (luma::factory::preset (i)); return true; }
    return false;
}
