#pragma once
#include "core/Math.h"
#include "core/Pages.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace houle
{
// A stereo recording, kept at several rates (each half of the one before) so that it can be read
// fast without aliasing.
class Sample
{
public:
    static constexpr int margin = 16; // readable samples around each level
    // circular: the end meets the beginning. Filters the lower rates: never on the audio thread.
    static std::shared_ptr<const Sample> create (std::string name, double rate, std::vector<float> left, std::vector<float> right, bool circular = false);

    // Computed impulse responses, for the convolution. Made when they are first asked for, the same everywhere.
    static const std::vector<const char*>& roomNames();
    static std::shared_ptr<const Sample> room (int index);
    // The same for noises: a patch sounds the same on each machine.
    static const std::vector<const char*>& noiseNames();
    static std::shared_ptr<const Sample> noise (int index);

    // Those that Houle computes live as long as a sound uses them: all together they would take 90 MB. The steps of undo
    // keep light(), which says how to make them again, exactly the same; whole() gives them back. The others stay as they are.
    static std::shared_ptr<const Sample> computed (std::shared_ptr<const Sample>, std::function<std::shared_ptr<const Sample>()> again);
    static std::shared_ptr<const Sample> light (const std::shared_ptr<const Sample>& s) { return s && s->brief ? s->brief : s; }
    static std::shared_ptr<const Sample> whole (const std::shared_ptr<const Sample>& s) { return s && s->again ? s->again() : s; }

    const std::string& name() const { return title; }
    double rate() const noexcept { return hz; }
    int length() const noexcept { return levels[0].length; }
    int numLevels() const noexcept { return int (levels.size()); }
    int length (int level) const noexcept { return levels[size_t (level)].length; }
    void read (int level, double at, float gain, float* leftRight) const noexcept; // adds what is heard at a place, in samples of the first level
    // Lighter, for many readings at once: n places from `at`, one every `step`. ahead: added to each place, times scale; may be null.
    // The level that suits a speed, and the reading of a level that is imposed.
    int levelFor (double step, double fastest) const noexcept { int l = 0; for (double x = std::fabs (step); x > fastest && l < numLevels() - 1; x *= 0.5) ++l; return l; }
    void readLevel (int level, double at, double step, double dstep, const float* ahead, float scale, float* left, float* right, int n) const noexcept;
    void readRun (double at, double step, double dstep, const float* ahead, float scale, float* left, float* right, int n, double fastest) const noexcept;
    const float* channel (int c, int level = 0) const noexcept { return levels[size_t (level)].data[c].data() + margin; }
    bool circular() const noexcept { return round; }

private:
    struct Level { int length = 0; PagedVector<float> data[2]; };
    std::string title;
    double hz = 48000;
    bool round = false;
    std::vector<Level> levels;
    std::shared_ptr<const Sample> brief;                        // of one that is computed
    std::function<std::shared_ptr<const Sample>()> again;       // of a brief one
};

// The same reading, from arrays: places from 0 to `top` once multiplied by `down`, with 4 samples readable around them.
void readShort (const float* a, const float* b, double top, double down, double at, double step, double dstep, const float* ahead, float scale, float* left, float* right, int n) noexcept;

void prepareSamples(); // tables filled once, away from the audio thread

struct SampleTargets // reached at the end of a step
{
    double speed = 1;            // 1: as recorded
    float left = 1, right = 1;
    bool loop = true, on = true;
};

// Plays a sample for one note.
class SamplePlayer
{
public:
    void prepare (double oversampledRate, bool oversampled) noexcept { rate = oversampledRate; fastest = oversampled ? 1.4 : 1.0; }
    // from: 0 to 1. A player that is already heard goes there by a crossfade. rising: it enters within a few
    // milliseconds, for when nothing else hides its start.
    void start (const Sample&, float from, bool rising) noexcept;
    void rest() noexcept { alive = false; fade = tail = 0; }
    bool sounding() const noexcept { return alive; }
    void step (const Sample&, const SampleTargets&, int samples) noexcept;
    void render (const Sample&, float* left, float* right, float* mono, int n) noexcept;

private:
    double rate = 96000, position = 0, speed = 1, dspeed = 0;
    float l = 0, r = 0, dl = 0, dr = 0, fade = 0, dfade = 0;
    int level = 0, from = 0;     // from: the level being left during this step
    float mixAt = 1, dmix = 0;
    double fastest = 1.4;        // reading speed from which a lower rate is used
    double tailPosition = 0;     // where it was before it started again, and how much of it is left
    float tail = 0;
    bool alive = false, fresh = true, loop = true;
};
}
