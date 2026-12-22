#include "plugin/Modules.h"
#include "core/Warp.h"
#include "plugin/Processor.h"

namespace houle::module
{
const char* name (int m)
{
    static const char* const names[] = { "Osc A", "Osc B", "Osc C", "Sub", "Noise", "Filter 1", "Filter 2", "Env 1", "Env 2", "Env 3", "Env 4",
                                         "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "LFO 6", "LFO 7", "LFO 8", "LFO 9", "LFO 10" };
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
    return m < Lfo1 ? P::env (m - Env1, 0) : P::lfo (m - Lfo1, 0);
}
int size (int m)
{
    if (m <= OscC) return P::OscParams;
    if (m == Sub) return P::SubParams;
    if (m == Noise) return P::NoiseParams;
    if (m < Env1) return P::FltParams;
    if (m >= Fx1) return P::FxSlotParams;
    return m < Lfo1 ? int (P::EnvParams) : int (P::LfoParams);
}
bool alike (int a, int b)
{
    const auto kind = [] (int m) { return m <= OscC ? 0 : m == Sub ? 1 : m == Noise ? 2 : m < Env1 ? 3 : m < Lfo1 ? 4 : m < Fx1 ? 5 : 6; };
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
    if (m <= OscC) { c.table = patch.tables[size_t (m)]; for (size_t s = 0; s < 2; ++s) c.curves[s] = patch.remaps[size_t (m) * 2 + s]; }
    if (m == Noise) c.noise = patch.noise;
    if (m >= Fx1) c.effect = patch.fx.slots[size_t (m - Fx1)];
    else if (m >= Lfo1) c.curves[0] = patch.lfos[size_t (m - Lfo1)];
    for (int i = 0; i < P::numRoutes; ++i)
        if (const auto& r = patch.routes[size_t (i)]; r.used() && within (m, r.dest)) c.lines.push_back ({ r, s.values[size_t (P::matrix (i))], r.dest - first (m) });
    return c;
}

void paste (Processor& p, int m, const Copy& c, bool withModulations)
{
    if (! alike (c.from, m)) return;
    p.beginEdit();
    const EffectsHeld held (p);
    // Another effect takes the place: the modulations of the old one would move something else.
    if (withModulations || (m >= Fx1 && p.patch().fx.slots[size_t (m - Fx1)].type != c.effect.type))
    {
        const auto old = p.patch();
        for (int i = 0; i < P::numRoutes; ++i) if (old.routes[size_t (i)].used() && within (m, old.routes[size_t (i)].dest)) p.removeRoute (i);
    }
    p.edit ([&] (Patch& q)
    {
        if (m <= OscC) { q.tables[size_t (m)] = c.table; for (size_t s = 0; s < 2; ++s) q.remaps[size_t (m) * 2 + s] = c.curves[s]; }
        if (m == Noise) q.noise = c.noise;
        if (m >= Fx1) q.fx.slots[size_t (m - Fx1)] = c.effect;
        else if (m >= Lfo1) q.lfos[size_t (m - Lfo1)] = c.curves[0];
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
        for (const auto& l : c.lines)
        {
            const int line = p.addRoute (l.route.source, first (m) + l.offset);
            if (line < 0) break;
            p.edit ([&] (Patch& q) { auto& r = q.routes[size_t (line)]; r = l.route; r.dest = first (m) + l.offset; });
            p.setParam (P::matrix (line), l.amount);
        }
    p.endEdit();
}

void initialise (Processor& p, int m)
{
    p.beginEdit();
    const auto old = p.patch();
    for (int i = 0; i < P::numRoutes; ++i) if (old.routes[size_t (i)].used() && within (m, old.routes[size_t (i)].dest)) p.removeRoute (i);
    const Patch fresh;
    p.edit ([&] (Patch& q)
    {
        if (m <= OscC) { q.tables[size_t (m)] = fresh.tables[size_t (m)]; for (size_t s = 0; s < 2; ++s) q.remaps[size_t (m) * 2 + s] = fresh.remaps[0]; }
        if (m == Noise) q.noise = fresh.noise;
        if (m >= Fx1) q.fx.slots[size_t (m - Fx1)].curves = FxPatch::Slot().curves;
        else if (m >= Lfo1) q.lfos[size_t (m - Lfo1)] = fresh.lfos[size_t (m - Lfo1)];
    });
    const bool on = m <= Filter2 && p.parameter (first (m)).getValue() > 0.5f; // it stays on
    for (int i = 0; i < size (m); ++i) p.setParam (first (m) + i, p.parameter (first (m) + i).getDefaultValue());
    if (m <= Filter2) p.setParam (first (m), on ? 1.0f : 0.0f);
    p.endEdit();
}

void swapOscs (Processor& p, int a, int b)
{
    if (a == b || ! alike (a, b) || a > OscC) return;
    p.beginEdit();
    const auto x = copy (p, a), y = copy (p, b);
    for (int i = 0; i < P::OscParams; ++i) { p.setParam (P::osc (a, i), y.values[size_t (i)]); p.setParam (P::osc (b, i), x.values[size_t (i)]); }
    const auto other = [&] (int v, int base) { return v == base + a ? base + b : v == base + b ? base + a : v; };
    p.edit ([&] (Patch& q)
    {
        std::swap (q.tables[size_t (a)], q.tables[size_t (b)]);
        for (size_t s = 0; s < 2; ++s) std::swap (q.remaps[size_t (a) * 2 + s], q.remaps[size_t (b) * 2 + s]);
        for (auto& r : q.routes)
        {
            if (within (a, r.dest)) r.dest += first (b) - first (a);
            else if (within (b, r.dest)) r.dest += first (a) - first (b);
            r.source = other (r.source, Source::OscA); r.aux = other (r.aux, Source::OscA);
        }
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
        for (auto& r : q.routes)
        {
            if (r.dest >= one && r.dest < two) r.dest += P::WarpParams;
            else if (r.dest >= two && r.dest < two + P::WarpParams) r.dest -= P::WarpParams;
        }
    });
    p.endEdit();
}

// --- Racks
int addEffect (Processor& p, int rack, int type, int at)
{
    int slot = -1;
    const auto now = p.patch();
    for (int i = 0; i < kFxSlots && slot < 0; ++i) if (now.fx.slots[size_t (i)].type < 0) slot = i;
    if (slot < 0 || type < 0 || type >= FxKind::Count) return -1;
    p.beginEdit();
    const EffectsHeld held (p);
    for (int i = 0; i < P::numRoutes; ++i) if (now.routes[size_t (i)].used() && within (Fx1 + slot, now.routes[size_t (i)].dest)) p.removeRoute (i);
    p.edit ([&] (Patch& q)
    {
        q.fx.slots[size_t (slot)] = {}; q.fx.slots[size_t (slot)].type = type;
        auto& list = q.fx.racks[size_t (rack)];
        list.insert (at < 0 || at > int (list.size()) ? list.end() : list.begin() + at, slot);
    });
    for (int i = 0; i < P::FxSlotParams; ++i) p.setParam (P::fx (slot, i), p.parameter (P::fx (slot, i)).getDefaultValue());
    p.endEdit();
    return slot;
}
void removeEffect (Processor& p, int slot)
{
    p.beginEdit();
    const auto old = p.patch();
    for (int i = 0; i < P::numRoutes; ++i) if (old.routes[size_t (i)].used() && within (Fx1 + slot, old.routes[size_t (i)].dest)) p.removeRoute (i);
    p.edit ([&] (Patch& q) { for (auto& r : q.fx.racks) r.erase (std::remove (r.begin(), r.end(), slot), r.end()); q.fx.slots[size_t (slot)] = {}; });
    p.endEdit();
}
void moveEffect (Processor& p, int slot, int rack, int at)
{
    p.edit ([&] (Patch& q)
    {
        auto& to = q.fx.racks[size_t (rack)];
        const auto here = std::find (to.begin(), to.end(), slot);
        if (here != to.end() && here - to.begin() < at) --at; // the ones after it slide
        for (auto& r : q.fx.racks) r.erase (std::remove (r.begin(), r.end(), slot), r.end());
        to.insert (to.begin() + juce::jlimit (0, int (to.size()), at), slot);
    });
}
int duplicateEffect (Processor& p, int slot)
{
    p.beginEdit();
    const auto now = p.patch();
    int made = -1;
    for (int r = 0; r < kRacks; ++r)
        for (int i = 0; i < int (now.fx.racks[size_t (r)].size()); ++i)
            if (now.fx.racks[size_t (r)][size_t (i)] == slot && (made = addEffect (p, r, now.fx.slots[size_t (slot)].type, i + 1)) >= 0)
                paste (p, Fx1 + made, copy (p, Fx1 + slot), true);
    p.endEdit();
    return made;
}
}
