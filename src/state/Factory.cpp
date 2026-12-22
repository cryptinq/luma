#include "state/Factory.h"
#include "core/Number.h"
#include "HouleAssets.h"
#include "core/Filter.h"
#include "core/TableEdit.h"
#include "plugin/Processor.h"
#include <charconv>
#include <map>
#include <mutex>

namespace houle::factory
{
namespace
{
using Text = std::string_view;
Text trim (Text t)
{
    while (! t.empty() && (t.front() == ' ' || t.front() == '\r')) t.remove_prefix (1);
    while (! t.empty() && (t.back() == ' ' || t.back() == '\r')) t.remove_suffix (1);
    return t;
}
std::vector<Text> split (Text t, Text by)
{
    std::vector<Text> v;
    for (;;)
    {
        const auto at = t.find (by);
        v.push_back (trim (t.substr (0, at)));
        if (at == Text::npos) return v;
        t.remove_prefix (at + by.size());
    }
}
// The first word, and what follows.
std::pair<Text, Text> head (Text t) { t = trim (t); const auto at = t.find (' '); return { t.substr (0, at), at == Text::npos ? Text() : trim (t.substr (at)) }; }
bool number (Text t, float& v)
{
    // Not std::from_chars: some of the systems we build for do not have it for floats.
    const std::string s (t);
    char* end = nullptr;
    v = float (readNumber (s.c_str(), &end));
    return end != s.c_str() && *end == 0;
}
struct Line { int at; Text text; };
std::vector<Line> lines (Text all)
{
    std::vector<Line> v;
    int at = 0;
    for (auto l : split (all, "\n")) { ++at; if (! l.empty() && l.front() != '#') v.push_back ({ at, l }); }
    return v;
}

// --- Wavetables
struct Table { TableInfo info; std::vector<Text> steps; int count = 1, line = 0; std::shared_ptr<const Wavetable> made; };
struct Tables
{
    std::vector<Table> all;
    std::vector<TableInfo> infos;
    std::mutex lock;
    Tables()
    {
        for (auto& l : lines ({ Assets::wavetables_txt, size_t (Assets::wavetables_txtSize) }))
        {
            const auto p = split (l.text, " ; ");
            if (p.size() < 4) continue;
            Table t;
            float n = 1; number (p[2], n);
            t.info = { std::string (p[0]), std::string (p[1]) }; t.count = clamp (int (n), 1, kMaxFrames); t.line = l.at;
            t.steps = split (p[3], " | ");
            infos.push_back (t.info);
            all.push_back (std::move (t));
        }
    }
};
Tables& tableList() { static Tables t; return t; }

table::Frames compute (const Table& t, std::vector<std::string>* errors)
{
    table::Frames f (size_t (t.count) * kFrameSize, 0.0f);
    const table::Range all { 0, t.count - 1 };
    for (auto s : t.steps)
    {
        using table::Process;
        if (s == "@normalise") table::apply (f, all, Process::Normalise, 0, 0);
        else if (s == "@offset") table::apply (f, all, Process::RemoveOffset, 0, 0);
        else if (s == "@align") table::apply (f, all, Process::AlignPhases, 0, 0);
        else if (s == "@blur") table::apply (f, all, Process::BlurFrames, kFrameSize / 16, 0);
        else
        {
            const Formula g { std::string (s) };
            if (! g.ok()) { if (errors) errors->push_back ("wavetables.txt:" + std::to_string (t.line) + ": " + g.error + " at " + std::to_string (g.at + 1)); return f; }
            table::apply (f, g, 0, uint64_t (t.line) * 7919 + 1);
        }
    }
    return f;
}

// --- Presets
struct Preset { PresetInfo info; std::vector<Line> text; };
struct Presets
{
    std::vector<Preset> all;
    std::vector<PresetInfo> infos;
    std::map<std::string, float, std::less<>> levels;
    Presets()
    {
        for (auto& l : lines ({ Assets::levels_txt, size_t (Assets::levels_txtSize) }))
            if (const auto p = split (l.text, " ; "); p.size() == 2) if (float v; number (p[1], v)) levels[std::string (p[0])] = v;
        for (auto& l : lines ({ Assets::presets_txt, size_t (Assets::presets_txtSize) }))
        {
            if (l.text.front() == '=')
            {
                const auto p = split (l.text.substr (1), " ; ");
                Preset q;
                q.info.name = p[0];
                if (p.size() > 1) q.info.category = p[1];
                if (p.size() > 2) for (auto t : split (p[2], ",")) q.info.tags.emplace_back (t);
                if (p.size() > 3) q.info.note = p[3];
                all.push_back (std::move (q));
            }
            else if (! all.empty()) all.back().text.push_back (l);
        }
        for (auto& p : all) infos.push_back (p.info);
    }
};
const Presets& presetList() { static const Presets p; return p; }

// Turns the lines of one preset into a sound.
struct Reader
{
    Sound s;
    std::vector<std::string>* errors;
    int line = 0, numFx = 0, numRoutes = 0, numMacros = 0;
    std::array<int, kFxSlots> fx {};

