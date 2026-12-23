#pragma once
#include "core/Recording.h"

namespace houle
{
struct GrainWindow
{
    enum : int { Hann, Welch, Gauss, Blackman, Triangle, Trapezoid, Fall, Rise, Count };
    static constexpr int points = 256, amounts = 65;
    float y[points + 3] {};                  // from one point before the beginning to one after the end
    float mean = 1, power = 1;               // of the window, and of its square
    // amount: 0 very soft, 0.5 the shape itself, 1 nearly square.
    static const GrainWindow& of (int shape, float amount) noexcept;
    static void prepare();                   // fills the tables, away from the audio thread
};

// Where a cloud of grains reads, how it is made, and by how much each grain differs.
struct GrainTargets
{
    double scan = 1;                         // of the reading head: 1 as it was recorded, 0 stands still, below 0 backwards
    double speed = 1;                        // of the inside of a grain: the pitch
    float frequency = 440;                   // of the note, for the warps
    ReadingHead::Bounds bounds;
    float position = 0;                      // from the head, in the whole recording
    float density = 8, length = 0.1f;        // grains at once, seconds
    float backwards = 0;                     // how many of them
    int window = GrainWindow::Hann; float amount = 0.5f;
    float randomPosition = 0, randomLength = 0, randomPitch = 0, randomPan = 0, randomWarp = 0; // seconds, share, semitones, 0 to 1
    float left = 1, right = 1;
    WarpSettings warp;
    bool on = true;
};

struct Grain
{
    double at = 0, ratio = 1;                // place in the recording, its own part of the pitch
    double window = 0, dwindow = 0;          // 0 to 1 along the grain
    float left = 1, right = 1, gain = 1, bias = 0; // bias: of its warps
    const GrainWindow* shape = nullptr;
    int wait = 0;                            // samples before it begins
    int lane = 0, way = 1;
    int level = 0, was = 0;                  // of the recording: now, and in the step before
    float fade = 1, dfade = 0;               // when it must come or go before its window does
    PostWarp warp;
};

// The grains of an oscillator, for all the notes: never more than that.
struct GrainPool
{
    static constexpr int most = 256;
    GrainPool() { clear(); }
    void clear() noexcept { left = most; asked = 0; waits = trims = false; for (int i = 0; i < most; ++i) free[i] = uint16_t (most - 1 - i); }
    void prepare (double rate) noexcept { clear(); for (auto& g : grains) g.warp.prepare (rate); }
    int take() noexcept { return left > 0 ? int (free[--left]) : -1; }
    void give (int i) noexcept { free[left++] = uint16_t (i); }
    int used() const noexcept { return most - left; }
    int room() const noexcept { return left; }
    // Everyone says how many grains it would like. When that is too many, all get the same share of what they ask.
    void ask (double& mine, double now) noexcept { asked = std::max (0.0, asked + now - mine); mine = now; }
    double share() const noexcept { return asked > most ? most / asked : 1.0; }
    void beginStep() noexcept { trims = waits; waits = false; }
    void wait() noexcept { waits = true; }   // a new note finds no room: the others let go of what they have in excess
    bool mustTrim() const noexcept { return trims; }
    Grain grains[most];
private:
    uint16_t free[most];
    int left = most;
    double asked = 0;
    bool waits = false, trims = false;
};

// The cloud of one note, unison included.
class GrainOsc
{
public:
    void prepare (double oversampledRate, bool oversampled) noexcept { rate = oversampledRate; fastest = oversampled ? 1.4 : 1.0; asking = 0; rest (nullptr); } // the pool is prepared too
    void start (float from, float random, Random&, bool rising) noexcept;
    void rest (GrainPool*) noexcept;
    bool sounding() const noexcept { return alive; }
    bool closing() const noexcept { return alive && count > 0 && shut; }
    int warpMode (int slot) const noexcept { return modes[slot]; }
    void step (const Sample&, const UnisonLayout&, const GrainTargets&, GrainPool&, Random&, int samples) noexcept;
    void render (const Sample&, GrainPool&, float* left, float* right, float* mono, int n, const PostWarp::Mods& = {}) noexcept;
    float shownPlace (const Sample& s) const noexcept { return alive ? float (head.at / std::max (1, s.length())) : -1.0f; }
    int show (const Sample&, const GrainPool&, float* places, int most) const noexcept; // where each grain reads

private:
    double rate = 96000, fastest = 1.4;
    ReadingHead head;
    ReadingHead::Bounds bounds;
    double pace = 0, size = 1;               // of the head, for one sample; of the recording
    double next[kMaxUnison] {};              // samples until the next grain of each voice of the unison
    float first = 0, spread[kMaxUnison] {};
    uint16_t mine[GrainPool::most];
    int count = 0, voices = 0, modes[2] {};
    float gate = 1, dgate = 0;
    float gl[kMaxUnison] {}, gr[kMaxUnison] {}, gm[kMaxUnison] {}, dl[kMaxUnison] {}, dr[kMaxUnison] {}, dm[kMaxUnison] {}, speeds[kMaxUnison] {}, dspeeds[kMaxUnison] {};
    double perCycle = 100;
    bool alive = false, fresh = true, rises = false, shut = false;
    bool again = false;                      // struck while it is heard: what is left goes first
    double asking = 0, crowd = 1, together = 1;           // what was said to the pool; the share that is heard, which moves slowly
    int patience = 0, stepped = 0, stepLong = 1;
};
}
