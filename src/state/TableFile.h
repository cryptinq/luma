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
// How light a picture is, line after line from the top, at most that wide and that high. Empty when it cannot be read.
std::vector<float> readLight (const juce::File&, int widest, int highest, int& width, int& height, juce::String& error);

// The images as they are when the file says their size ("clm " block) or is made of images of 2048
// samples; otherwise by its average pitch. A picture gives one image for each of its lines.
LoadedTable loadTable (const juce::File&);
int plainImages (const juce::File&);         // how many images, when it can be read without any analysis; otherwise 0. Quick: nothing is decoded
// size: for Fixed, in samples or as a note, which is then that of this file.
LoadedTable importTable (const juce::File&, table::Import, const juce::String& size = {});
LoadedTable importCycles (const juce::Array<juce::File>&); // each file is one image
bool saveTable (const juce::File&, const table::Frames&);
juce::File withWav (const juce::File&);      // "Pad 1.5" becomes "Pad 1.5.wav"

// The sound itself becomes a table: one oscillator with its warps, along its position, or everything
// (-1), turn after turn of a held low note.
std::shared_ptr<const Wavetable> capture (const Sound&, int osc);
}
