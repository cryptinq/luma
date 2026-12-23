#pragma once
#include "core/Math.h"
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// What the clips and the drawn arpeggios contain. Times are in quarter notes.
namespace houle
{
constexpr int kNumClips = 12, kNumArps = 12, kNumExpressions = 2; // expressions: free curves of a clip, sources of the matrix
constexpr int kMaxNotes = 4096, kMaxLanes = 16, kMaxLanePoints = 4096, kMaxArpSteps = 64;
constexpr float kMaxClipLength = 1024, kMinClipLoop = 1.0f / 16;

struct ClipNote
{
    float start = 0, length = 0.25f, velocity = 0.8f;
    int key = 60;
    bool operator== (const ClipNote&) const = default;
};

struct Lane // one automation of a clip: a parameter, normalised, or an expression
{
    struct Point { float time = 0, value = 0; bool step = false; bool operator== (const Point&) const = default; }; // step: held until the next point
    enum : int { Expression1 = -1, Expression2 = -2 };
    int target = Expression1;
    std::vector<Point> points; // by time
    float at (float time) const noexcept;
    bool operator== (const Lane&) const = default;
};

struct Clip
{
    std::string name;
    float length = 4, start = 0, loopStart = 0, loopEnd = 4;
    std::vector<ClipNote> notes; // by start
    std::vector<Lane> lanes;
    bool blank() const noexcept { return notes.empty() && lanes.empty(); }
    void tidy(); // whatever was written there: sorted, finite, within bounds
    bool operator== (const Clip&) const = default;
};

struct ArpStep
{
    enum : int { Rest = -1, All = 0 };
    int note = 1;                // 1: the lowest key held, 2: the next one… beyond the last, the same ones an octave higher
    int octave = 0;
    float velocity = 1, length = 1, chance = 1; // length: share of the gate
    bool tie = false;            // the notes of the step before go on
    float slide = 0;             // share of the step the pitch takes to come from the note before
    float expression = 0;
    bool operator== (const ArpStep&) const = default;
};

struct ArpPattern
{
    std::string name;
    std::vector<ArpStep> steps { size_t (8) };
    void tidy();
    bool operator== (const ArpPattern&) const = default;
};

struct Score
{
    std::array<std::shared_ptr<const Clip>, kNumClips> clips;
    std::array<std::shared_ptr<const ArpPattern>, kNumArps> patterns;
    Score();
    static const std::shared_ptr<const Clip>& blankClip();
    static const std::shared_ptr<const ArpPattern>& plainPattern();
    bool operator== (const Score&) const = default;
};

// Scales: a bit for each semitone above the root.
struct Scale { const char* name; uint16_t notes; };
const std::vector<Scale>& scales();                              // the first one has every note
bool inScale (int key, int root, uint16_t notes) noexcept;
int toScale (int key, int root, uint16_t notes) noexcept;        // the nearest one, below when there are two

// Swing: the second of each pair of units comes late. Both ways between the position as written and as played.
struct Swing
{
    double pair = 0.5, middle = 0.5; // length of a pair, share of its first half once played
    Swing() = default;
    Swing (double unit, double amount) noexcept : pair (unit * 2), middle (0.5 + 0.25 * amount) {}
    double played (double written) const noexcept
    {
        const double c = std::floor (written / pair), f = written / pair - c;
        return middle == 0.5 ? written : (c + (f < 0.5 ? f * 2 * middle : middle + (f - 0.5) * 2 * (1 - middle))) * pair;
    }
    double written (double playedAt) const noexcept
    {
        const double c = std::floor (playedAt / pair), f = playedAt / pair - c;
        return middle == 0.5 ? playedAt : (c + (f < middle ? f / (2 * middle) : 0.5 + (f - middle) / (2 * (1 - middle)))) * pair;
    }
};
}
