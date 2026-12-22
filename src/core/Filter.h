#pragma once
#include "core/Math.h"
#include <array>
#include <memory>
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
// The contextual control in the unit that suits the type: dB, Hz… false when it is a plain percentage.
bool filterVarText (int type, float var, std::string& out);
bool filterVarParse (int type, const std::string& in, float& var);

// Four filters drawn by the user, at the corners of a square: a point in it goes from one to the other.
// Frequencies are those heard when the cutoff is at 1 kHz.
struct DrawnElement
{
    enum : int { Low, High, Band, Notch, Bell, Count };
    int kind = Low;
    float hz = 1000, q = 0.707f, gain = 0;       // gain: dB, of a bell
    bool operator== (const DrawnElement&) const = default;
};
struct DrawnFilter
{
    static constexpr int corners = 4, most = 8;  // most: elements in each
    std::array<std::vector<DrawnElement>, corners> states; // x: 0 then 1; y: 0 for the first two
    static std::shared_ptr<const DrawnFilter> make (std::array<std::vector<DrawnElement>, corners>); // puts everything in range
    static std::shared_ptr<const DrawnFilter> usual();
    static const std::vector<std::pair<const char*, std::shared_ptr<const DrawnFilter>>>& presets(); // of the four at once
    static const std::vector<std::pair<const char*, std::vector<DrawnElement>>>& statePresets(); // of one
    bool operator== (const DrawnFilter& o) const { return states == o.states; }
    uint32_t id = 0;                             // of its own
};

struct FilterSettings
{
    int type = 0;
    float cutoff = 1000, resonance = 0, drive = 0, var = 0.5f, mix = 1, level = 1;
    float spread = 0;    // semitones: left goes down, right goes up
    bool clean = false;  // drive without saturation
    float y = 0.5f;      // of the drawn filter; var is x
    const DrawnFilter* drawn = nullptr; // only read during step()
    uint32_t drawnId = 0; // set by step()
    bool operator== (const FilterSettings&) const = default;
};

// One stereo filter of any type. Settings are given at the end of each step; coefficients are
// interpolated on every sample in between. No allocation after prepare().
class Filter
{
public:
    static constexpr int numCoefs = 24, numStates = 18;
    static size_t memoryNeeded (double highestRate); // floats
    void prepare (double rate, float* memory, size_t size) noexcept { fs = rate; line = memory; capacity = int (size / 2); start(); }
    void start() noexcept;                           // silent, ready for a note
    void step (const FilterSettings&, int samples) noexcept;
    void render (float* l, float* r, int samples) noexcept;

private:
    friend void filterResponse (const FilterSettings&, double, const float*, float*, int, float*, int);
    struct Coefs { V c[numCoefs]; };
    void design (const FilterSettings&, Coefs&, bool cutoffOnly = false) const noexcept;
    template <class Tick> void loop (float* l, float* r, int n, Tick&&) noexcept;
    template <bool Ramp, class Tick> void run (float* l, float* r, int n, Tick&&) noexcept;
    // The memory is shared between a few parallel lines, interleaved.
    void split (int count) noexcept { lines = count; length = capacity / count; head = filled = 0; }
    V read (int which, V delay) const noexcept;
    void write (int which, V x) noexcept { float* p = line + size_t (head * lines + which) * 2; p[0] = x.l; p[1] = x.r; }
    void advance() noexcept { if (++head >= length) head = 0; filled = std::min (filled + 1, length); }

    double fs = 96000;
    float* line = nullptr;       // interleaved
    int capacity = 0, lines = 1, length = 0, head = 0, filled = 0;
    int type = -1;
    bool fresh = true;
    Coefs now, delta;
    float driveOf = 0, preOf = 1, louderOf = 1; // the gains of this drive
    FilterSettings designed;     // what `now` tends to: nothing is computed again while it stands
    int sinceCheck = 16;
    bool plain = false;          // no drive, no gate, all of the filtered sound and nothing gliding: only the filter itself is computed
    bool settled = false, ramping = false; // ramping: the coefficients move within the step
    V s[numStates];
    float cleanly = 0;           // 0: saturated drive, 1: clean drive. Glides, so that the switch does not click
    V pre { 1 }, dpre, louder { 1 }, dlouder, wet { 1 }, dwet, gain { 1 }, dgain;
    // The drawn filter: two-pole sections one after the other, solved, that go from one place to the next.
    struct Cell { V c[6]; };                     // a1, a2, a3, then how much of the input, of the band and of the low
    void designCells (const FilterSettings&, Cell*, int& used) const noexcept;
    Cell cells[DrawnFilter::most], cellSteps[DrawnFilter::most];
    V cellStates[DrawnFilter::most][2];
    int numCells = 0;
    bool cellsMove = false;
    float drive = 0, ddrive = 0;
    float gate = 1, gateStep = 0, cleanStep = 0; // hides a change of type
    float phase[2] {};
    Random random;
};

// Magnitude in dB at the given frequencies, measured on the filter itself with a small impulse.
void filterResponse (const FilterSettings&, double rate, const float* frequencies, float* db, int count, float* right = nullptr, int most = 32768); // most: samples of the answer, at most
}
