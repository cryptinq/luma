#pragma once
#include "core/Fx.h"
#include "core/Slot.h"
#include "engine/FxPatch.h"
#include <array>

namespace houle
{
// The modules of a sound, as the audio thread runs them. Changing their order, adding or removing one
// never clicks: what goes or moves fades out first, then the new arrangement is taken, then it comes back.
class Racks
{
public:
    Racks() { for (auto& t : types) t = -1; fxTypes(); } // the catalogue is built here, not by the audio thread

    // --- Message thread
    void setPatch (const FxPatch&);
    void collect();
    int typeOf (int slot) const noexcept { return types[size_t (slot)].load (std::memory_order_relaxed); } // any thread. -1: empty
    std::shared_ptr<const Effect> effect (int slot) const { return made[size_t (slot)]; } // for its meters
    // --- With the audio stopped
    void prepare (double rate);
    void reset() noexcept;
    // --- Audio thread
    void step (const float* params, int n, const FxClock&) noexcept; // params: positions of the slots' parameters, modulated
    void rest() noexcept;                        // nothing sounds: changes are taken at once
    void render (int rack, float* l, float* r, int n) noexcept;
    bool silent() const noexcept;                // no tail left

private:
    struct Node
    {
        int slot = 0, type = 0, rack = 0;
        Effect* effect = nullptr;
        const FxCurves* curves = nullptr;
        // Of the audio thread's own copy.
        float presence = 0, slope = 0;           // 0: goes around it
        float feed = 0;                          // what enters after a reset comes in gently: a delay would repeat the step
        bool stays = true;
        std::array<float, kFxParams> norms {}, reals {};
    };
    struct Plan { std::array<Node, kFxSlots> nodes; int count = 0; uint32_t serial = 0; };
    void take() noexcept;                        // the new arrangement
    void compare() noexcept;                     // what stays in place between the two

    std::array<std::shared_ptr<Effect>, kFxSlots> made;
    std::array<std::shared_ptr<const FxCurves>, kFxSlots> curves;
    std::array<std::atomic<int>, kFxSlots> types;
    FxPatch shown;
    double rate = 48000;
    Slot<Plan> plans;
    uint32_t serial = 0;
    struct Old { uint32_t until; std::shared_ptr<const void> what; };
    std::vector<Old> old;                        // still heard while the plan `until` is being taken
    std::atomic<uint32_t> settled { 0 };         // the audio thread uses nothing older than this plan

    const Plan* plan = nullptr;
    std::array<Node, kFxSlots> run;              // what is heard, rack after rack, in the order of the sound
    int count = 0, calm = 0;
    bool changing = false;
};
}
