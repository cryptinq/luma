#pragma once
#include "core/Tuning.h"
#include "core/Instrument.h"
#include "core/Sample.h"
#include "core/Score.h"
#include "core/Wavetable.h"
#include "engine/FxPatch.h"
#include "engine/Modulation.h"
#include <array>
#include <string>

namespace houle
{
// What is said about a sound, for whoever looks for it.
struct About { std::string category, author, notes; std::vector<std::string> tags; bool operator== (const About&) const = default; };

// Everything in a sound that is not a parameter. Copying one is cheap (heavy data is shared), which
// is what makes undo a plain list of patches.
// What an oscillator plays when it does not read a wavetable. Kept even when it does.
struct Recordings
{
    std::shared_ptr<const Sample> sample;
    std::vector<float> slices;                   // where each one begins, 0 to 1, the first at 0
    std::shared_ptr<const Instrument> instrument;
    bool operator== (const Recordings&) const = default;
};

struct Patch
{
    std::vector<Route> routes { size_t (P::numRoutes) };
    std::array<Shape, kNumLfos> lfos;
    std::array<Path, kNumLfos> paths;
    std::array<std::shared_ptr<const DrawnFilter>, P::numFilters> drawn { DrawnFilter::usual(), DrawnFilter::usual() };
    Shape velocity = Route::straight(), note = Route::straight();
    std::array<std::string, kNumMacros> macroNames;
    std::array<std::shared_ptr<const Wavetable>, P::numOscs> tables;
    std::array<Recordings, P::numOscs> recordings;
    std::array<Shape, size_t (P::numOscs) * 2> remaps; // curves of the Remap warps, two for each oscillator
    std::shared_ptr<const Sample> noise = computedNoises()[0];
    FxPatch fx;
    std::shared_ptr<const Tuning> tuning;        // null: equal temperament. A preset does not change it
    Score score;                                 // the clips, the drawn arpeggios
    int previewClip = -1;                        // the one the browser plays, -1: none
    std::string name = "Init";
    About about;

    bool operator== (const Patch&) const = default;
    Patch() { for (auto& t : tables) t = Wavetable::basicShapes(); for (auto& r : remaps) r = Route::straight(); }
};
}
