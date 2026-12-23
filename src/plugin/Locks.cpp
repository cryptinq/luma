#include "plugin/Locks.h"
#include "plugin/Processor.h"

namespace houle::module
{
const char* lockName (int m) { return m == Effects ? "Effects" : m == Clips ? "Clips" : m == Arpeggiator ? "Arpeggiator" : name (m); }
int lockOfModule (int m) { return m < Arp1 ? m : m < Clip1 ? int (Arpeggiator) : m < Fx1 ? int (Clips) : int (Effects); }
int lockOf (int param)
{
    if (param >= P::zoneBase) return OscA + (param - P::zoneBase) / P::ZoneParams;
    if (param >= P::MidiOut) return -1;
    if (param >= P::clipBase) return Clips;
    if (param >= P::arpBase) return Arpeggiator;
    if (P::isFx (param) || param >= P::mixStripBase) return Effects; // the buses go with the racks
    if (const int s = P::stripOf (param); s >= 0) return OscA + s; // each strip with what it carries
    for (int f = 0; f < P::numFilters; ++f) if (param == P::filterPan (f)) return Filter1 + f;
    for (int m = 0; m < Arp1; ++m) if (param >= first (m) && param < first (m) + size (m)) return m;
    return -1;
}

void keepLocked (const Sound& now, const Locks& locks, Sound& next)
{
    if (std::none_of (locks.begin(), locks.end(), [] (bool b) { return b; })) return;
    auto& p = next.patch;
    const auto locked = [&] (int param) { const int m = lockOf (param); return m >= 0 && locks[size_t (m)]; };
    for (int i = 0; i < P::Count; ++i) if (locked (i)) next.values[size_t (i)] = now.values[size_t (i)];
    for (int m = 0; m < Arp1; ++m)
    {
        if (! locks[size_t (m)]) continue;
        if (m <= OscC) { p.recordings[size_t (m)] = now.patch.recordings[size_t (m)]; p.tables[size_t (m)] = now.patch.tables[size_t (m)]; for (size_t s = 0; s < 2; ++s) p.remaps[size_t (m) * 2 + s] = now.patch.remaps[size_t (m) * 2 + s]; }
        if (m == Noise) p.noise = now.patch.noise;
        if (m == Filter1 || m == Filter2) p.drawn[size_t (m - Filter1)] = now.patch.drawn[size_t (m - Filter1)];
        if (m >= Lfo1) { p.lfos[size_t (m - Lfo1)] = now.patch.lfos[size_t (m - Lfo1)]; p.paths[size_t (m - Lfo1)] = now.patch.paths[size_t (m - Lfo1)]; }
    }
    if (locks[Effects]) p.fx = now.patch.fx;
    if (locks[Clips]) { p.score.clips = now.patch.score.clips; p.previewClip = now.patch.previewClip; }
    if (locks[Arpeggiator]) p.score.patterns = now.patch.score.patterns;

    // --- Modulations
    const auto drop = [&] (int line) { p.routes[size_t (line)] = Route(); next.values[size_t (P::matrix (line))] = registry()[size_t (P::matrix (line))].defaultNorm(); };
    for (int i = 0; i < P::numRoutes; ++i) if (const auto& r = p.routes[size_t (i)]; r.used() && locked (r.dest)) drop (i);
    for (bool again = true; again;) // what moves the amount of a line goes with it
    {
        again = false;
        for (int i = 0; i < P::numRoutes; ++i)
            if (const auto& r = p.routes[size_t (i)]; r.used() && P::isMatrix (r.dest) && ! p.routes[size_t (r.dest - P::matrix (0))].used()) { drop (i); again = true; }
    }
    const auto known = [&] (int s)
    {
        if (s >= Source::Env1 && s < Source::Env1 + P::numEnvs) return bool (locks[size_t (Env1 + s - Source::Env1)]);
        if (s >= Source::Lfo1 && s < Source::Lfo1 + kNumLfos) return bool (locks[size_t (Lfo1 + s - Source::Lfo1)]);
        if (s >= Source::LfoY1 && s < Source::LfoY1 + kNumLfos) return bool (locks[size_t (Lfo1 + s - Source::LfoY1)]);
        if (s >= Source::Macro1 && s < Source::Macro1 + kNumMacros) return false;
        if (s == Source::ArpExpression) return bool (locks[Arpeggiator]);
        if (s == Source::ClipExpression1 || s == Source::ClipExpression2) return bool (locks[Clips]);
        if (s >= Source::OscA && s <= Source::Filter2) return bool (locks[size_t (OscA + s - Source::OscA)]);
        return true;
    };
    std::vector<std::pair<int, int>> kept; // the line it was, the line it is
    const auto keep = [&] (int i, int dest)
    {
        const auto& r = now.patch.routes[size_t (i)];
        if (! known (r.source) || ! known (r.aux)) return;
        for (int to = 0; to < P::numRoutes; ++to)
            if (! p.routes[size_t (to)].used())
            {
                p.routes[size_t (to)] = r; p.routes[size_t (to)].dest = dest;
                next.values[size_t (P::matrix (to))] = now.values[size_t (P::matrix (i))];
                kept.push_back ({ i, to });
                return;
            }
    };
    for (int i = 0; i < P::numRoutes; ++i) if (const auto& r = now.patch.routes[size_t (i)]; r.used() && locked (r.dest)) keep (i, r.dest);
    // And what drives the amounts of those.
    for (size_t k = 0; k < kept.size(); ++k)
        for (int i = 0; i < P::numRoutes; ++i)
            if (const auto& r = now.patch.routes[size_t (i)]; r.used() && r.dest == P::matrix (kept[k].first) && std::none_of (kept.begin(), kept.end(), [&] (auto& x) { return x.first == i; })) keep (i, P::matrix (kept[k].second));
}
}
