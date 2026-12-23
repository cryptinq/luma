#pragma once
#include "core/Oscillator.h"
#include "core/PostWarp.h"
#include "core/Sample.h"

namespace houle
{
struct ReadMode { enum : int { OneShot, Forward, Backward, PingPong, Tail, Count }; };

// What a recording must reach at the end of a step. Places go from 0 to 1, over the whole recording.
struct RecordingTargets
{
    double speed = 1;            // 1: as it was recorded; below 0, backwards
    float frequency = 440;       // of the note, for the warps
    float start = 0, end = 1, loopStart = 0, loopEnd = 1, fade = 0;
    int mode = ReadMode::OneShot;
    bool leave = false;          // goes out of the loop, to the end
    float left = 1, right = 1;
    WarpSettings warp;
    bool on = true;
};

// Reads a recording for one note, unison included.
class RecordingOsc
{
public:
    void prepare (double oversampledRate, bool oversampled) noexcept { rate = oversampledRate; fastest = oversampled ? 1.4 : 1.0; for (auto& v : lanes) v.warp.prepare (rate); }
    // from: places after the start; random: how much it varies from one voice of the unison to the next. rising: it
    // enters within a few milliseconds.
    void start (float from, float random, Random&, bool rising) noexcept;
    void rest() noexcept { count = wanted = 0; fresh = true; }
    bool sounding() const noexcept { return count > 0; }
    bool closing() const noexcept { return count > 0 && lanes[0].warp.closing(); }
    int warpMode (int slot) const noexcept { return lanes[0].warp.warpMode (slot); }
    void step (const Sample&, const UnisonLayout&, const RecordingTargets&, int samples) noexcept;
    // mod: for each slot, what modulates it, or null for the oscillator itself.
    void render (const Sample&, float* left, float* right, float* mono, int n, const PostWarp::Mods& mod = {}) noexcept;
    float shownPlace (const Sample& s) const noexcept { return count > 0 ? float (lanes[0].at / std::max (1, s.length())) : -1.0f; }

private:
    struct Lane
    {
        double at = 0, speed = 1, dspeed = 0;    // samples of the recording
        double old = 0; float left = 0, dleft = 0; int oldWay = 1; float alike = 0; // the place being left, how much of it is still heard, how alike both are
        int way = 1;                             // 1 or -1: ping-pong and backward loops turn round
        bool inLoop = false, alive = false;
        float l = 0, r = 0, m = 0, dl = 0, dr = 0, dm = 0, gl = 0, gr = 0, gm = 0, fromL = 0, fromR = 0, fromM = 0, side = 0, first = 0;
        int level = 0, was = 0; float mix = 1, dmix = 0; // the rate being read, and the one before
        PostWarp warp;
    };
    void leap (const Sample&, Lane&, double to, int way, double length) noexcept;
    void turn (const Sample&, Lane&) noexcept;
    double rate = 96000, fastest = 1.4;
    Lane lanes[kMaxUnison];
    int count = 0, wanted = 0;
    double glideAt = 0;
    bool fresh = true, rises = false;
    float gate = 1, dgate = 0;   // on and off
    double a = 0, b = 1, la = 0, lb = 1, fade = 0, size = 1, perCycle = 100; // start, end, loop: samples
    int mode = 0; bool leave = false;
};

// The place where grains and spectra are taken. It has no sound of its own: what surrounds it hides the seams of a loop.
struct ReadingHead
{
    struct Bounds { float start = 0, end = 1, loopStart = 0, loopEnd = 1; int mode = ReadMode::Forward; bool leave = false; };
    double at = 0;                                                       // samples
    int way = 1;
    bool inLoop = false, ended = false;
    void begin (double size, const Bounds&, double by, double share) noexcept; // share: of what is read, from its beginning
    void move (double size, const Bounds&, double by) noexcept;
    double inside (double size, const Bounds&, double where, double span) const noexcept; // another place, brought back into what is read; span: what is read from there
    static bool loop (double size, const Bounds&, double& from, double& to) noexcept;     // where a loop that goes round begins and ends
};

// Tools of the editor of recordings. None of them is for the audio thread.
namespace recording
{
struct Loop { float start = 0, end = 1; };
Loop findLoop (const Sample&, float from, float to);             // the cleanest one between these places
float nearestZero (const Sample&, float at, double within = 0.02); // seconds; where both sides cross zero, or nearly
std::vector<float> slices (const Sample&, float threshold);      // places of the attacks, the start first. threshold: 0 (all) to 1 (none)
struct Attacks { int hop = 1; std::vector<double> rise; };       // what takes long to find, for every threshold
Attacks attacks (const Sample&);
std::vector<float> slices (const Sample&, const Attacks&, float threshold);
std::vector<float> grid (const Sample&, int parts);
double pitchOf (const Sample&);                                  // Hz of the note that is heard, 0: none
std::shared_ptr<const Sample> cut (const Sample&, float from, float to);
std::shared_ptr<const Sample> reverse (const Sample&);
std::shared_ptr<const Sample> normalise (const Sample&);
std::shared_ptr<const Sample> fadeEdges (const Sample&, double seconds);
int noteInName (const std::string&);                             // "Bass F#2": 54 (C3 is 60), -1 when there is none
}
}
