#pragma once
#include "core/TableEdit.h"
#include <string>

namespace houle::table
{
enum class Import { Average, Follow, FollowZero, Fixed, Fft256, Fft512, Fft1024, Fft2048, Estimate, Count };
const char* name (Import);

// Length of one turn, in samples, near the middle of `at`; 0 when the sound has no pitch there.
double periodAt (const std::vector<float>& x, int at, double rate);
double averagePeriod (const std::vector<float>& x, double rate);

struct Imported { Frames frames; double period = 0; std::string error; };
// size: samples in one turn, for Fixed. Long sounds: 256 images spread over the whole of it.
Imported fromAudio (const std::vector<float>& x, double rate, Import, double size = kFrameSize);
Imported fromCycles (const std::vector<std::vector<float>>&);       // several files of one turn each
Frames fromPicture (const std::vector<float>& luminance, int width, int height); // 0 to 1, each line becomes an image

// "2048", "512.5" or a note such as "F#1" (then for this rate); 0 when it says neither.
double sizeFromText (const std::string&, double rate = 44100);

// WAV, 32-bit float, mono, with the "clm " block that tells the size of the images.
std::vector<unsigned char> toWav (const Frames&);
int frameSizeIn (const unsigned char* file, size_t size);           // of the "clm " block, 0 without one
}
