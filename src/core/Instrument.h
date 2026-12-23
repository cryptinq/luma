#pragma once
#include "core/Sample.h"
#include <functional>
#include <map>

namespace houle
{
// Envelope of a zone, in seconds. What it is worth at any time is worked out directly: nothing to remember.
struct ZoneEnvelope
{
    float delay = 0, attack = 0, hold = 0, decay = 0, sustain = 1, release = 0.001f;
    float held (double t) const noexcept;                   // t seconds after the key went down
    float at (double t, double released) const noexcept;    // released: when it went up, below 0: not yet
    bool operator== (const ZoneEnvelope&) const = default;
};

// One recording of an instrument, and the keys and velocities it is for.
struct Zone
{
    std::shared_ptr<const Sample> sample;
    int lowKey = 0, highKey = 127, lowVelocity = 0, highVelocity = 127;
    float root = 60, tune = 0, track = 1;    // key, semitones, semitones for each key
    float gain = 1, pan = 0, velocity = 1;   // velocity: how much it matters for the level
    float start = 0, end = 1, loopStart = 0, loopEnd = 1; // 0 to 1
    enum : int { NoLoop, Loop, Sustain, OneShot }; // Sustain: until the key goes up; OneShot: to its end, whatever the key does
    bool loops() const noexcept { return loop == Loop || loop == Sustain; }
    int loop = NoLoop;
    float lowRandom = 0, highRandom = 1;
    int sequence = 1, position = 1;          // round robin: `position` out of `sequence`
    ZoneEnvelope env;
    bool operator== (const Zone&) const = default;
};

class Instrument
{
public:
    static constexpr int layers = 4;         // zones that one note may play together
    std::string name, file;                  // file: the SFZ it comes from, empty when unknown
    std::string folder;                      // where its recordings were found, when it is elsewhere
    int missing = 0;                         // recordings that could not be read
    std::vector<std::string> ignored;        // what its file asks for and is not followed
    std::vector<Zone> zones;
    bool tooMany() const;                    // somewhere, more than `layers` zones would play together
    int find (int key, int velocity, float random, uint32_t turn, const Zone* (&found)[layers]) const noexcept;
    double memory() const;                   // bytes
    bool operator== (const Instrument&) const = default;
};

// --- SFZ. Not for the audio thread.
namespace sfz
{
using Region = std::map<std::string, std::string>;     // what applies to one region, headers above it included
struct Text { std::vector<Region> regions; std::vector<std::string> ignored; std::string error; };
// include: gives the text of another file, or false.
Text parse (const std::string&, const std::function<bool (const std::string&, std::string&)>& include = {});
std::string samplePath (const Region&);                // relative to the file, "/" between folders
struct Loop { double start = -1, end = -1; int root = -1; double tune = 0; }; // what a WAV file may say of itself, samples
Zone zone (const Region&, std::shared_ptr<const Sample>, const Loop& inFile);
int note (const std::string&, int otherwise);          // "60", "c4" (60), "F#3"
std::string write (const Zone&, const std::string& sample); // a region that reads back as the same zone
}
}
