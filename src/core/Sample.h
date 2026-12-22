#pragma once
#include "core/Math.h"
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

    const std::string& name() const { return title; }
    double rate() const noexcept { return hz; }
    int length() const noexcept { return levels[0].length; }
    int numLevels() const noexcept { return int (levels.size()); }
    int length (int level) const noexcept { return levels[size_t (level)].length; }
    const float* channel (int c, int level = 0) const noexcept { return levels[size_t (level)].data[c].data() + margin; }
    bool circular() const noexcept { return round; }

private:
    struct Level { int length = 0; std::vector<float> data[2]; };
    std::string title;
    double hz = 48000;
    bool round = false;
    std::vector<Level> levels;
};

// The computed noises. Drawn once, the same everywhere: a patch sounds the same on each machine.
const std::vector<std::shared_ptr<const Sample>>& computedNoises(); // White, Pink, Brown, Geiger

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
    void prepare (double oversampledRate) noexcept { rate = oversampledRate; }
    void start (const Sample&, float from) noexcept; // from: 0 to 1
    void rest() noexcept { alive = false; fade = 0; }
    bool sounding() const noexcept { return alive; }
    void step (const Sample&, const SampleTargets&, int samples) noexcept;
    void render (const Sample&, float* left, float* right, float* mono, int n) noexcept;

private:
    double rate = 96000, position = 0, speed = 1, dspeed = 0;
    float l = 0, r = 0, dl = 0, dr = 0, fade = 0, dfade = 0;
    int level = 0, from = 0;     // from: the level being left during this step
    float mixAt = 1, dmix = 0;
    bool alive = false, fresh = true, loop = true;
};
}
