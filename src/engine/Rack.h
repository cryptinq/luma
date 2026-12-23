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
    // Between the two, a new arrangement waits: its settings are not all written yet. May be nested.
    void hold (bool on) noexcept { held.fetch_add (on ? 1 : -1, std::memory_order_acq_rel); }
    int typeOf (int slot) const noexcept { return types[size_t (slot)].load (std::memory_order_relaxed); } // any thread. -1: empty
    std::shared_ptr<const Effect> effect (int slot) const { return made[size_t (slot)]; } // for its meters
    // --- With the audio stopped
    void prepare (double rate);
    void reset() noexcept;
    // --- Audio thread
    void step (const float* params, int n, const FxClock&) noexcept; // params: positions of the slots' parameters, modulated
    // Before the changes of parameters are read: the arrangement is picked up first, then it is known whether its
    // settings were all written. Otherwise it waits for the next look.
    void look() noexcept { if (plans.changed()) if (const auto* p = plans.adopt()) { next = *p; waiting = true; seen.store (p->serial, std::memory_order_seq_cst); } ready = held.load (std::memory_order_acquire) <= 0; }
    void wait() noexcept { ready = false; }      // whatever has been published stays where it is
    bool heard (int slot) const noexcept;        // false: nobody can hear its settings jump
    void sleep() noexcept;                       // everything has died away: the next sound starts afresh
    void rest() noexcept;                        // nothing sounds: changes are taken at once
    void render (int rack, float* l, float* r, int n) noexcept;
    bool silent (int rack = -1) const noexcept;  // no tail left; -1: anywhere
    bool empty (int rack) const noexcept { return ! used[size_t (rack)]; }

private:
    struct Node
    {
        int slot = 0, type = 0, rack = 0, parent = -1, lane = 0; // parent: the slot of its splitter
        uint32_t id = 0;
        Effect* effect = nullptr;
        const FxCurves* curves = nullptr;
        // Of the audio thread's own copy.
        float presence = 0, slope = 0;           // 0: goes around it
        float feed = 0;                          // what enters after a reset comes in gently: a delay would repeat the step
        bool stays = true, on = false;
        float mix = 1;
        std::array<float, kFxParams> norms {}, reals {};
    };
    struct Plan { std::array<Node, kFxSlots> nodes; int count = 0; uint32_t serial = 0; };
    void take() noexcept;                        // the new arrangement
    void compare() noexcept;                     // what stays in place between the two

    std::array<std::shared_ptr<Effect>, kFxSlots> made;
    std::array<std::shared_ptr<const FxCurves>, kFxSlots> curves;
    std::array<uint32_t, kFxSlots> madeAt {}, curvesAt {}; // the first plan they are in
    std::array<std::atomic<int>, kFxSlots> types;
    std::array<std::atomic<uint32_t>, kFxSlots> ids {}; // moves whenever a slot gets or loses its module
    bool owns (const Node& m) const noexcept { return ids[size_t (m.slot)].load (std::memory_order_acquire) == m.id; } // the values of the slot are still for it
    std::atomic<int> held { 0 };
    bool ready = true;
    FxPatch shown;
    double rate = 48000;
    Slot<Plan> plans;
    uint32_t serial = 0;
    struct Old { uint32_t from, until; std::shared_ptr<const void> what; }; // the plans it was in: from this one, before that one
    std::vector<Old> old;                        // still heard while the plan `until` is being taken
    std::atomic<uint32_t> seen { 0 };            // the last plan the audio thread picked up
    std::atomic<uint32_t> settled { 0 };         // the audio thread uses nothing older than this plan

    Plan plan, next;                             // next: picked up, not begun
    bool waiting = false;
    std::array<Node, kFxSlots> run;              // what is heard, rack after rack, in the order of the sound
    int count = 0, calm = 0;
    std::array<bool, kRacks> used {};
    void run1 (Node&, int at, float* l, float* r, int n) noexcept;
    void soundOf (int at, float* l, float* r, int n) noexcept;
    bool changing = false;
};
}
