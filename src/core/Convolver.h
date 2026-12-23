#pragma once
#include "core/Sample.h"
#include <atomic>
#include <memory>
#include <vector>

#include "core/Pages.h"

namespace houle
{
// An impulse response cut into parts and transformed, for one rate. Heavy to make: never on the audio thread.
// The first part is computed sample by sample, so nothing comes late; then the parts grow.
class Impulse
{
public:
    static constexpr double longest = 10;        // seconds
    static constexpr int numStages = 3, head = 64;
    static constexpr int sizes[numStages] { 64, 512, 4096 };
    // The same response is only prepared once for a rate, as long as somebody holds it.
    static std::shared_ptr<const Impulse> of (const std::shared_ptr<const Sample>&, double rate);

    struct Bins { PagedVector<float> re[2], im[2]; }; // left and right, part after part: size + 1 bins each
    struct Stage { int start = 0, parts = 0; Bins flat, rising; }; // rising: the same samples times 0 .. 1 along the part
    std::vector<float> first[2];                 // backwards
    Stage stages[numStages];
    int length = 0;                              // samples at this rate
};

// Transform of a power of two, done in small pieces, so that a long one can be spread over time.
class SplitFft
{
public:
    explicit SplitFft (int size);
    int size() const noexcept { return n; }
    int pieces() const noexcept { return bits + 1; }
    void piece (int which, float* re, float* im) const noexcept; // in order, 0 to pieces() - 1. The inverse: swap re and im; it is not scaled
private:
    int n, bits;
    std::vector<int> order;
    std::vector<float> wr, wi;                   // stage after stage
};

// Stereo convolution without latency. No allocation after prepare().
class Convolver
{
public:
    void prepare (double rate);
    void clear() noexcept;                       // forgets the past, at once
    void setLength (float share) noexcept { goal = share; } // of the response, 0 to 1; it fades out around there
    void process (const Impulse&, float* l, float* r, int n) noexcept;
    int64_t memory (const Impulse&) const noexcept;

private:
    struct Stage
    {
        int size = 0, most = 0, parts = 0, seen = 0, newest = 0; // seen: blocks known since clear()
        int at = 0, done = 0, total = 0;         // position in the block, work done for the last one
        bool busy = false;
        std::unique_ptr<SplitFft> fft;
        std::vector<float> in[2], re, im, sumRe[2], sumIm[2], out[2], before[2]; // out: heard now; before: the block that came in before this one
        std::vector<float> ready[2];             // finished, for the next block
        PagedVector<float> pastRe[2], pastIm[2]; // transforms of the last blocks
        float from = 1, share = 1;               // length at the start and at the end of the block being computed
    };
    void begin (Stage&, const Impulse::Stage&) noexcept;
    void work (Stage&, const Impulse::Stage&, const Impulse&, int until) noexcept;
    void piece (Stage&, const Impulse::Stage&, const Impulse&, int which) noexcept;
    static float level (float t, float share) noexcept; // of the response at t (0 to 1)

    Stage stages[Impulse::numStages];
    float recent[2][Impulse::head * 2] {};       // twice the same, to be read in one go
    int where = 0;
    float goal = 1, share = 1, last = 1;         // last: at the start of the block that is heard
    bool still = true;                           // nothing went through since clear()
};
}
