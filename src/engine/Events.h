#pragma once
#include <cstdint>
namespace houle
{
struct MidiEvent { int offset; uint8_t status, d1, d2; };

struct Transport
{
    bool playing = false, looping = false;
    double bpm = 120, ppq = 0;       // position of the block's first sample, in quarter notes
    double seconds = 0;              // same position, in seconds
    double loopStart = 0, loopEnd = 0;
    int numerator = 4, denominator = 4;
    double bar = 0;                  // where a bar of the song begins, in quarter notes
};
}