    explicit Reader (std::vector<std::string>* e) : errors (e) { for (auto& p : registry()) s.values.push_back (p.defaultNorm()); }
    void wrong (const std::string& what) { if (errors) errors->push_back ("presets.txt:" + std::to_string (line) + ": " + what); }

    // "f1.cutoff", "a.position", "fx2.mix", or an identifier as it is.
    int find (Text t)
    {
        const auto dot = t.find ('.');
        if (dot == Text::npos) { const int i = findParam (t); if (i < 0) wrong ("unknown setting " + std::string (t)); return i; }
        const auto m = t.substr (0, dot);
        const std::string k (t.substr (dot + 1));
        const auto last = m.empty() ? '0' : m.back();
        if (m.rfind ("fx", 0) == 0)
        {
            float n = 0;
            if (! number (m.substr (2), n) || n < 1 || int (n) > numFx) { wrong ("no effect " + std::string (m)); return -1; }
            const int slot = fx[size_t (n) - 1], base = P::fxBase + slot * P::FxSlotParams;
            if (k == "mix") return base + P::FxMix;
            if (k == "on") return base + P::FxOn;
            const auto& type = fxTypes()[size_t (s.patch.fx.slots[size_t (slot)].type)];
            for (size_t i = 0; i < type.params.size(); ++i) if (type.params[i].id == k) return base + P::FxFirst + int (i);
            wrong ("no setting " + k + " in " + std::string (type.id));
            return -1;
        }
        std::string id;
        if (m == "a" || m == "b" || m == "c") id = "osc_" + std::string (m) + "_" + k;
        else if (m == "sub" || m == "noise") id = std::string (m) + "_" + k;
        else if (m == "f1" || m == "f2") id = std::string ("filter") + last + "_" + k;
        else if (m.size() >= 2 && (m[0] == 'e' || m[0] == 'l')) id = (m[0] == 'e' ? "env" : "lfo") + std::string (m.substr (1)) + "_" + k;
        const int i = findParam (id);
        if (i < 0) wrong ("unknown setting " + std::string (t));
        return i;
    }
    const ParamInfo& info (int i) const { return P::isFx (i) ? *fxMeaning (i, s.patch.fx.slots[size_t (fxSlotOf (i))].type) : registry()[size_t (i)]; }
    void put (int i, Text value)
    {
        if (i < 0) return;
        float n = 0;
        if (! info (i).parse (value, n)) { wrong ("cannot read " + std::string (value) + " for " + info (i).id); return; }
        s.values[size_t (i)] = info (i).snap (n);
    }
    void set (Text name, Text value) { put (find (name), value); }
    void settings (const std::vector<Text>& parts, Text module)
    {
        for (size_t i = 1; i < parts.size(); ++i) { const auto [k, v] = head (parts[i]); set (std::string (module) + "." + std::string (k), v); }
    }
    void route (int source, Text dest, Text amount, int aux = Source::None)
    {
        if (numRoutes >= P::numRoutes) { wrong ("too many modulations"); return; }
        const int d = find (dest);
        if (d < 0) return;
        if (! registry()[size_t (d)].modulatable) wrong (std::string (dest) + " cannot be modulated");
        auto& r = s.patch.routes[size_t (numRoutes)];
        r.source = source; r.dest = d; r.aux = aux;
        if (! amount.empty() && amount.front() == '~') { r.bipolar = true; amount.remove_prefix (1); }
        put (P::matrixBase + numRoutes++, amount);
    }
    int source (Text t)
    {
        const int i = findSource (t);
        if (i == Source::None) wrong ("unknown source " + std::string (t));
        return i;
    }

