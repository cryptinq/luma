#include "state/ModuleFile.h"
#include "plugin/Processor.h"
#include "state/Preset.h"
#include "state/State.h"

namespace houle::state
{
static const char* const mark = moduleMark;

juce::File moduleFolder (int m, int type)
{
    using namespace module;
    const auto root = userFolder().getChildFile ("Modules");
    if (m >= Fx1) return root.getChildFile ("Effects").getChildFile (type >= 0 ? fxTypes()[size_t (type)].name : "Other");
    return root.getChildFile (m <= OscC ? "Oscillators" : m == Sub ? "Subs" : m == Noise ? "Noises" : m < Env1 ? "Filters" : m < Lfo1 ? "Envelopes" : m < Arp1 ? "LFOs" : m < Clip1 ? "Arpeggios" : "Clips");
}
juce::File rackFolder() { return userFolder().getChildFile ("Modules").getChildFile ("Racks"); }
juce::Array<juce::File> filesOf (const juce::File& folder, const juce::String& kind) { auto f = folder.findChildFiles (juce::File::findFiles, true, kind); f.sort(); return f; }

static Sound nothing()
{
    Sound s;
    for (auto& p : registry()) s.values.push_back (p.defaultNorm());
    s.patch.about.category = mark;
    return s;
}
// The module goes to the first place of its kind. An oscillator stays where it was: what modulates it is
// told by its place, as when it is copied.
static int placeOf (int m) { using namespace module; return m <= OscC || m == Sub || m == Noise ? m : m < Env1 ? int (Filter1) : m < Lfo1 ? int (Env1) : m < Arp1 ? int (Lfo1) : m < Clip1 ? int (Arp1) : m < Fx1 ? int (Clip1) : int (Fx1); }

juce::Result saveModule (const juce::File& f, const Sound& from, int m)
{
    using namespace module;
    auto s = nothing();
    const auto c = copy (from, m);
    const int to = placeOf (m);
    s.patch.name = f.getFileNameWithoutExtension().toStdString();
    for (int i = 0; i < size (m); ++i) s.values[size_t (first (to) + i)] = c.values[size_t (i)];
    if (m <= OscC) { s.patch.recordings[size_t (m)] = c.recordings; s.patch.tables[size_t (m)] = c.table; for (size_t k = 0; k < 2; ++k) s.patch.remaps[size_t (m) * 2 + k] = c.curves[k]; s.patch.about.tags = { name (m) }; }
    if (m == Noise) s.patch.noise = c.noise;
    if (m == Filter1 || m == Filter2) s.patch.drawn[0] = c.drawn;
    if (m >= Fx1) { s.patch.fx.slots[0] = c.effect; s.patch.fx.racks[0] = { 0 }; }
    else if (m >= Clip1) s.patch.score.clips[0] = c.clip;
    else if (m >= Arp1) s.patch.score.patterns[0] = c.pattern;
    else if (m >= Lfo1) { s.patch.lfos[0] = c.curves[0]; s.patch.paths[0] = c.path; }
    return savePreset (f, s, true);
}
static juce::Result open (const juce::File& f, Sound& s, juce::StringArray& missing)
{
    if (const auto r = loadPreset (f, s, missing); r.failed()) return r;
    return s.patch.about.category == mark ? juce::Result::ok() : juce::Result::fail ("\"" + f.getFileNameWithoutExtension() + "\" is a whole sound, not a module: load it from the browser.");
}
juce::Result loadModule (const juce::File& f, module::Copy& c, juce::StringArray& missing)
{
    Sound s;
    if (const auto r = open (f, s, missing); r.failed()) return r;
    // Its folder says what it is.
    using namespace module;
    const auto is = [&] (int m) { return f.isAChildOf (moduleFolder (m)); };
    int m = -1;
    for (int k : { int (OscA), int (Sub), int (Noise), int (Filter1), int (Env1), int (Lfo1), int (Arp1), int (Clip1) }) if (is (k)) m = k;
    if (m < 0) m = s.patch.fx.racks[0].empty() ? int (OscA) : int (Fx1) + s.patch.fx.racks[0][0];
    if (m == OscA) for (int o : { int (OscB), int (OscC) }) if (s.patch.about.tags == std::vector<std::string> { name (o) }) m = o;
    c = copy (s, m);
    c.lines.clear();
    return juce::Result::ok();
}

// Twelve slots at once.
static bool ofBank (int param, bool clips) { return clips ? param >= P::clipBase && param < P::MidiOut : param >= P::arpBase && param < P::clipBase && param != P::ArpOn; }
juce::File bankFolder (bool clips) { return userFolder().getChildFile ("Modules").getChildFile (clips ? "Clip Banks" : "Arpeggio Banks"); }
juce::Result saveBank (const juce::File& f, const Sound& from, bool clips)
{
    auto s = nothing();
    s.patch.name = f.getFileNameWithoutExtension().toStdString();
    for (int i = 0; i < P::Count; ++i) if (ofBank (i, clips)) s.values[size_t (i)] = from.values[size_t (i)];
    if (clips) s.patch.score.clips = from.patch.score.clips; else s.patch.score.patterns = from.patch.score.patterns;
    return savePreset (f, s, true);
}
juce::Result loadBank (const juce::File& f, Processor& p, bool clips, juce::StringArray& missing)
{
    Sound s;
    if (const auto r = open (f, s, missing); r.failed()) return r;
    setBank (p, s, clips);
    return juce::Result::ok();
}
void setBank (Processor& p, const Sound& s, bool clips)
{
    p.beginEdit();
    p.edit ([&] (Patch& q) { if (clips) q.score.clips = s.patch.score.clips; else q.score.patterns = s.patch.score.patterns; });
    for (int i = 0; i < P::Count; ++i) if (ofBank (i, clips)) p.setParam (i, s.values[size_t (i)]);
    p.endEdit();
}
void clearBank (Processor& p, bool clips) { setBank (p, nothing(), clips); }

juce::Result saveRack (const juce::File& f, const Sound& from, int rack)
{
    auto s = nothing();
    s.patch.name = f.getFileNameWithoutExtension().toStdString();
    s.patch.fx.racks[0] = from.patch.fx.racks[size_t (rack)];
    const auto take = [&] (int slot)
    {
        s.patch.fx.slots[size_t (slot)] = from.patch.fx.slots[size_t (slot)];
        for (int i = 0; i < P::FxSlotParams; ++i) s.values[size_t (P::fx (slot, i))] = from.values[size_t (P::fx (slot, i))];
    };
    for (int slot : s.patch.fx.racks[0]) { take (slot); for (auto& lane : from.patch.fx.slots[size_t (slot)].lanes) for (int child : lane) take (child); }
    return savePreset (f, s, true);
}
juce::Result loadRack (const juce::File& f, Processor& p, int rack, juce::StringArray& missing)
{
    Sound s;
    if (const auto r = open (f, s, missing); r.failed()) return r;
    bool full = false;
    p.beginEdit();
    {
        const EffectsHeld held (p);
        const auto old = p.patch().fx.racks[size_t (rack)];
        for (int slot : old) module::removeEffect (p, slot);
        const auto put = [&] (int slot, const module::Place& place)
        {
            auto c = module::copy (s, module::Fx1 + slot);
            c.lines.clear();
            const int to = module::addEffect (p, place, c.effect.type);
            if (to >= 0) module::paste (p, module::Fx1 + to, c, false); else full = true;
            return to;
        };
        for (int slot : s.patch.fx.racks[0])
            if (const int to = put (slot, rack); to >= 0)
                for (int l = 0; l < kLanes; ++l) for (int child : s.patch.fx.slots[size_t (slot)].lanes[size_t (l)]) put (child, { rack, to, l });
    }
    p.endEdit();
    return full ? juce::Result::fail ("A sound holds " + juce::String (kFxSlots) + " effects at most: the last ones of this rack were left out.") : juce::Result::ok();
}
}
