#include "plugin/Mix.h"
#include "state/Audition.h"

namespace houle::mix
{
namespace
{
enum Part { Sources, Filters, Modulators, Effects, numParts };
int partOf (int param)
{
    const int m = module::lockOf (param);
    // Where a source goes makes sense only with the buses that receive it.
    if (m == module::Effects || P::stripOf (param) >= 0) return Effects;
    if (m >= module::OscA && m <= module::Noise) return Sources;
    if (m == module::Filter1 || m == module::Filter2 || param == P::FilterSeries) return Filters;
    return Modulators; // envelopes, LFOs, the level they shape, and how notes are played
}
Sound blend (const Sound* const side[2], unsigned mask) // a bit for each part: which side it comes from
{
    const auto from = [&] (int part) { return int (mask >> part & 1); };
    Sound s = *side[from (Modulators)];
    for (int i = 0; i < P::Count; ++i) if (! P::isMatrix (i)) s.values[size_t (i)] = side[from (partOf (i))]->values[size_t (i)];
    auto& p = s.patch;
    const auto& sources = side[from (Sources)]->patch;
    p.tables = sources.tables; p.remaps = sources.remaps; p.noise = sources.noise; p.recordings = sources.recordings;
    p.fx = side[from (Effects)]->patch.fx;
    p.drawn = side[from (Filters)]->patch.drawn;

    for (auto& r : p.routes) r = Route();
    for (auto& n : p.macroNames) n.clear();
    for (int i = 0; i < P::numRoutes; ++i) s.values[size_t (P::matrix (i))] = registry()[size_t (P::matrix (i))].defaultNorm();
    std::array<std::array<int, kNumMacros>, 2> place;
    for (auto& a : place) a.fill (-1);
    int lines = 0, macros = 0;
    for (int k = 0; k < 2; ++k)
    {
        const auto& q = side[k]->patch;
        std::array<int, P::numRoutes> at;
        at.fill (-1);
        const auto keep = [&] (int i)
        {
            Route r = q.routes[size_t (i)];
            if (lines >= P::numRoutes) return;
            for (int* source : { &r.source, &r.aux })
                if (*source >= Source::Macro1 && *source <= Source::Macro8)
                {
                    int& to = place[size_t (k)][size_t (*source - Source::Macro1)];
                    if (to < 0)
                    {
                        if (macros >= kNumMacros) return;
                        to = macros++;
                        p.macroNames[size_t (to)] = q.macroNames[size_t (*source - Source::Macro1)];
                        s.values[size_t (P::macro (to))] = side[k]->values[size_t (P::macro (*source - Source::Macro1))];
                    }
                    *source = Source::Macro1 + to;
                }
            at[size_t (i)] = lines;
            p.routes[size_t (lines)] = r;
            s.values[size_t (P::matrix (lines++))] = side[k]->values[size_t (P::matrix (i))];
        };
        const auto macro = [] (int dest) { return dest >= P::macro (0) && dest <= P::macro (kNumMacros - 1); };
        for (int i = 0; i < P::numRoutes; ++i) if (const auto& r = q.routes[size_t (i)]; r.used() && ! P::isMatrix (r.dest) && ! macro (r.dest) && from (partOf (r.dest)) == k) keep (i);
        // What moves the amount of a line follows it.
        for (bool again = true; again;)
        {
            again = false;
            for (int i = 0; i < P::numRoutes; ++i)
                if (const auto& r = q.routes[size_t (i)]; r.used() && at[size_t (i)] < 0 && P::isMatrix (r.dest) && at[size_t (r.dest - P::matrix (0))] >= 0)
                {
                    const int now = lines, to = at[size_t (r.dest - P::matrix (0))];
                    keep (i);
                    if (lines > now) { p.routes[size_t (now)].dest = P::matrix (to); again = true; }
                }
        }
    }
    for (int m = macros; m < kNumMacros; ++m) s.values[size_t (P::macro (m))] = 0;
    return s;
}
std::string word (const std::string& s, bool last) { const auto at = last ? s.rfind (' ') : s.find (' '); return at == std::string::npos ? s : last ? s.substr (at + 1) : s.substr (0, at); }
}

Sound hybrid (const Sound& a, const Sound& b, uint64_t seed)
{
    Random r;
    r.seed (seed);
    const Sound* const sides[2] { &a, &b };
    Sound s;
    for (int tries = 0; tries < 6; ++tries)
    {
        s = blend (sides, 1 + unsigned (r.uni() * 13.999f)); // 1 to 14: never all from the same
        if (audition::setLevel (s)) break;
    }
    auto name = word (a.patch.name, false) + " " + word (b.patch.name, true);
    if (name == a.patch.name || name == b.patch.name) name = word (b.patch.name, false) + " " + word (a.patch.name, true);
    s.patch.name = name;
    s.patch.about = {};
    s.patch.about.category = a.patch.about.category;
    s.patch.about.notes = "From " + a.patch.name + " and " + b.patch.name + ".";
    return s;
}

Sound vary (const Sound& given, float amount, uint64_t seed)
{
    Random r;
    r.seed (seed);
    Sound s;
    for (int tries = 0; tries < 6; ++tries)
    {
        s = given;
        for (int i = 0; i < P::Count; ++i)
        {
            const float x = r.bi(), often = r.uni(); // drawn for each, so that a new parameter does not change the others' luck
            const auto* info = P::isFx (i) ? fxMeaning (i, s.patch.fx.slots[size_t (fxSlotOf (i))].type) : &registry()[size_t (i)];
            if (! info || info->discrete()) continue;
            const int part = partOf (i), m = module::lockOf (i);
            if (m < 0 && ! P::isMatrix (i)) continue;               // the instrument as a whole
            if (info->unit == Unit::Semitones || info->unit == Unit::Cents || info->unit == Unit::Pan) continue;
            if (part == Sources && info->decibels > 0) continue;    // the balance between the sources
            if (P::isMatrix (i) && ! s.patch.routes[size_t (i - P::matrix (0))].used()) continue;
            auto& v = s.values[size_t (i)];
            if (P::isMatrix (i)) { const float middle = info->toNorm (0); v = clamp (middle + (v - middle) * (1 + 0.8f * amount * x), 0.0f, 1.0f); }
            else if (often < 0.3f + 0.7f * amount) v = clamp (v + x * 0.35f * amount, 0.0f, 1.0f);
        }
        if (audition::setLevel (s)) break;
        s = given;
    }
    return s;
}

Sound random (const std::vector<Sound>& from, uint64_t seed)
{
    if (from.empty()) return {};
    Random r;
    r.seed (seed);
    const auto any = [&]() -> const Sound& { return from[std::min (from.size() - 1, size_t (r.uni() * float (from.size())))]; };
    const auto next = [&] { return uint64_t (r.uni() * 16777216) + seed * 31; };
    const Sound& first = any();
    const Sound& second = any();
    auto s = hybrid (hybrid (first, second, next()), any(), next());
    s = vary (s, 0.35f, next());
    static const char* const names[] = { "Drift", "Slack", "Eddy", "Shoal", "Spray", "Neap", "Swell", "Ebb", "Fathom", "Wake", "Squall", "Current", "Brine", "Pebble", "Kelp", "Skerry" };
    s.patch.name = std::string (names[size_t (r.uni() * 15.999f)]) + " " + std::to_string (100 + int (r.uni() * 899));
    s.patch.about.notes.clear();
    return s;
}
}
