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
        bool operator== (const Slot&) const = default;
        static Shape line() { Shape s; s.points = { { 0, 0, 0 }, { 1, 1, 0 } }; return s; }
    };
    std::array<Slot, kFxSlots> slots;
    std::array<std::vector<int>, kRacks> racks;  // slots, in the order of the sound
    bool operator== (const FxPatch&) const = default;
};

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
