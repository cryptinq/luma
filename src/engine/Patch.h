#pragma once
#include "core/Sample.h"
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
struct Patch
{
    std::vector<Route> routes { size_t (P::numRoutes) };
    std::array<Shape, kNumLfos> lfos;
    std::array<Path, kNumLfos> paths;
    std::array<std::shared_ptr<const DrawnFilter>, P::numFilters> drawn { DrawnFilter::usual(), DrawnFilter::usual() };
    Shape velocity = Route::straight(), note = Route::straight();
    std::array<std::string, kNumMacros> macroNames;
    std::array<std::shared_ptr<const Wavetable>, P::numOscs> tables;
    std::array<Shape, size_t (P::numOscs) * 2> remaps; // curves of the Remap warps, two for each oscillator
    std::shared_ptr<const Sample> noise = computedNoises()[0];
    FxPatch fx;
    std::string name = "Init";
    About about;

    bool operator== (const Patch&) const = default;
    Patch() { for (auto& t : tables) t = Wavetable::basicShapes(); for (auto& r : remaps) r = Route::straight(); }
};
}
