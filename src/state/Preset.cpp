#include "state/Preset.h"
#include "plugin/Processor.h"
#include "state/State.h"

namespace houle::state
{
juce::File presetFolder() { return userFolder().getChildFile ("Presets"); }

bool readHead (const juce::File& f, PresetHead& h)
{
    juce::FileInputStream in (f);
    char start[4], tag[4];
    if (! in.openedOk() || in.read (start, 4) != 4 || std::memcmp (start, "HOUL", 4) != 0) return false;
    in.readInt();
    if (in.read (tag, 4) != 4 || std::memcmp (tag, "META", 4) != 0) return false; // always the first one
    const int n = in.readInt();
    if (n < 0 || n > 1 << 20 || n > in.getNumBytesRemaining()) return false;
    juce::MemoryBlock b;
    in.readIntoMemoryBlock (b, n);
    return readAbout (b.getData(), b.getSize(), h.name, h.about);
}

juce::Result savePreset (const juce::File& f, const Sound& s, bool embed)
{
    juce::MemoryBlock b;
    Extras e;
    e.embed = e.complete = embed;
    write (s, e, b);
    if (b.getSize() > size_t (1) << 30) return juce::Result::fail ("With its content inside, this preset would take more than 1 GB. Save it with its content named only.");
    if (! f.getParentDirectory().createDirectory()) return juce::Result::fail ("The folder " + f.getParentDirectory().getFullPathName() + " cannot be created.");
    // Through a temporary file: a full disk does not destroy what was there.
    if (! f.replaceWithData (b.getData(), b.getSize())) return juce::Result::fail ("The preset could not be written to " + f.getFullPathName() + ". Is the disk full, or protected?");
    return juce::Result::ok();
}

juce::Result loadPreset (const juce::File& f, Sound& s, juce::StringArray& missing)
{
    if (! f.existsAsFile()) return juce::Result::fail ("\"" + f.getFileNameWithoutExtension() + "\" is not there any more. Its folder may have been moved or renamed.");
    juce::MemoryBlock b;
    if (f.getSize() > juce::int64 (1) << 30 || ! f.loadFileAsData (b)) return juce::Result::fail ("\"" + f.getFileNameWithoutExtension() + "\" cannot be opened.");
    Extras e;
    if (! read (b.getData(), int (b.getSize()), s, e)) return juce::Result::fail ("\"" + f.getFileNameWithoutExtension() + "\" is damaged, or is not a preset of " HOULE_NAME ". The sound has not changed.");
    missing = e.missing;
    return juce::Result::ok();
}
}