    void read (const Line& l)
    {
        line = l.at;
        const auto parts = split (l.text, " ; ");
        const auto [word, rest] = head (parts[0]);
        if (word == "a" || word == "b" || word == "c")
        {
            const size_t o = size_t (word[0] - 'a');
            if (auto t = table (rest)) s.patch.tables[o] = t; else wrong ("no wavetable " + std::string (rest));
            set (std::string (word) + ".on", "on");
            settings (parts, word);
        }
        else if (word == "sub" || word == "noise")
        {
            set (std::string (word) + ".on", "on");
            if (word == "sub") set ("sub.shape", rest);
            else
            {
                const auto& all = computedNoises();
                const auto n = std::find_if (all.begin(), all.end(), [r = rest] (auto& x) { return x->name() == r; });
                if (n != all.end()) s.patch.noise = *n; else wrong ("no noise " + std::string (rest));
            }
            settings (parts, word);
        }
        else if (word == "f1" || word == "f2")
        {
            const int type = findFilterType (std::string (rest));
            if (type < 0) wrong ("no filter " + std::string (rest));
            const int f = word == "f1" ? 0 : 1;
            s.values[size_t (P::filter (f, P::FltType))] = registry()[size_t (P::filter (f, P::FltType))].toNorm (float (std::max (0, type)));
            set (std::string (word) + ".on", "on");
            settings (parts, word);
        }
        else if (word.size() == 2 && word[0] == 'e' && word[1] >= '1' && word[1] <= '4')
        {
            Text r = rest;
            for (const char* k : { "attack", "decay", "sustain", "release" }) { const auto [v, more] = head (r); set (std::string (word) + "." + k, v); r = more; }
            settings (parts, word);
        }
        else if (word.size() >= 2 && word[0] == 'l' && word[1] >= '1' && word[1] <= '9' && word.find ('.') == Text::npos)
        {
            set (std::string (word) + (rest.find ("Hz") != Text::npos ? ".rate" : ".division"), rest);
            settings (parts, word);
        }
        else if (word == "shape")
        {
            const auto [which, points] = head (rest);
            float n = 0;
            if (which.empty() || ! number (which.substr (1), n) || n < 1 || n > kNumLfos) { wrong ("no LFO " + std::string (which)); return; }
            auto& to = s.patch.lfos[size_t (n) - 1];
            to.points.clear();
            for (auto p : split (points, ","))
            {
                const auto [x, yc] = head (p); const auto [y, c] = head (yc);
                ShapePoint q {};
                if (! number (x, q.x) || ! number (y, q.y) || ! number (c, q.curve)) { wrong ("cannot read the point " + std::string (p)); return; }
                if (! to.points.empty() && q.x < to.points.back().x) wrong ("points out of order");
                to.points.push_back (q);
            }
            if (to.points.size() < 2 || to.points.front().x != 0 || to.points.back().x != 1) wrong ("a shape goes from 0 to 1");
        }
        else if (word == "path")
        {
            const auto [which, points] = head (rest);
            float n = 0;
            if (which.empty() || ! number (which.substr (1), n) || n < 1 || n > kNumLfos) { wrong ("no LFO " + std::string (which)); return; }
            auto& to = s.patch.paths[size_t (n) - 1];
            to.points.clear();
            for (auto p : split (points, ","))
            {
                const auto [x, y] = head (p);
                PathPoint q;
                if (! number (x, q.x) || ! number (y, q.y) || q.x < 0 || q.x > 1 || q.y < 0 || q.y > 1) { wrong ("cannot read the point " + std::string (p)); return; }
                to.points.push_back (q);
            }
            if (to.points.size() < 2) wrong ("a path has two points at least");
        }
        else if (word == "room") // of the last effect
        {
            int k = -1;
            for (int i = 0; i < int (Sample::roomNames().size()); ++i) if (rest == Sample::roomNames()[size_t (i)]) k = i;
            if (k < 0 || numFx == 0) wrong ("no impulse response " + std::string (rest)); else s.patch.fx.slots[size_t (numFx) - 1].impulse = Sample::room (k);
        }
        else if (word == "drawn") // of a filter: "drawn f1 Vowels"
        {
            const auto [which, name] = head (rest);
            bool known = false;
            for (auto& [n, d] : DrawnFilter::presets()) if (name == n && (which == "f1" || which == "f2")) { s.patch.drawn[which == "f1" ? 0 : 1] = d; known = true; }
            if (! known) wrong ("no drawn filter " + std::string (name));
        }
        else if (word == "fx" || word.rfind ("fx.", 0) == 0) // fx.bus1: in that rack; fx.2.1: in the first lane of the second effect
        {
            const int type = findFxType (std::string (rest));
            if (type < 0 || numFx >= kFxSlots) { wrong ("no effect " + std::string (rest)); return; }
            auto& patch = s.patch.fx;
            auto* list = &patch.racks[0];
            if (word == "fx.bus1") list = &patch.racks[1];
            else if (word == "fx.bus2") list = &patch.racks[2];
            else if (word != "fx")
            {
                const auto at = split (word.substr (3), ".");
                float n = 0, lane = 0;
                if (at.size() != 2 || ! number (at[0], n) || ! number (at[1], lane) || n < 1 || int (n) > numFx || lane < 1 || int (lane) > fxLanes (patch.slots[size_t (n) - 1].type) || fxLanes (type) > 0) { wrong ("no place " + std::string (word)); return; }
                list = &patch.slots[size_t (n) - 1].lanes[size_t (lane) - 1];
            }
            patch.slots[size_t (numFx)].type = type; list->push_back (numFx); fx[size_t (numFx)] = numFx;
            const int base = P::fxBase + numFx * P::FxSlotParams;
            for (int k = 0; k < P::FxSlotParams; ++k) if (const auto* m = fxMeaning (base + k, type)) s.values[size_t (base + k)] = m->defaultNorm();
            ++numFx;
            settings (parts, "fx" + std::to_string (numFx));
        }
        else if (word == ">")
        {
            const auto [from, more] = head (rest); const auto [dest, amount] = head (more);
            const auto by = split (amount, " * ");
            route (source (from), dest, by[0], by.size() > 1 ? source (by[1]) : int (Source::None));
        }
        else if (word == "macro")
        {
            const auto colon = rest.find (" : ");
            if (colon == Text::npos || numMacros >= kNumMacros) { wrong ("a macro is \"macro Name : destination amount\""); return; }
            s.patch.macroNames[size_t (numMacros)] = trim (rest.substr (0, colon));
            const auto one = [&] (Text t) { const auto [d, a] = head (t); route (Source::Macro1 + numMacros, d, a); };
            one (rest.substr (colon + 3));
            for (size_t i = 1; i < parts.size(); ++i) one (parts[i]);
            ++numMacros;
        }
        else if (word == "vel")
        {
            float n = 0;
            if (! registry()[P::Amp].parse (rest, n)) { wrong ("cannot read " + std::string (rest)); return; }
            s.values[P::Amp] = 1 - n;
            route (Source::Velocity, "amp", rest);
        }
        else set (word, rest);
    }
};
}

const std::vector<TableInfo>& tables() { return tableList().infos; }
std::shared_ptr<const Wavetable> table (std::string_view name)
{
    auto& all = tableList();
    const std::lock_guard l (all.lock);
    for (auto& t : all.all)
        if (t.info.name == name) { if (! t.made) t.made = Wavetable::create (t.info.name, compute (t, nullptr)); return t.made; }
    return {};
}
// By content: undoing brings back another object.
bool isFactory (const std::shared_ptr<const Wavetable>& w)
{
    auto& all = tableList();
    const std::lock_guard l (all.lock);
    return w && std::any_of (all.all.begin(), all.all.end(), [&] (auto& t) { return t.made && (t.made == w || (t.made->name() == w->name() && t.made->source() == w->source())); });
}

const std::vector<PresetInfo>& presets() { return presetList().infos; }
static Sound make (const Preset& p, std::vector<std::string>* errors)
{
    Reader r (errors);
    for (auto& l : p.text) r.read (l);
    r.s.patch.name = p.info.name;
    r.s.patch.about = { p.info.category, HOULE_NAME, p.info.note, p.info.tags };
    const auto& levels = presetList().levels;
    if (const auto it = levels.find (p.info.name); it != levels.end()) r.s.values[P::MasterVolume] = registry()[P::MasterVolume].toNorm (std::pow (10.0f, it->second / 20));
    else if (errors) errors->push_back (p.info.name + ": its level has not been measured (houle-factory)");
    return std::move (r.s);
}
Sound preset (size_t i) { return make (presetList().all[i], nullptr); }

std::vector<std::string> mistakes()
{
    std::vector<std::string> v;
    for (auto& t : tableList().all) compute (t, &v);
    for (auto& p : presetList().all) make (p, &v);
    return v;
}
}
