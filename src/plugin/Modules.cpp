#include "plugin/Modules.h"
#include "core/Warp.h"
#include "plugin/Processor.h"

namespace houle::module
{
const char* name (int m)
{
    static const char* const names[] = { "Osc A", "Osc B", "Osc C", "Sub", "Noise", "Filter 1", "Filter 2", "Env 1", "Env 2", "Env 3", "Env 4",
                                         "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "LFO 6", "LFO 7", "LFO 8", "LFO 9", "LFO 10",
                                         "Arp 1", "Arp 2", "Arp 3", "Arp 4", "Arp 5", "Arp 6", "Arp 7", "Arp 8", "Arp 9", "Arp 10", "Arp 11", "Arp 12",
                                         "Clip 1", "Clip 2", "Clip 3", "Clip 4", "Clip 5", "Clip 6", "Clip 7", "Clip 8", "Clip 9", "Clip 10", "Clip 11", "Clip 12" };
    static_assert (std::size (names) == Fx1);
    return m < Fx1 ? names[m] : "Effect";
}
int first (int m)
{
    if (m <= OscC) return P::osc (m, 0);
    if (m == Sub) return P::subBase;
    if (m == Noise) return P::noiseBase;
    if (m < Env1) return P::filter (m - Filter1, 0);
    if (m >= Fx1) return P::fx (m - Fx1, 0);
    if (m >= Clip1) return P::clip (m - Clip1, 0);
    if (m >= Arp1) return P::arp (m - Arp1, 0);
    return m < Lfo1 ? P::env (m - Env1, 0) : P::lfo (m - Lfo1, 0);
}
int size (int m)
{
    if (m <= OscC) return P::OscParams;
    if (m == Sub) return P::SubParams;
    if (m == Noise) return P::NoiseParams;
    if (m < Env1) return P::FltParams;
    if (m >= Fx1) return P::FxSlotParams;
    if (m >= Clip1) return P::ClipParams;
    if (m >= Arp1) return P::ArpParams;
    return m < Lfo1 ? int (P::EnvParams) : int (P::LfoParams);
}
bool alike (int a, int b)
{
    const auto kind = [] (int m) { return m <= OscC ? 0 : m == Sub ? 1 : m == Noise ? 2 : m < Env1 ? 3 : m < Lfo1 ? 4 : m < Arp1 ? 5 : m < Clip1 ? 6 : m < Fx1 ? 7 : 8; };
    return a >= 0 && b >= 0 && kind (a) == kind (b);
}
static bool within (int m, int param) { return param >= first (m) && param < first (m) + size (m); }

static int warpMode (const Processor& p, int osc, int slot) { const auto& q = p.parameter (P::osc (osc, P::warp (slot, P::WarpKind))); return int (q.info().toReal (q.getValue()) + 0.5f); }
static float warpNorm (int mode) { return registry()[size_t (P::osc (0, P::OscWarp))].toNorm (float (mode)); }
// The same warp, listening to another node.
static int listening (int mode, int node) { return mode - WarpMode::source (mode) + node; }

Copy copy (const Processor& p, int m) { return copy (p.sound(), m); }
Copy copy (const Sound& s, int m)
{
    const auto& patch = s.patch;
    Copy c;
    c.from = m;
    for (int i = 0; i < size (m); ++i) c.values.push_back (s.values[size_t (first (m) + i)]);
    if (m <= OscC) { c.recordings = patch.recordings[size_t (m)]; c.table = patch.tables[size_t (m)]; for (size_t s = 0; s < 2; ++s) c.curves[s] = patch.remaps[size_t (m) * 2 + s]; }
    if (m == Noise) c.noise = patch.noise;
    if (m == Filter1 || m == Filter2) c.drawn = patch.drawn[size_t (m - Filter1)];
    if (m >= Fx1) { c.effect = patch.fx.slots[size_t (m - Fx1)]; c.effect.lanes = {}; } // what a splitter holds is not its own
    else if (m >= Clip1) c.clip = patch.score.clips[size_t (m - Clip1)];
    else if (m >= Arp1) c.pattern = patch.score.patterns[size_t (m - Arp1)];
    else if (m >= Lfo1) { c.curves[0] = patch.lfos[size_t (m - Lfo1)]; c.path = patch.paths[size_t (m - Lfo1)]; }
    std::vector<int> from;
    const auto take = [&] (int i, int offset, int drives) { from.push_back (i); c.lines.push_back ({ patch.routes[size_t (i)], s.values[size_t (P::matrix (i))], offset, drives }); };
    for (int i = 0; i < P::numRoutes; ++i) if (const auto& r = patch.routes[size_t (i)]; r.used() && within (m, r.dest)) take (i, r.dest - first (m), -1);
    // And what drives the amounts of those.
    for (size_t k = 0; k < from.size(); ++k)
        for (int i = 0; i < P::numRoutes; ++i)
            if (const auto& r = patch.routes[size_t (i)]; r.used() && r.dest == P::matrix (from[k]) && std::find (from.begin(), from.end(), i) == from.end()) take (i, 0, int (k));
    return c;
}

bool takes (const Processor& p, int m, const Copy& c)
{
    if (! alike (c.from, m)) return false;
    Place place; int index = 0;
    return m < Fx1 || fxLanes (c.effect.type) == 0 || ! placeOf (p.patch().fx, m - Fx1, place, index) || place.splitter < 0;
}
void paste (Processor& p, int m, const Copy& c, bool withModulations)
{
    if (! takes (p, m, c)) return;
    p.replaced (m);
    p.beginEdit();
    const EffectsHeld held (p);
    if (m >= Fx1) // the lanes that go take what they hold with them
    {
        const auto old = p.patch().fx.slots[size_t (m - Fx1)];
        for (int l = fxLanes (c.effect.type); l < kLanes; ++l) for (int child : old.lanes[size_t (l)]) removeEffect (p, child);
    }
    // Another effect takes the place: the modulations of the old one would move something else.
    if (withModulations || (m >= Fx1 && p.patch().fx.slots[size_t (m - Fx1)].type != c.effect.type))
    {
        const auto old = p.patch();
        for (int i = 0; i < P::numRoutes; ++i) if (old.routes[size_t (i)].used() && within (m, old.routes[size_t (i)].dest)) p.removeRoute (i);
    }
    p.edit ([&] (Patch& q)
    {
        if (m <= OscC) { q.recordings[size_t (m)] = c.recordings; q.tables[size_t (m)] = c.table; for (size_t s = 0; s < 2; ++s) q.remaps[size_t (m) * 2 + s] = c.curves[s]; }
        if (m == Noise) q.noise = c.noise;
        if ((m == Filter1 || m == Filter2) && c.drawn) q.drawn[size_t (m - Filter1)] = c.drawn;
        if (m >= Fx1) { auto& slot = q.fx.slots[size_t (m - Fx1)]; auto lanes = std::move (slot.lanes); slot = c.effect; slot.lanes = std::move (lanes); }
        else if (m >= Clip1) { if (c.clip) q.score.clips[size_t (m - Clip1)] = c.clip; }
        else if (m >= Arp1) { if (c.pattern) q.score.patterns[size_t (m - Arp1)] = c.pattern; }
        else if (m >= Lfo1) { q.lfos[size_t (m - Lfo1)] = c.curves[0]; q.paths[size_t (m - Lfo1)] = c.path; }
    });
    for (int i = 0; i < size (m); ++i) p.setParam (first (m) + i, c.values[size_t (i)]);
    if (m <= OscC)
        for (int s = 0; s < 2; ++s)
        {
            // B modulated by A, copied onto A, is A modulated by B. Modulating itself stays so.
            const int mode = warpMode (p, m, s), node = WarpMode::source (mode);
            if (node == c.from) p.setParam (P::osc (m, P::warp (s, P::WarpKind)), warpNorm (listening (mode, m)));
            else if (node == m) p.setParam (P::osc (m, P::warp (s, P::WarpKind)), warpNorm (listening (mode, c.from)));
        }
    if (withModulations)
    {
        std::vector<int> made;
        for (const auto& l : c.lines)
        {
            auto r = l.route;
            const int driven = l.drives < 0 ? 0 : made[size_t (l.drives)];
            r.dest = l.drives < 0 ? first (m) + l.offset : P::matrix (driven);
            made.push_back (driven < 0 ? -1 : p.addRoute (r, l.amount)); // -1: no line is left
        }
    }
    p.endEdit();
}

void initialise (Processor& p, int m)
{
    p.replaced (m);
    p.beginEdit();
    const auto old = p.patch();
    for (int i = 0; i < P::numRoutes; ++i) if (old.routes[size_t (i)].used() && within (m, old.routes[size_t (i)].dest)) p.removeRoute (i);
    const Patch fresh;
    p.edit ([&] (Patch& q)
    {
        if (m <= OscC) { q.recordings[size_t (m)] = {}; q.tables[size_t (m)] = fresh.tables[size_t (m)]; for (size_t s = 0; s < 2; ++s) q.remaps[size_t (m) * 2 + s] = fresh.remaps[0]; }
        if (m == Noise) q.noise = fresh.noise;
        if (m == Filter1 || m == Filter2) q.drawn[size_t (m - Filter1)] = fresh.drawn[size_t (m - Filter1)];
        if (m >= Fx1) { auto& slot = q.fx.slots[size_t (m - Fx1)]; const FxPatch::Slot usual; slot.curves = usual.curves; slot.impulse = usual.impulse; slot.drawn = usual.drawn; }
        else if (m >= Clip1) q.score.clips[size_t (m - Clip1)] = Score::blankClip();
        else if (m >= Arp1) q.score.patterns[size_t (m - Arp1)] = Score::plainPattern();
        else if (m >= Lfo1) { q.lfos[size_t (m - Lfo1)] = fresh.lfos[size_t (m - Lfo1)]; q.paths[size_t (m - Lfo1)] = fresh.paths[size_t (m - Lfo1)]; }
    });
    const bool on = m <= Filter2 && p.parameter (first (m)).getValue() > 0.5f; // it stays on
    for (int i = 0; i < size (m); ++i) p.setParam (first (m) + i, p.parameter (first (m) + i).getDefaultValue());
    if (m <= Filter2) p.setParam (first (m), on ? 1.0f : 0.0f);
    p.endEdit();
}

// The automations of the clips follow what they move.
template <typename F> static void moveLanes (Patch& q, const F& moved)
{
    for (auto& c : q.score.clips)
        if (c && std::any_of (c->lanes.begin(), c->lanes.end(), [&] (const Lane& l) { return moved (l.target) != l.target; }))
        {
            auto n = std::make_shared<Clip> (*c);
            for (auto& l : n->lanes) l.target = moved (l.target);
            c = n;
        }
}
void swapOscs (Processor& p, int a, int b)
{
    if (a == b || ! alike (a, b) || a > OscC) return;
    p.replaced (a); p.replaced (b);
    p.beginEdit();
    const auto x = copy (p, a), y = copy (p, b);
    for (int i = 0; i < P::OscParams; ++i) { p.setParam (P::osc (a, i), y.values[size_t (i)]); p.setParam (P::osc (b, i), x.values[size_t (i)]); }
    for (int i = 0; i < P::StripParams; ++i) // their place in the mixer goes with them
    {
        const float v = p.parameter (P::strip (a, i)).getValue();
        p.setParam (P::strip (a, i), p.parameter (P::strip (b, i)).getValue()); p.setParam (P::strip (b, i), v);
    }
    for (int i = 0; i < P::ZoneParams; ++i) // and the keys and velocities it plays
    {
        const float v = p.parameter (P::zone (a, i)).getValue();
        p.setParam (P::zone (a, i), p.parameter (P::zone (b, i)).getValue()); p.setParam (P::zone (b, i), v);
    }
    const auto other = [&] (int v, int base) { return v == base + a ? base + b : v == base + b ? base + a : v; };
    const auto moved = [&] (int d) // where a parameter goes
    {
        return within (a, d) ? d + first (b) - first (a) : within (b, d) ? d + first (a) - first (b)
             : d >= P::zone (a, 0) && d < P::zone (a, P::ZoneParams) ? d + P::zone (b, 0) - P::zone (a, 0) : d >= P::zone (b, 0) && d < P::zone (b, P::ZoneParams) ? d + P::zone (a, 0) - P::zone (b, 0)
             : P::stripOf (d) == a ? d + P::strip (b, 0) - P::strip (a, 0) : P::stripOf (d) == b ? d + P::strip (a, 0) - P::strip (b, 0) : d;
    };
    p.edit ([&] (Patch& q)
    {
        std::swap (q.tables[size_t (a)], q.tables[size_t (b)]); std::swap (q.recordings[size_t (a)], q.recordings[size_t (b)]);
        for (size_t s = 0; s < 2; ++s) std::swap (q.remaps[size_t (a) * 2 + s], q.remaps[size_t (b) * 2 + s]);
        for (auto& r : q.routes)
        {
            r.dest = moved (r.dest);
            r.source = other (r.source, Source::OscA); r.aux = other (r.aux, Source::OscA);
        }
        moveLanes (q, moved);
    });
    for (int o = 0; o < P::numOscs; ++o)
        for (int s = 0; s < 2; ++s)
            if (const int mode = warpMode (p, o, s), node = WarpMode::source (mode); node == a || node == b)
                p.setParam (P::osc (o, P::warp (s, P::WarpKind)), warpNorm (listening (mode, node == a ? b : a)));
    p.endEdit();
}

void swapWarps (Processor& p, int osc)
{
    p.beginEdit();
    const int one = P::osc (osc, P::OscWarp1), two = P::osc (osc, P::OscWarp2);
    for (int i = 0; i < P::WarpParams; ++i)
    {
        const float v = p.parameter (one + i).getValue();
        p.setParam (one + i, p.parameter (two + i).getValue()); p.setParam (two + i, v);
    }
    p.edit ([&] (Patch& q)
    {
        std::swap (q.remaps[size_t (osc) * 2], q.remaps[size_t (osc) * 2 + 1]);
        const auto moved = [&] (int d) { return d >= one && d < two ? d + P::WarpParams : d >= two && d < two + P::WarpParams ? d - P::WarpParams : d; };
        for (auto& r : q.routes) r.dest = moved (r.dest);
        moveLanes (q, moved);
    });
    p.endEdit();
}

// --- Racks
std::vector<int>& listOf (FxPatch& fx, const Place& w)
{
    return w.splitter >= 0 && w.splitter < kFxSlots ? fx.slots[size_t (w.splitter)].lanes[size_t (juce::jlimit (0, kLanes - 1, w.lane))] : fx.racks[size_t (juce::jlimit (0, kRacks - 1, w.rack))];
}
bool placeOf (const FxPatch& fx, int slot, Place& place, int& index)
{
    bool found = false;
    eachList (fx, [&] (const std::vector<int>& list, int r, int splitter, int lane)
    {
        for (size_t i = 0; i < list.size() && ! found; ++i) if (list[i] == slot) { place = { r, splitter, lane }; index = int (i); found = true; }
    });
    return found;
}
static void takeOut (FxPatch& fx, int slot) { eachList (fx, [slot] (std::vector<int>& l, int, int, int) { l.erase (std::remove (l.begin(), l.end(), slot), l.end()); }); }

int addEffect (Processor& p, const Place& place, int type, int at)
{
    int slot = -1;
    const auto now = p.patch();
    for (int i = 0; i < kFxSlots && slot < 0; ++i) if (now.fx.slots[size_t (i)].type < 0) slot = i;
    if (slot < 0 || type < 0 || type >= FxKind::Count || (place.splitter >= 0 && fxLanes (type) > 0)) return -1;
    p.replaced (Fx1 + slot); // what was loading for the one that was there is not for this one
    p.beginEdit();
    const EffectsHeld held (p);
    for (int i = 0; i < P::numRoutes; ++i) if (now.routes[size_t (i)].used() && within (Fx1 + slot, now.routes[size_t (i)].dest)) p.removeRoute (i);
    p.edit ([&] (Patch& q)
    {
        q.fx.slots[size_t (slot)] = {}; q.fx.slots[size_t (slot)].type = type;
        auto& list = listOf (q.fx, place);
        list.insert (at < 0 || at > int (list.size()) ? list.end() : list.begin() + at, slot);
    });
    for (int i = 0; i < P::FxSlotParams; ++i) p.setParam (P::fx (slot, i), p.parameter (P::fx (slot, i)).getDefaultValue());
    p.endEdit();
    return slot;
}
void removeEffect (Processor& p, int slot)
{
    p.replaced (Fx1 + slot);
    p.beginEdit();
    const auto old = p.patch();
    for (auto& lane : old.fx.slots[size_t (slot)].lanes) for (int child : lane) removeEffect (p, child);
    for (int i = 0; i < P::numRoutes; ++i) if (old.routes[size_t (i)].used() && within (Fx1 + slot, old.routes[size_t (i)].dest)) p.removeRoute (i);
    p.edit ([&] (Patch& q) { takeOut (q.fx, slot); q.fx.slots[size_t (slot)] = {}; });
    p.endEdit();
}
void moveEffect (Processor& p, int slot, const Place& place, int at)
{
    if (place.splitter >= 0 && fxLanes (p.patch().fx.slots[size_t (slot)].type) > 0) return;
    p.edit ([&] (Patch& q)
    {
        auto& to = listOf (q.fx, place);
        const auto here = std::find (to.begin(), to.end(), slot);
        if (here != to.end() && here - to.begin() < at) --at; // the ones after it slide
        takeOut (q.fx, slot);
        to.insert (to.begin() + juce::jlimit (0, int (to.size()), at), slot);
    });
}
int duplicateEffect (Processor& p, int slot)
{
    const auto now = p.patch();
    Place place;
    int index = 0;
    if (! placeOf (now.fx, slot, place, index)) return -1;
    p.beginEdit();
    const int made = addEffect (p, place, now.fx.slots[size_t (slot)].type, index + 1);
    if (made >= 0)
    {
        paste (p, Fx1 + made, copy (p, Fx1 + slot), true);
        for (int l = 0; l < kLanes; ++l)
            for (int child : now.fx.slots[size_t (slot)].lanes[size_t (l)])
                if (const int c = addEffect (p, { place.rack, made, l }, now.fx.slots[size_t (child)].type); c >= 0) paste (p, Fx1 + c, copy (p, Fx1 + child), true);
    }
    p.endEdit();
    return made;
}
}
