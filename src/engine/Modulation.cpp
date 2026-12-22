#include "engine/Modulation.h"
#include "params/Registry.h"
#include <algorithm>
#include <cstring>

namespace houle
{
static const SourceInfo table[] = {
    { "none", "None", false, false },
    { "env1", "Env 1", false, true }, { "env2", "Env 2", false, true }, { "env3", "Env 3", false, true }, { "env4", "Env 4", false, true },
    { "lfo1", "LFO 1", false, true }, { "lfo2", "LFO 2", false, true }, { "lfo3", "LFO 3", false, true }, { "lfo4", "LFO 4", false, true }, { "lfo5", "LFO 5", false, true },
    { "lfo6", "LFO 6", false, true }, { "lfo7", "LFO 7", false, true }, { "lfo8", "LFO 8", false, true }, { "lfo9", "LFO 9", false, true }, { "lfo10", "LFO 10", false, true },
    { "lfo1y", "LFO 1 Y", false, true }, { "lfo2y", "LFO 2 Y", false, true }, { "lfo3y", "LFO 3 Y", false, true }, { "lfo4y", "LFO 4 Y", false, true }, { "lfo5y", "LFO 5 Y", false, true },
    { "lfo6y", "LFO 6 Y", false, true }, { "lfo7y", "LFO 7 Y", false, true }, { "lfo8y", "LFO 8 Y", false, true }, { "lfo9y", "LFO 9 Y", false, true }, { "lfo10y", "LFO 10 Y", false, true },
    { "macro1", "Macro 1", false, false }, { "macro2", "Macro 2", false, false }, { "macro3", "Macro 3", false, false }, { "macro4", "Macro 4", false, false },
    { "macro5", "Macro 5", false, false }, { "macro6", "Macro 6", false, false }, { "macro7", "Macro 7", false, false }, { "macro8", "Macro 8", false, false },
    { "velocity", "Velocity", false, true }, { "release_velocity", "Release Velocity", false, true }, { "note", "Note", false, true },
    { "mod_wheel", "Mod Wheel", false, false }, { "pitch_bend", "Pitch Bend", false, false }, { "aftertouch", "Aftertouch", false, false },
    { "poly_aftertouch", "Poly Aftertouch", false, true }, { "mpe_x", "MPE X", false, true, false }, { "mpe_y", "MPE Y", false, true, false }, { "mpe_z", "MPE Z", false, true, false },
    { "random1", "Note Random 1", false, true }, { "random2", "Note Random 2", false, true }, { "random_each", "Note Random (each)", false, true },
    { "alternate1", "Note Alternate 1", false, true }, { "alternate2", "Note Alternate 2", false, true },
    { "voice_index", "Voice Index", false, true }, { "active_voices", "Active Voices", false, false }, { "constant", "Constant", false, false },
    { "arp_expression", "Arp Expression", false, false }, { "clip_expression1", "Clip Expression 1", false, false }, { "clip_expression2", "Clip Expression 2", false, false },
    { "osc_a", "Osc A", true, true }, { "osc_b", "Osc B", true, true }, { "osc_c", "Osc C", true, true }, { "sub", "Sub", true, true }, { "noise", "Noise", true, true },
    { "filter1", "Filter 1", true, true }, { "filter2", "Filter 2", true, true },
};
static_assert (sizeof table / sizeof *table == Source::Count);

const SourceInfo& sourceInfo (int s) { return table[s >= 0 && s < Source::Count ? s : 0]; }
int findSource (std::string_view id)
{
    for (int i = 0; i < Source::Count; ++i) if (id == table[i].id) return i;
    return 0;
}

std::shared_ptr<ModPlan> compile (const std::vector<Route>& routes, const std::array<Shape, kNumLfos>& lfos, const std::array<Path, kNumLfos>& paths, const Shape& velocity, const Shape& note)
{
    auto p = std::make_shared<ModPlan>();
    const auto straight = Route::straight();
    for (size_t i = 0; i < routes.size() && i < size_t (P::numRoutes); ++i)
    {
        const auto& r = routes[i];
        if (! r.used() || ! r.on || r.dest >= P::Count || ! registry()[size_t (r.dest)].modulatable) continue;
        ModPlan::Entry e { r.source, r.aux, r.dest, P::matrix (int (i)), r.bipolar, r.invert, ! (r.curve == straight), ! (r.auxCurve == straight), {}, {}, float (i) * 0.6180339887f };
        if (e.curved) e.curve = ShapeTable (r.curve);
        if (e.auxCurved) e.auxCurve = ShapeTable (r.auxCurve);
        for (int s : { r.source, r.aux })
        {
            p->audioRate |= sourceInfo (s).audio && sourceInfo (s).available;
            if (s >= Source::Lfo1 && s <= Source::LfoY10) p->lfosUsed |= 1u << ((s - Source::Lfo1) % kNumLfos);
        }
        // Amounts and macros feed both sides: each voice has its own, and the global destinations
        // follow those of the last voice.
        const bool feeds = P::isMatrix (r.dest) || P::isMacro (r.dest) || P::isLfo (r.dest); // an LFO can be shared too
        if (feeds || registry()[size_t (r.dest)].scope == Scope::Voice)
        {
            p->voice.push_back (e); p->toVoice[size_t (r.dest)] = 1;
            const int d = r.dest;
            bool balance = false;
            for (int s = 0; s < P::numSources; ++s) balance |= d == P::sourceBalance (s) || d == P::sourceRoute (s);
            if (! balance && d >= P::oscBase && d < P::subBase) p->touched |= 1u << ((d - P::oscBase) / P::OscParams);
            // Those are read again at every step.
            else if (balance || ! (feeds || d == P::Amp || (d >= P::envBase && d < P::lfoBase) || (d >= P::subBase && d < P::FilterSeries))) p->touched |= ModPlan::Other;
        }
        if (feeds || registry()[size_t (r.dest)].scope == Scope::Global) { p->global.push_back (e); p->toGlobal[size_t (r.dest)] = 1; }
    }
    // Amounts and macros are computed first: they feed the other lines within the same step.
    const auto rank = [] (int d) { return P::isMatrix (d) ? 0 : P::isMacro (d) ? 1 : 2; };
    for (auto* v : { &p->voice, &p->global })
        std::stable_sort (v->begin(), v->end(), [&] (auto& a, auto& b) { return rank (a.dest) != rank (b.dest) ? rank (a.dest) < rank (b.dest) : a.dest < b.dest; });
    for (size_t i = 0; i < lfos.size(); ++i) { p->lfo[i] = LfoCurves (lfos[i]); p->path[i] = LfoCurves (paths[i]); }
    p->velocity = ShapeTable (velocity);
    p->note = ShapeTable (note);
    return p;
}
}
