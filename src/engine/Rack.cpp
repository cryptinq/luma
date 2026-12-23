#include "engine/Rack.h"
#include "params/Params.h"

namespace houle
{
void Racks::setPatch (const FxPatch& p)
{
    if (serial > 0 && p == shown) return;
    ++serial;
    auto next = std::make_shared<Plan>();
    next->serial = serial;
    std::array<bool, kFxSlots> used {};
    const auto put = [&] (int s, int r, int parent, int lane)
    {
        if (s < 0 || s >= kFxSlots) return;
        const auto i = size_t (s);
        const auto& slot = p.slots[i];
        if (used[i] || slot.type < 0 || slot.type >= FxKind::Count || (parent >= 0 && fxLanes (slot.type) > 0)) return; // no splitter in a splitter
        used[i] = true;
        if (! made[i] || types[i] != slot.type)
        {
            if (made[i]) old.push_back ({ madeAt[i], serial, made[i] });
            madeAt[i] = serial;
            made[i] = makeEffect (slot.type);
            made[i]->prepare (rate);
            types[i] = slot.type; ++ids[i];
        }
        const auto impulse = slot.type == FxKind::Convolution ? Impulse::of (slot.impulse, rate) : nullptr;
        const auto drawn = slot.type == FxKind::Filter ? slot.drawn : nullptr;
        if (! curves[i] || ! (shown.slots[i].curves == slot.curves) || curves[i]->impulse != impulse || curves[i]->drawn != drawn)
        {
            if (curves[i]) old.push_back ({ curvesAt[i], serial, curves[i] });
            curvesAt[i] = serial;
            curves[i] = std::make_shared<FxCurves> (FxCurves { ShapeTable (slot.curves[0]), ShapeTable (slot.curves[1]), impulse, drawn });
        }
        auto& n = next->nodes[size_t (next->count++)];
        n.slot = s; n.type = slot.type; n.rack = r; n.parent = parent; n.lane = lane; n.id = ids[i]; n.effect = made[i].get(); n.curves = curves[i].get();
    };
    // A splitter, then what it holds, lane after lane.
    for (int r = 0; r < kRacks; ++r)
        for (int s : p.racks[size_t (r)])
        {
            const bool free = s >= 0 && s < kFxSlots && ! used[size_t (s)];
            put (s, r, -1, 0);
            if (free) for (int l = 0; l < fxLanes (p.slots[size_t (s)].type); ++l) for (int child : p.slots[size_t (s)].lanes[size_t (l)]) put (child, r, s, l);
        }
    // A module that comes back later is a new one: it does not bring its old tail along.
    for (size_t i = 0; i < used.size(); ++i)
        if (! used[i] && made[i]) { old.push_back ({ madeAt[i], serial, made[i] }); made[i] = nullptr; types[i] = -1; ++ids[i]; }
    shown = p;
    plans.publish (std::move (next));
    collect();
}

void Racks::collect()
{
    plans.collect();
    const uint32_t done = settled.load (std::memory_order_acquire);
    // Neither does it know what came and went while it was not running: the plans after the one it holds, but the last.
    const auto held = plans.used();                  // in this order: what it held before is in `seen`
    const uint32_t known = std::max (held ? held->serial : 0, seen.load (std::memory_order_seq_cst));
    old.erase (std::remove_if (old.begin(), old.end(), [&] (auto& o) { return int32_t (done - o.until) >= 0 || int32_t (o.from - known) > 0; }), old.end());
}

void Racks::prepare (double r)
{
    rate = r;
    for (auto& m : made) if (m) m->prepare (rate);
    // Impulse responses are made for one rate: the arrangement is published again with the right ones.
    if (serial > 0) { const auto again = shown; shown = {}; setPatch (again); }
}

void Racks::reset() noexcept
{
    if (const auto* p = plans.adopt()) { next = *p; waiting = true; seen.store (p->serial, std::memory_order_seq_cst); }
    ready = true;
    count = 0; // what was running is forgotten, not faded
    if (! waiting) { next = plan; waiting = true; }
    rest();
}

void Racks::take() noexcept
{
    std::array<float, kFxSlots> presence {}, feed {};
    std::array<int, kFxSlots> was {};
    for (int k = 0; k < plan.count; ++k)
    {
        was[size_t (k)] = -1;
        for (int j = 0; j < count; ++j) if (run[size_t (j)].effect == plan.nodes[size_t (k)].effect) { was[size_t (k)] = j; presence[size_t (k)] = run[size_t (j)].presence; feed[size_t (k)] = run[size_t (j)].feed; }
    }
    count = plan.count; used.fill (false);
    for (int k = 0; k < count; ++k) used[size_t (plan.nodes[size_t (k)].rack)] = true;
    for (int k = 0; k < count; ++k)
    {
        run[size_t (k)] = plan.nodes[size_t (k)];
        run[size_t (k)].norms.fill (-1);
        run[size_t (k)].presence = presence[size_t (k)];
        run[size_t (k)].feed = feed[size_t (k)];
        if (was[size_t (k)] < 0 || presence[size_t (k)] <= 0) { run[size_t (k)].effect->reset(); run[size_t (k)].feed = 0; }
    }
    changing = false; calm = 0;
}

// What stays is the longest series of modules found in the same order in both arrangements: when one
// is moved, the others go on.
void Racks::compare() noexcept
{
    static_assert (kFxSlots <= 32);
    uint8_t best[kFxSlots + 1][kFxSlots + 1] {};
    const auto same = [&] (int i, int j) { const auto &a = run[size_t (i)], &b = plan.nodes[size_t (j)]; return a.effect == b.effect && a.rack == b.rack && a.parent == b.parent && a.lane == b.lane; };
    for (int i = count; --i >= 0;)
        for (int j = plan.count; --j >= 0;)
            best[i][j] = same (i, j) ? uint8_t (best[i + 1][j + 1] + 1) : std::max (best[i + 1][j], best[i][j + 1]);
    for (int i = 0; i < count; ++i) run[size_t (i)].stays = false;
    for (int i = 0, j = 0; i < count && j < plan.count;)
    {
        if (same (i, j)) { run[size_t (i)].stays = true; ++i; ++j; }
        else if (best[i + 1][j] >= best[i][j + 1]) ++i;
        else ++j;
    }
    for (int i = 0; i < count; ++i) // redrawn curves do not wait
        for (int j = 0; j < plan.count; ++j)
            if (run[size_t (i)].effect == plan.nodes[size_t (j)].effect) run[size_t (i)].curves = plan.nodes[size_t (j)].curves;
}

void Racks::sleep() noexcept
{
    for (int k = 0; k < count; ++k) { run[size_t (k)].effect->reset(); run[size_t (k)].presence = -1; run[size_t (k)].slope = 0; run[size_t (k)].feed = 1; } // -1: as it should be from the start
}

bool Racks::heard (int slot) const noexcept
{
    for (int k = 0; k < count; ++k) if (const auto& m = run[size_t (k)]; m.slot == slot && m.stays && owns (m)) return m.presence > 0 || m.slope > 0;
    return false;
}

void Racks::rest() noexcept
{
    if (ready && waiting) { plan = next; waiting = false; changing = true; }
    if (! changing) return;
    count = std::min (count, kFxSlots);
    take();
    sleep();
    settled.store (plan.serial, std::memory_order_release);
}

void Racks::step (const float* params, int n, const FxClock& clock) noexcept
{
    if (ready && waiting) { plan = next; waiting = false; changing = true; compare(); }
    if (changing)
    {
        bool still = false;
        for (int k = 0; k < count; ++k) still |= ! run[size_t (k)].stays && run[size_t (k)].presence > 0;
        if (! still) take();
    }
    else if (const int before = calm; before < int (rate * 0.02) && (calm += n) >= int (rate * 0.02)) settled.store (plan.serial, std::memory_order_release); // its curves have taken over too
    const float slope = 1 / float (rate * 0.008);
    for (int k = 0; k < count; ++k)
    {
        auto& m = run[size_t (k)];
        const float* p = params + m.slot * P::FxSlotParams;
        // One that leaves keeps its settings: those of its slot may already be those of the next one.
        const bool mine = m.norms[0] < 0 || (m.stays && owns (m));
        if (mine) { m.on = p[P::FxOn] > 0.5f; m.mix = p[P::FxMix]; }
        bool on = m.on && m.stays;
        if (m.parent >= 0) // with its splitter
        {
            bool there = false;
            for (int j = 0; j < k; ++j) if (const auto& o = run[size_t (j)]; o.slot == m.parent && o.rack == m.rack) there = o.on && o.stays;
            on &= there;
        }
        float goal = on ? 1.0f : 0.0f;
        if (m.presence > 0 && m.presence < 1 && std::fabs (m.slope) > 1e-8f) goal = m.slope > 0 ? 1.0f : 0.0f; // a fade goes to its end: turning back would be a corner
        if (m.presence < 0) { m.presence = goal; if (goal == 0) m.feed = 0; }
        if (m.presence == 0 && goal == 0)
        {
            if (m.slope != 0) { m.slope = 0; m.effect->reset(); m.feed = 0; } // switched off: its tail is forgotten
            continue;
        }
        m.slope = goal > m.presence ? slope : goal < m.presence ? -slope : m.slope == 0 ? 1e-9f : m.slope;
        const auto& info = fxTypes()[size_t (m.type)].params;
        if (mine) for (size_t i = 0; i < info.size(); ++i)
            if (const float v = p[P::FxFirst + int (i)]; v != m.norms[i]) { m.norms[i] = v; m.reals[i] = info[i].toReal (v); }
        m.effect->step (m.reals.data(), m.mix, n, clock, m.curves);
    }
}

void Racks::soundOf (int at, float* l, float* r, int n) noexcept
{
    auto& m = run[size_t (at)];
    const int lanes = m.effect->lanes();
    if (lanes == 0) { m.effect->process (l, r, n); return; }
    Effect::Lanes part;
    m.effect->split (l, r, part, n);
    for (int k = at + 1; k < count && run[size_t (k)].parent == m.slot; ++k)
        if (auto& x = run[size_t (k)]; x.lane < lanes) run1 (x, k, part[x.lane][0], part[x.lane][1], n);
    m.effect->join (part, l, r, n);
}

void Racks::run1 (Node& m, int at, float* l, float* r, int n) noexcept
{
    if (m.presence <= 0 && m.slope <= 0) return;
    if (m.presence >= 1 && m.slope >= 0 && m.feed >= 1) { soundOf (at, l, r, n); return; }
    float x[2][kTick];
    std::copy (l, l + n, x[0]); std::copy (r, r + n, x[1]);
    const float most = 1 / float (rate * 0.008);
    for (int i = 0; i < n && m.feed < 1; ++i) { m.feed = std::min (1.0f, m.feed + most); const float g = m.feed * m.feed * (3 - 2 * m.feed); l[i] *= g; r[i] *= g; }
    soundOf (at, l, r, n);
    for (int i = 0; i < n; ++i)
    {
        m.presence = clamp (m.presence + m.slope, 0.0f, 1.0f);
        const float g = m.presence * m.presence * (3 - 2 * m.presence);
        l[i] = x[0][i] + (l[i] - x[0][i]) * g; r[i] = x[1][i] + (r[i] - x[1][i]) * g;
    }
}

void Racks::render (int rack, float* l, float* r, int n) noexcept
{
    for (int k = 0; k < count; ++k) if (auto& m = run[size_t (k)]; m.rack == rack && m.parent < 0) run1 (m, k, l, r, n);
}

bool Racks::silent (int rack) const noexcept
{
    for (int k = 0; k < count; ++k) if (const auto& m = run[size_t (k)]; (rack < 0 || m.rack == rack) && m.presence > 0 && ! m.effect->silent()) return false;
    return true;
}
}
