#pragma once
#include "core/Warp.h"

namespace houle
{
// The warps of one voice that reads a recording: those that treat the sound, and those that move the place
// that is read. What bends the phase of a single cycle has no meaning there.
class PostWarp
{
public:
    static constexpr bool fits (int mode) noexcept { return mode == WarpMode::Off || (mode >= WarpMode::LowPass && mode < WarpMode::SpecBend); }
    using Mods = std::array<const float*, 2>;    // for each slot: what modulates it, null for the voice itself

    void prepare (double r) noexcept { rate = r; clear(); }
    void clear() noexcept;
    // side: place in the unison, -1 to 1. frequency: of the note.
    void step (const WarpSettings&, float frequency, float side, int samples, bool jump) noexcept;
    bool any() const noexcept { return mode[0] != 0 || mode[1] != 0 || gate < 1; }
    bool moves() const noexcept { return place (mode[0]) || place (mode[1]); }
    int warpMode (int slot) const noexcept { return mode[slot]; }
    bool closing() const noexcept { return gate < 1; }
    // Before the reading. faster: by how much the speed is multiplied; ahead: how far from the place, in cycles of the note.
    void before (float* faster, float* ahead, int n, const Mods&) noexcept;
    void after (float* l, float* r, int n, const Mods&) noexcept;

private:
    static constexpr bool place (int m) noexcept { return m >= WarpMode::Fm && m < WarpMode::Am; }
    enum { K, Gain, Offset, Damp, A1, A2, A3, size };
    struct Slot
    {
        std::array<float, size> now {}, d {};
        float state[2][2] {}, hold[2] {}, clock = 1, mean[2] {}, slow = 0; // for the left and the right
    };
    double rate = 96000;
    int mode[2] {};
    Slot slots[2];
    float gate = 1, dgate = 0, own = 0, held = 0; // own: the last sample of the voice, for those that modulate themselves
};
}
