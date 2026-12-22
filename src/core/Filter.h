#pragma once
#include "core/Math.h"
#include <string>
#include <vector>

namespace houle
{
struct V // left and right
{
    float l = 0, r = 0;
    V() = default;
    V (float x) : l (x), r (x) {}
    V (float a, float b) : l (a), r (b) {}
    V operator+ (V o) const noexcept { return { l + o.l, r + o.r }; }
    V operator- (V o) const noexcept { return { l - o.l, r - o.r }; }
    V operator* (V o) const noexcept { return { l * o.l, r * o.r }; }
    V operator/ (V o) const noexcept { return { l / o.l, r / o.r }; }
    V& operator+= (V o) noexcept { l += o.l; r += o.r; return *this; }
};

struct FilterType
{
    const char* id;      // stable
    const char* name;
    const char* family;
    const char* var;     // what the contextual control does, "" when it does nothing
    float varDefault;
};
const std::vector<FilterType>& filterTypes();
int findFilterType (const std::string& id); // -1 when unknown

struct FilterSettings
{
    int type = 0;
    float cutoff = 1000, resonance = 0, drive = 0, var = 0.5f, mix = 1, level = 1;
    float spread = 0;    // semitones: left goes down, right goes up
    bool clean = false;  // drive without saturation
};

// One stereo filter of any type. Settings are given at the end of each step; coefficients are
// interpolated on every sample in between. No allocation after prepare().
class Filter
{
public:
    static constexpr int numCoefs = 16, numStates = 18;
    static size_t memoryNeeded (double highestRate); // floats
    void prepare (double rate, float* memory, size_t size) noexcept { fs = rate; line = memory; capacity = int (size / 2); start(); }
    void start() noexcept;                           // silent, ready for a note
    void step (const FilterSettings&, int samples) noexcept;
    void render (float* l, float* r, int samples) noexcept;

private:
    friend void filterResponse (const FilterSettings&, double, const float*, float*, int);
    struct Coefs { V c[numCoefs]; };
    void design (const FilterSettings&, Coefs&) const noexcept;
    template <class Tick> void loop (float* l, float* r, int n, Tick&&) noexcept;
    // The memory is shared between a few parallel lines, interleaved.
    void split (int count) noexcept { lines = count; length = capacity / count; head = filled = 0; }
    V read (int which, V delay) const noexcept;
    void write (int which, V x) noexcept { float* p = line + size_t (head * lines + which) * 2; p[0] = x.l; p[1] = x.r; }
    void advance() noexcept { if (++head >= length) head = 0; filled = std::min (filled + 1, length); }

    double fs = 96000;
    float* line = nullptr;       // interleaved
    int capacity = 0, lines = 1, length = 0, head = 0, filled = 0;
    int type = -1;
    bool fresh = true, clean = false;
    Coefs now, delta;
    V s[numStates];
    V pre { 1 }, dpre, wet { 1 }, dwet, gain { 1 }, dgain;
    float drive = 0, ddrive = 0;
    float gate = 1, gateStep = 0; // hides a change of type
    float phase[2] {};
    Random random;
};

// Magnitude in dB at the given frequencies, measured on the filter itself with a small impulse.
void filterResponse (const FilterSettings&, double rate, const float* frequencies, float* db, int count);
}
