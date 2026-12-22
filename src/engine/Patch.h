#pragma once
#include "core/Wavetable.h"
#include "engine/Modulation.h"
#include <array>
#include <string>

namespace houle
{
// Everything in a sound that is not a parameter. Copying one is cheap (heavy data is shared), which
// is what makes undo a plain list of patches.
struct Patch
{
    std::vector<Route> routes { size_t (P::numRoutes) };
    std::array<Shape, kNumLfos> lfos;
    Shape velocity = Route::straight(), note = Route::straight();
    std::array<std::string, kNumMacros> macroNames;
    std::array<std::shared_ptr<const Wavetable>, P::numOscs> tables;
    std::string name = "Init";

    bool operator== (const Patch&) const = default;
    Patch() { for (auto& t : tables) t = Wavetable::basicShapes(); }
};
}
