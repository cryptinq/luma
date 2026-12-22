#pragma once
#include "core/TableImport.h"
#include <juce_core/juce_core.h>

namespace houle { struct Sound; }

// Wavetables as files. Nothing here belongs to the audio thread; loading may be done on any other.
namespace houle::state
{
struct LoadedTable
{
    std::shared_ptr<const Wavetable> table;
    juce::String error;                      // says what to do, when there is no table
    double period = 0;                       // samples in one turn, as found or asked
};
extern const char* const tableFiles;         // patterns for a file chooser
extern const char* const soundFiles;
bool isTableFile (const juce::String& path);
juce::File tableFolder();

// The images as they are when the file says their size ("clm " block) or is made of images of 2048
// samples; otherwise by its average pitch. A picture gives one image for each of its lines.
LoadedTable loadTable (const juce::File&);
bool isPlainTable (const juce::File&);       // it can be read without any analysis
LoadedTable importTable (const juce::File&, table::Import, double size = kFrameSize);
LoadedTable importCycles (const juce::Array<juce::File>&); // each file is one image
bool saveTable (const juce::File&, const table::Frames&);

// The sound itself becomes a table: one oscillator with its warps, along its position, or everything
// (-1), turn after turn of a held low note.
std::shared_ptr<const Wavetable> capture (const Sound&, int osc);
}
