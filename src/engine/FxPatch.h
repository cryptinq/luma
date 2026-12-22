#pragma once
#include "core/Fx.h"
#include "params/Params.h"
#include <array>
#include <vector>

namespace houle
{
constexpr int kFxSlots = 32, kRacks = 3;         // modules in a sound, whatever the rack

// Which modules a sound uses, and in what order. A module keeps its slot, so its parameters, when it
// moves: automation and modulations follow it.
struct FxPatch
{
    struct Slot
    {
        int type = -1;                           // -1: free
        std::array<Shape, 2> curves { line(), line() }; // drawn for the distortion
        std::shared_ptr<const Sample> impulse = Sample::room (0); // of the convolution
        std::shared_ptr<const DrawnFilter> drawn = DrawnFilter::usual(); // of the filter
        std::array<std::vector<int>, kLanes> lanes; // of a splitter: slots, in the order of the sound
        bool operator== (const Slot&) const = default;
        static Shape line() { Shape s; s.points = { { 0, 0, 0 }, { 1, 1, 0 } }; return s; }
    };
    std::vector<Slot> slots { size_t (kFxSlots) }; // always that many, but in a step of undo that waits
    std::array<std::vector<int>, kRacks> racks;  // slots, in the order of the sound
    bool operator== (const FxPatch&) const = default;
};

// Every list of modules: the racks, then the lanes of the splitters found in them. f (list, rack, splitter or -1, lane)
template <class Patch, class F> void eachList (Patch& p, F&& f)
{
    for (int r = 0; r < kRacks; ++r)
    {
        f (p.racks[size_t (r)], r, -1, 0);
        for (int s : p.racks[size_t (r)])
            if (s >= 0 && s < kFxSlots)
                for (int l = 0; l < fxLanes (p.slots[size_t (s)].type); ++l) f (p.slots[size_t (s)].lanes[size_t (l)], r, s, l);
    }
}

// What a parameter is in a slot that holds this type of module: null when it is not used.
inline const ParamInfo* fxMeaning (int param, int type)
{
    const int k = (param - P::fxBase) % P::FxSlotParams;
    if (type < 0) return nullptr;
    const auto& t = fxTypes()[size_t (type)];
    if (k == P::FxOn) return &registry()[size_t (param)];
    if (k == P::FxMix) return &t.mix;
    return k - P::FxFirst < int (t.params.size()) ? &t.params[size_t (k - P::FxFirst)] : nullptr;
}
constexpr int fxSlotOf (int param) { return P::isFx (param) ? (param - P::fxBase) / P::FxSlotParams : -1; }
}
