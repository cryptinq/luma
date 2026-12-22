#include "state/Preferences.h"
#include "state/State.h"
#include "state/Factory.h"
#include "state/InstrumentFile.h"
#include "state/SampleFile.h"
#include "state/TableFile.h"
#include "plugin/Processor.h"

namespace houle::state
{
using juce::var;
using Object = juce::DynamicObject;

static var toVar (const Shape& s)
{
    juce::Array<var> p;
    for (auto& q : s.points) { p.add (double (q.x)); p.add (double (q.y)); p.add (double (q.curve)); }
    auto* o = new Object(); var v (o);
    o->setProperty ("points", p);
    if (s.loop >= 0) o->setProperty ("loop", s.loop);
    return v;
}

static float number (const var& v, float lo, float hi, float otherwise)
{
    const double d = v.isVoid() ? double (otherwise) : double (v);
    return std::isfinite (d) ? float (juce::jlimit (double (lo), double (hi), d)) : otherwise;
}

static var toVar (const ParamInfo& p, float norm)
{
    const float real = p.toReal (norm);
    if (p.curve == Curve::Choice) return juce::String (p.choices[size_t (real)]);
    if (p.discrete()) return double (real);
    return juce::Array<var> { double (norm), double (real) };
}
static float toNorm (const ParamInfo& p, const var& v, int version)
{
    if (v.isVoid()) return p.defaultNorm();
    if (version < 2) return p.snap (number (v, 0, 1, p.defaultNorm()));
    if (p.curve == Curve::Choice)
    {
        const auto name = v.toString().toStdString();
        for (size_t i = 0; i < p.choices.size(); ++i) if (p.choices[i] == name) return p.toNorm (float (i));
        return p.defaultNorm();
    }
    if (p.discrete()) return p.toNorm (number (v, p.min, p.max, p.def));
    const auto* a = v.getArray();
    if (! a || a->size() != 2) return p.defaultNorm();
    const float norm = number (a->getReference (0), 0, 1, p.defaultNorm()), real = number (a->getReference (1), p.min, p.max, p.def);
    return std::fabs (p.toReal (norm) - real) <= 1e-4f * std::max (std::fabs (real), 1e-3f * (p.max - p.min)) ? norm : p.toNorm (real);
}

// The parameter as the sound uses it: for an effect, that of its module.
static const ParamInfo* meaning (size_t i, const Patch& p)
{
    return P::isFx (int (i)) ? fxMeaning (int (i), p.fx.slots[size_t (fxSlotOf (int (i)))].type) : &registry()[i];
}

static Shape toShape (const var& v, Shape otherwise)
{
    const auto* a = v["points"].getArray();
    if (! a || a->size() < 6) return otherwise;
    Shape s;
    s.points.clear();
    float x = 0;
    for (int i = 0; i + 2 < a->size() && s.points.size() < 1024; i += 3)
    {
        x = number (a->getReference (i), x, 1, x);
        s.points.push_back ({ x, number (a->getReference (i + 1), 0, 1, 0), number (a->getReference (i + 2), -1, 1, 0) });
    }
    s.points.front().x = 0; s.points.back().x = 1;
    s.loop = juce::jlimit (-1, int (s.points.size()) - 1, int (v.getProperty ("loop", -1)));
    return s;
}

// A path: x, y for each point. A drawn filter: four lists of kind, frequency, Q, gain.
static var toVar (const Path& p)
{
    auto* o = new Object(); var v (o);
    juce::Array<var> a;
    for (auto& q : p.points) { a.add (double (q.x)); a.add (double (q.y)); }
    o->setProperty ("points", a); o->setProperty ("closed", p.closed); o->setProperty ("round", p.round);
    return v;
}
static Path toPath (const var& v)
{
    Path p;
    const auto* a = v["points"].getArray();
    if (! a || a->size() < 4) return p;
    p.points.clear();
    for (int i = 0; i + 1 < a->size() && p.points.size() < 256; i += 2) p.points.push_back ({ number (a->getReference (i), 0, 1, 0.5f), number (a->getReference (i + 1), 0, 1, 0.5f) });
    p.closed = bool (v.getProperty ("closed", true)); p.round = bool (v.getProperty ("round", true));
    return p;
}
static const char* const elementNames[] = { "low", "high", "band", "notch", "bell" };
static_assert (std::size (elementNames) == DrawnElement::Count);
static var toVar (const DrawnFilter& f)
{
    juce::Array<var> all;
    for (auto& s : f.states)
    {
        juce::Array<var> a;
        for (auto& e : s) { a.add (elementNames[e.kind]); a.add (double (e.hz)); a.add (double (e.q)); a.add (double (e.gain)); }
        all.add (a);
    }
    return all;
}
static std::shared_ptr<const DrawnFilter> toDrawn (const var& v)
{
    const auto* a = v.getArray();
    if (! a) return DrawnFilter::usual();
    std::array<std::vector<DrawnElement>, DrawnFilter::corners> states;
    for (int s = 0; s < a->size() && s < DrawnFilter::corners; ++s)
        if (const auto* e = a->getReference (s).getArray())
            for (int i = 0; i + 3 < e->size() && states[size_t (s)].size() < size_t (DrawnFilter::most); i += 4)
                for (int k = 0; k < DrawnElement::Count; ++k)
                    if (e->getReference (i).toString() == elementNames[k]) states[size_t (s)].push_back ({ k, number (e->getReference (i + 1), 20, 20000, 1000), number (e->getReference (i + 2), 0.2f, 24, 0.707f), number (e->getReference (i + 3), -24, 24, 0) });
    return DrawnFilter::make (std::move (states));
}

static void chunk (juce::OutputStream& s, const char* tag, const void* data, size_t size)
{
    s.write (tag, 4);
    s.writeInt (int (size));
    s.write (data, size);
}

// JUCE counts in an int without looking: a damaged number with too many digits is refused before it gets there.
juce::var fromJson (const juce::String& text)
{
    bool quoted = false;
    int digits = 0, most = 18;
    juce::juce_wchar before = 0;
    for (auto t = text.getCharPointer(); ! t.isEmpty();)
    {
        const auto c = t.getAndAdvance();
        if (quoted) { if (c == '\\' && ! t.isEmpty()) ++t; else if (c == '"') quoted = false; continue; }
        if (c == '"') quoted = true;
        if (c >= '0' && c <= '9')
        {
            if (++digits == 1) most = before == '.' ? 1 << 30 : before == 'e' ? 6 : 18;
            if (digits > most) return {};
        }
        else { digits = 0; if (! ((c == '+' || c == '-') && before == 'e')) before = c == 'E' ? 'e' : c; continue; }
        before = c;
    }
    return juce::JSON::parse (text);
}

juce::String shapeToText (const Shape& s) { return juce::JSON::toString (toVar (s), true, 9); }
bool textToShape (const juce::String& t, Shape& s)
{
    const auto v = fromJson (t);
    if (! v["points"].isArray()) return false;
    s = toShape (v, s);
    return true;
}
juce::File userFolder()
{
    if (const auto d = juce::SystemStats::getEnvironmentVariable ("HOULE_USER_DIR", {}); d.isNotEmpty()) return juce::File (d);
    if (const auto p = preferences(); p.content.isNotEmpty()) return juce::File (p.content);
    return usualFolder();
}
juce::File usualFolder()
{
#if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (HOULE_NAME);
#elif JUCE_LINUX || JUCE_BSD
    const auto data = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    return (data.isNotEmpty() ? juce::File (data) : juce::File ("~/.local/share")).getChildFile (juce::String (HOULE_NAME).toLowerCase());
#else
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (HOULE_NAME);
#endif
}

static juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
bool readAbout (const void* data, size_t size, juce::String& name, About& a)
{
    const auto v = fromJson (juce::String::fromUTF8 (static_cast<const char*> (data), int (size)));
    if (! v.isObject()) return false;
    name = v["name"].toString().substring (0, 200);
    const auto text = [&] (const char* k, int most) { return v[k].toString().substring (0, most).toStdString(); };
    a.category = text ("category", 100); a.author = text ("author", 200); a.notes = text ("notes", 5000);
    a.tags.clear();
    if (const auto* tags = v["tags"].getArray()) for (auto& t : *tags) if (a.tags.size() < 50 && t.toString().trim().isNotEmpty()) a.tags.push_back (t.toString().trim().substring (0, 60).toStdString());
    return true;
}
static juce::String writeAbout (const Patch& p)
{
    auto* o = new Object(); var v (o);
    o->setProperty ("name", utf8 (p.name)); o->setProperty ("category", utf8 (p.about.category)); o->setProperty ("author", utf8 (p.about.author)); o->setProperty ("notes", utf8 (p.about.notes));
    juce::Array<var> tags;
    for (auto& t : p.about.tags) tags.add (utf8 (t));
    o->setProperty ("tags", tags);
    return juce::JSON::toString (v, true);
}

// The file of the user's folder that holds exactly this, as a path from there; nothing when there is none.
template <class Same> static juce::String fileOf (const juce::String& folder, const juce::String& name, const Same& same)
{
    for (auto& f : userFolder().getChildFile (folder).findChildFiles (juce::File::findFiles, true))
        if (f.getFileNameWithoutExtension() == name && same (f)) return f.getRelativePathFrom (userFolder()).replaceCharacter ('\\', '/');
    return {};
}
static juce::File fileAt (const juce::String& path) // never outside the folder, whatever a preset says
{
    if (path.isEmpty() || juce::File::isAbsolutePath (path)) return {};
    const auto f = userFolder().getChildFile (path);
    return f.isAChildOf (userFolder()) && f.existsAsFile() ? f : juce::File();
}

static bool same (const Sample& a, const Sample& b)
{
    if (a.length() != b.length() || a.rate() != b.rate()) return false;
    for (int c = 0; c < 2; ++c) if (! std::equal (a.channel (c), a.channel (c) + a.length(), b.channel (c))) return false;
    return true;
}
static juce::String fileOfSample (const char* folder, const Sample& s)
{
    return fileOf (folder, utf8 (s.name()), [&] (const juce::File& f) { juce::String error; const auto t = loadSample (f, error); return t && same (*t, s); });
}
static void sampleChunk (juce::OutputStream& s, const char* tag, int slot, const Sample& x) // slot: -1 when it says nothing
{
    juce::MemoryBlock flac;
    if (! encodeSample (x, flac)) return;
    juce::MemoryOutputStream w;
    if (slot >= 0) w.writeInt (slot);
    w.writeString (utf8 (x.name()));
    w.write (flac.getData(), flac.getSize());
    chunk (s, tag, w.getData(), w.getDataSize());
}

static var toVar (const Clip& c)
{
    auto* o = new Object(); var v (o);
    if (! c.name.empty()) o->setProperty ("name", juce::String::fromUTF8 (c.name.c_str()));
    o->setProperty ("length", c.length); o->setProperty ("start", c.start); o->setProperty ("loopStart", c.loopStart); o->setProperty ("loopEnd", c.loopEnd);
    juce::Array<var> notes, lanes;
    for (auto& n : c.notes) { notes.add (n.start); notes.add (n.length); notes.add (n.key); notes.add (n.velocity); }
    o->setProperty ("notes", notes);
    for (auto& l : c.lanes)
    {
        auto* q = new Object(); var w (q);
        q->setProperty ("target", l.target < 0 ? "expression" + juce::String (-l.target) : juce::String (registry()[size_t (l.target)].id));
        juce::Array<var> points;
        for (auto& x : l.points) { points.add (x.time); points.add (x.value); points.add (x.step ? 1 : 0); }
        q->setProperty ("points", points);
        lanes.add (w);
    }
    if (! lanes.isEmpty()) o->setProperty ("lanes", lanes);
    return v;
}
static Clip toClip (const var& v)
{
    Clip c;
    const auto number = [] (const var& x, float otherwise) { return x.isDouble() || x.isInt() || x.isInt64() ? float (double (x)) : otherwise; };
    c.name = v["name"].toString().substring (0, 40).toStdString();
    c.length = number (v["length"], 4); c.start = number (v["start"], 0); c.loopStart = number (v["loopStart"], 0); c.loopEnd = number (v["loopEnd"], c.length);
    if (const auto* a = v["notes"].getArray())
        for (int i = 0; i + 3 < a->size() && i < 4 * kMaxNotes; i += 4)
            c.notes.push_back ({ number ((*a)[i], 0), number ((*a)[i + 1], 0.25f), number ((*a)[i + 3], 0.8f), juce::jlimit (0, 127, int (number ((*a)[i + 2], 60))) });
    if (const auto* a = v["lanes"].getArray())
        for (auto& w : *a)
        {
            Lane l;
            const auto target = w["target"].toString();
            if (target.startsWith ("expression")) l.target = -juce::jlimit (1, kNumExpressions, target.getTrailingIntValue());
            else if ((l.target = findParam (target.toStdString())) < 0) continue; // of a later version
            if (const auto* q = w["points"].getArray())
                for (int i = 0; i + 2 < q->size() && i < 3 * kMaxLanePoints; i += 3) l.points.push_back ({ number ((*q)[i], 0), number ((*q)[i + 1], 0), number ((*q)[i + 2], 0) > 0.5f });
            c.lanes.push_back (std::move (l));
        }
    c.tidy();
    return c;
}
static var toVar (const ArpPattern& p)
{
    auto* o = new Object(); var v (o);
    if (! p.name.empty()) o->setProperty ("name", juce::String::fromUTF8 (p.name.c_str()));
    juce::Array<var> steps;
    for (auto& s : p.steps) for (const float x : { float (s.note), float (s.octave), s.velocity, s.length, s.chance, s.tie ? 1.0f : 0.0f, s.slide, s.expression }) steps.add (x);
    o->setProperty ("steps", steps);
    return v;
}
static ArpPattern toPattern (const var& v)
{
    ArpPattern p;
    p.steps.clear();
    p.name = v["name"].toString().substring (0, 40).toStdString();
    if (const auto* a = v["steps"].getArray())
        for (int i = 0; i + 7 < a->size() && i < 8 * kMaxArpSteps; i += 8)
        {
            float x[8];
            for (int k = 0; k < 8; ++k) { x[k] = float (double ((*a)[i + k])); if (! std::isfinite (x[k])) x[k] = 0; }
            p.steps.push_back ({ int (juce::jlimit (-1.0f, 16.0f, x[0])), int (juce::jlimit (-4.0f, 4.0f, x[1])), x[2], x[3], x[4], x[5] > 0.5f, x[6], x[7] });
        }
    p.tidy();
    return p;
}

void write (const Sound& sound, const Extras& extras, juce::MemoryBlock& out)
{
    const auto& r = registry();
    const auto& p = sound.patch;
    auto* root = new Object(); var rootVar (root);
    auto* values = new Object(); var valuesVar (values);
    for (size_t i = 0; i < r.size(); ++i) if (const auto* m = meaning (i, p)) values->setProperty (juce::Identifier (r[i].id), toVar (*m, sound.values[i]));
    root->setProperty ("version", formatVersion);
    root->setProperty ("name", juce::String::fromUTF8 (p.name.c_str()));
    root->setProperty ("params", valuesVar);
    root->setProperty ("editorWidth", extras.editorWidth);
    juce::Array<var> midi;
    for (int i = 0; i < 128; ++i)
        if (const int c = extras.controllers[size_t (i)]; c >= 0) midi.add (juce::Array<var> { i, juce::String (r[size_t (c)].id) });
    root->setProperty ("midi", midi);
    juce::Array<var> locks;
    for (auto& l : extras.locks) locks.add (l);
    root->setProperty ("locks", locks);

    juce::Array<var> routes, lfos, macros;
    const auto straight = Route::straight();
    for (size_t i = 0; i < p.routes.size(); ++i)
    {
        const auto& m = p.routes[i];
        if (! m.used()) continue;
        auto* o = new Object(); var v (o);
        o->setProperty ("line", int (i));
        o->setProperty ("source", sourceInfo (m.source).id);
        o->setProperty ("dest", juce::String (r[size_t (m.dest)].id));
        if (m.aux != Source::None) o->setProperty ("aux", sourceInfo (m.aux).id);
        o->setProperty ("on", m.on); o->setProperty ("bipolar", m.bipolar); o->setProperty ("invert", m.invert);
        if (! (m.curve == straight)) o->setProperty ("curve", toVar (m.curve));
        if (! (m.auxCurve == straight)) o->setProperty ("auxCurve", toVar (m.auxCurve));
        routes.add (v);
    }
    for (auto& l : p.lfos) lfos.add (toVar (l));
    juce::Array<var> paths, drawn;
    for (size_t i = 0; i < p.paths.size(); ++i) if (! (p.paths[i] == Path())) { auto v = toVar (p.paths[i]); v.getDynamicObject()->setProperty ("lfo", int (i)); paths.add (v); }
    for (auto& d : p.drawn) drawn.add (! d || *d == *DrawnFilter::usual() ? var() : toVar (*d));
    root->setProperty ("paths", paths); root->setProperty ("drawnFilters", drawn);
    for (auto& m : p.macroNames) macros.add (juce::String::fromUTF8 (m.c_str()));
    root->setProperty ("routes", routes); root->setProperty ("lfos", lfos); root->setProperty ("macros", macros);
    root->setProperty ("velocityCurve", toVar (p.velocity)); root->setProperty ("noteCurve", toVar (p.note));

    juce::Array<var> remaps;
    for (size_t i = 0; i < p.remaps.size(); ++i)
        if (! (p.remaps[i] == straight)) { auto v = toVar (p.remaps[i]); v.getDynamicObject()->setProperty ("slot", int (i)); remaps.add (v); }
    root->setProperty ("remaps", remaps);
    juce::Array<var> racks, modules;
    std::vector<int> impulses;           // slots whose response goes in the file
    for (auto& rack : p.fx.racks) { juce::Array<var> a; for (int s : rack) a.add (s + 1); racks.add (a); }
    for (size_t i = 0; i < p.fx.slots.size(); ++i)
        if (const auto& m = p.fx.slots[i]; m.type >= 0)
        {
            auto* o = new Object(); var v (o);
            o->setProperty ("slot", int (i) + 1);
            o->setProperty ("type", fxTypes()[size_t (m.type)].id);
            if (! (m.curves == FxPatch::Slot().curves)) o->setProperty ("curves", juce::Array<var> { toVar (m.curves[0]), toVar (m.curves[1]) });
            if (m.type == FxKind::Filter && m.drawn && ! (*m.drawn == *DrawnFilter::usual())) o->setProperty ("drawn", toVar (*m.drawn));
            if (m.type == FxKind::Convolution && m.impulse)
            {
                int room = -1;
                for (int k = 0; k < int (Sample::roomNames().size()); ++k) if (m.impulse->name() == Sample::roomNames()[size_t (k)] && (m.impulse == Sample::room (k) || same (*m.impulse, *Sample::room (k)))) room = k;
                const auto file = room >= 0 || extras.embed ? juce::String() : fileOfSample ("Impulses", *m.impulse);
                if (room >= 0) o->setProperty ("impulse", Sample::roomNames()[size_t (room)]);
                else if (file.isNotEmpty()) o->setProperty ("impulseFile", file);
                else impulses.push_back (int (i));
            }
            if (fxLanes (m.type) > 0)
            {
                juce::Array<var> lanes;
                for (int l = 0; l < fxLanes (m.type); ++l) { juce::Array<var> a; for (int s : m.lanes[size_t (l)]) a.add (s + 1); lanes.add (a); }
                o->setProperty ("lanes", lanes);
            }
            modules.add (v);
        }
    root->setProperty ("racks", racks); root->setProperty ("effects", modules);
    bool computed = false;
    for (size_t k = 0; k < Sample::noiseNames().size() && p.noise; ++k) if (p.noise->name() == Sample::noiseNames()[k]) computed = p.noise == Sample::noise (int (k)) || same (*p.noise, *Sample::noise (int (k)));
    if (computed) root->setProperty ("noise", juce::String (p.noise->name()));
    juce::String noiseFile;
    if (! computed && ! extras.embed && p.noise)
        noiseFile = fileOfSample ("Noises", *p.noise);
    if (noiseFile.isNotEmpty()) root->setProperty ("noiseFile", noiseFile);
    // Those that come with Houle are only named.
    std::array<bool, P::numOscs> named {};
    juce::Array<var> tables;
    for (size_t i = 0; i < p.tables.size(); ++i)
    {
        const auto& t = p.tables[i];
        if (! t || t == Wavetable::basicShapes()) continue;
        const bool ours = factory::isFactory (t);
        const auto file = ours || extras.embed ? juce::String() : fileOf ("Wavetables", utf8 (t->name()), [&] (const juce::File& f) { const auto l = loadTable (f); return l.table && l.table->source() == t->source(); });
        if (! ours && file.isEmpty()) continue;
        named[i] = true;
        auto* o = new Object(); var v (o);
        o->setProperty ("osc", int (i));
        if (ours) o->setProperty ("factory", utf8 (t->name())); else o->setProperty ("file", file);
        tables.add (v);
    }
    root->setProperty ("tables", tables);
    // The recordings of the oscillators. An instrument that is large is only named.
    std::array<bool, P::numOscs> carried {}, whole {};
    juce::Array<var> recordings;
    for (size_t i = 0; i < p.recordings.size(); ++i)
    {
        const auto& x = p.recordings[i];
        if (! x.sample && ! x.instrument) continue;
        auto* o = new Object(); var v (o);
        o->setProperty ("osc", int (i));
        if (x.sample)
        {
            const auto file = extras.embed ? juce::String() : fileOfSample ("Samples", *x.sample);
            if (file.isNotEmpty()) o->setProperty ("file", file); else carried[i] = true;
            juce::Array<var> slices; for (float s : x.slices) slices.add (double (s));
            if (! slices.isEmpty()) o->setProperty ("slices", slices);
        }
        if (x.instrument)
        {
            whole[i] = ! x.instrument->zones.empty() && (x.instrument->file.empty() || (extras.embed && x.instrument->missing == 0 && (extras.complete || x.instrument->memory() <= largestEmbedded)));
            o->setProperty ("instrumentName", utf8 (x.instrument->name));
            if (! x.instrument->file.empty()) o->setProperty ("instrument", utf8 (x.instrument->file));
            if (! x.instrument->folder.empty()) o->setProperty ("instrumentFolder", utf8 (x.instrument->folder));
        }
        recordings.add (v);
    }
    root->setProperty ("recordings", recordings);
    // Notes and points as plain lists of numbers: a clip may hold thousands.
    juce::Array<var> clips, patterns;
    for (size_t i = 0; i < p.score.clips.size(); ++i)
        if (const auto& c = p.score.clips[i]; c && ! (*c == *Score::blankClip())) { auto v = toVar (*c); v.getDynamicObject()->setProperty ("slot", int (i) + 1); clips.add (v); }
    for (size_t i = 0; i < p.score.patterns.size(); ++i)
        if (const auto& c = p.score.patterns[i]; c && ! (*c == *Score::plainPattern())) { auto v = toVar (*c); v.getDynamicObject()->setProperty ("slot", int (i) + 1); patterns.add (v); }
    root->setProperty ("clips", clips); root->setProperty ("arpeggios", patterns);
    if (p.tuning)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", utf8 (p.tuning->name)); o->setProperty ("scale", utf8 (p.tuning->scale)); o->setProperty ("keys", utf8 (p.tuning->keys));
        root->setProperty ("tuning", o);
    }
    if (p.previewClip >= 0) root->setProperty ("previewClip", p.previewClip + 1);

    const auto json = juce::JSON::toString (rootVar, true, 17);
    juce::MemoryOutputStream s (out, false);
    s.write ("HOUL", 4);
    s.writeInt (formatVersion);
    const auto about = writeAbout (p);
    chunk (s, "META", about.toRawUTF8(), about.getNumBytesAsUTF8());
    chunk (s, "JSON", json.toRawUTF8(), json.getNumBytesAsUTF8());
    for (size_t i = 0; i < p.tables.size(); ++i)
        if (p.tables[i] && p.tables[i] != Wavetable::basicShapes() && ! named[i])
        {
            juce::MemoryOutputStream w;
            w.writeInt (int (i));
            w.writeString (juce::String::fromUTF8 (p.tables[i]->name().c_str()));
            const auto images = p.tables[i]->source();
            w.writeInt (int (images.size()));
            for (float x : images) w.writeFloat (x);
            chunk (s, "WAVT", w.getData(), w.getDataSize());
        }
    for (size_t i = 0; i < p.recordings.size(); ++i)
    {
        if (carried[i]) sampleChunk (s, "SAMP", int (i), *p.recordings[i].sample);
        juce::MemoryBlock all;
        if (whole[i] && encodeInstrument (*p.recordings[i].instrument, all)) { juce::MemoryOutputStream w; w.writeInt (int (i)); w.write (all.getData(), all.getSize()); chunk (s, "INST", w.getData(), w.getDataSize()); }
    }
    if (p.noise && ! computed && noiseFile.isEmpty()) sampleChunk (s, "NOIS", -1, *p.noise);
    for (int i : impulses) sampleChunk (s, "IMPU", i, *p.fx.slots[size_t (i)].impulse);
}

bool read (const void* data, int size, Sound& sound, Extras& extras)
{
    if (data == nullptr || size < 8 || std::memcmp (data, "HOUL", 4) != 0) return false;
    juce::MemoryInputStream s (data, size_t (size), false);
    s.skipNextBytes (8);
    var root;
    Sound out;
    std::array<std::shared_ptr<const Sample>, kFxSlots> impulses;
    juce::StringArray missing;
    while (s.getNumBytesRemaining() > 0)
    {
        if (s.getNumBytesRemaining() < 8) return false;
        char tag[4];
        s.read (tag, 4);
        const int n = s.readInt();
        if (n < 0 || n > s.getNumBytesRemaining()) return false; // cut short
        const char* bytes = static_cast<const char*> (data) + s.getPosition();
        if (std::memcmp (tag, "META", 4) == 0) { juce::String unused; readAbout (bytes, size_t (n), unused, out.patch.about); }
        if (std::memcmp (tag, "JSON", 4) == 0) root = fromJson (juce::String::fromUTF8 (bytes, n));
        if (std::memcmp (tag, "WAVT", 4) == 0)
        {
            juce::MemoryInputStream w (bytes, size_t (n), false);
            const int index = w.readInt();
            const auto name = w.readString();
            const int count = w.readInt();
            if (count <= 0 || count > kMaxFrames * kFrameSize || int64_t (count) * 4 > w.getNumBytesRemaining()) return false;
            std::vector<float> x;
            x.reserve (size_t (count));
            for (int i = 0; i < count; ++i) x.push_back (w.readFloat());
            if (index >= 0 && index < int (out.patch.tables.size())) out.patch.tables[size_t (index)] = Wavetable::create (name.toStdString(), std::move (x));
        }
        if (std::memcmp (tag, "NOIS", 4) == 0)
        {
            juce::MemoryInputStream w (bytes, size_t (n), false);
            const auto name = w.readString();
            const auto at = size_t (w.getPosition());
            if (auto noise = decodeSample (bytes + at, size_t (n) - at, name)) out.patch.noise = std::move (noise);
            else return false;
        }
        if (std::memcmp (tag, "SAMP", 4) == 0)
        {
            juce::MemoryInputStream w (bytes, size_t (n), false);
            const int o = w.readInt();
            const auto name = w.readString();
            const auto at = size_t (w.getPosition());
            auto x = decodeSample (bytes + at, size_t (n) - at, name);
            if (! x) return false;
            if (o >= 0 && o < P::numOscs) out.patch.recordings[size_t (o)].sample = std::move (x);
        }
        if (std::memcmp (tag, "INST", 4) == 0 && n > 4)
        {
            juce::MemoryInputStream w (bytes, size_t (n), false);
            const int o = w.readInt();
            auto x = decodeInstrument (bytes + 4, size_t (n) - 4);
            if (! x) return false;
            if (o >= 0 && o < P::numOscs) out.patch.recordings[size_t (o)].instrument = std::move (x);
        }
        if (std::memcmp (tag, "IMPU", 4) == 0)
        {
            juce::MemoryInputStream w (bytes, size_t (n), false);
            const int slot = w.readInt();
            const auto name = w.readString();
            const auto at = size_t (w.getPosition());
            auto x = decodeSample (bytes + at, size_t (n) - at, name);
            if (! x) return false;
            if (slot >= 0 && slot < kFxSlots) impulses[size_t (slot)] = std::move (x);
        }
        s.skipNextBytes (n);
    }
    auto* values = root["params"].getDynamicObject();
    if (! values) return false;
    const int version = int (root.getProperty ("version", 1)); // a newer one is read as well as it can be
    auto& p = out.patch;
    if (const auto* a = root["effects"].getArray()) // before the values, which depend on them
        for (auto& v : *a)
            if (const int slot = int (v.getProperty ("slot", 0)) - 1; slot >= 0 && slot < kFxSlots)
            {
                auto& m = p.fx.slots[size_t (slot)];
                m.type = findFxType (v["type"].toString().toStdString()); // -1 when it comes from a later version
                if (const auto* curves = v["curves"].getArray()) for (int c = 0; c < std::min (2, curves->size()); ++c) m.curves[size_t (c)] = toShape (curves->getReference (c), FxPatch::Slot::line());
                if (v["drawn"].isArray()) m.drawn = toDrawn (v["drawn"]);
                if (impulses[size_t (slot)]) m.impulse = impulses[size_t (slot)];
                if (const auto room = v["impulse"].toString(); room.isNotEmpty())
                {
                    bool known = false;
                    for (int k = 0; k < int (Sample::roomNames().size()); ++k) if (room == Sample::roomNames()[size_t (k)]) { m.impulse = Sample::room (k); known = true; }
                    if (! known) missing.add ("the impulse response " + room + notInThisVersion);
                }
                if (const auto file = v["impulseFile"].toString(); file.isNotEmpty())
                {
                    juce::String error;
                    if (auto x = loadSample (fileAt (file), error)) m.impulse = x; else missing.add ("the impulse response " + file);
                }
            }
    std::array<bool, kFxSlots> placed {};
    const auto fill = [&] (const var& from, std::vector<int>& to, bool lane)
    {
        if (const auto* list = from.getArray())
            for (auto& v : *list)
                if (const int slot = int (v) - 1; slot >= 0 && slot < kFxSlots && ! placed[size_t (slot)])
                    if (const int type = p.fx.slots[size_t (slot)].type; type >= 0 && ! (lane && fxLanes (type) > 0)) { placed[size_t (slot)] = true; to.push_back (slot); }
    };
    if (const auto* a = root["racks"].getArray())
        for (int r = 0; r < a->size() && r < kRacks; ++r)
            fill (a->getReference (r), p.fx.racks[size_t (r)], false);
    // Then the lanes of the splitters that are in a rack: a lane holds no splitter.
    if (const auto* a = root["effects"].getArray())
        for (auto& v : *a)
            if (const int slot = int (v.getProperty ("slot", 0)) - 1; slot >= 0 && slot < kFxSlots && placed[size_t (slot)])
                if (const auto* lanes = v["lanes"].getArray())
                    for (int l = 0; l < lanes->size() && l < fxLanes (p.fx.slots[size_t (slot)].type); ++l) fill (lanes->getReference (l), p.fx.slots[size_t (slot)].lanes[size_t (l)], true);
    for (size_t i = 0; i < placed.size(); ++i) if (! placed[i]) p.fx.slots[i] = {};
    const auto& all = registry();
    for (size_t i = 0; i < all.size(); ++i) { const auto* m = meaning (i, p); out.values.push_back (toNorm (m ? *m : all[i], values->getProperty (juce::Identifier (all[i].id)), version)); }

    p.name = root["name"].toString().toStdString();
    if (const auto* a = root["routes"].getArray())
        for (auto& v : *a)
        {
            const int line = int (v.getProperty ("line", -1)), dest = findParam (v["dest"].toString().toStdString()), source = findSource (v["source"].toString().toStdString());
            if (line < 0 || line >= P::numRoutes || dest < 0 || source == 0) continue;
            if (P::isFx (dest) && p.fx.slots[size_t (fxSlotOf (dest))].type < 0) continue; // for a module this version does not know
            auto& m = p.routes[size_t (line)];
            m.source = source; m.dest = dest; m.aux = findSource (v["aux"].toString().toStdString());
            m.on = bool (v.getProperty ("on", true)); m.bipolar = bool (v.getProperty ("bipolar", false)); m.invert = bool (v.getProperty ("invert", false));
            m.curve = toShape (v["curve"], Route::straight()); m.auxCurve = toShape (v["auxCurve"], Route::straight());
        }
    if (const auto* a = root["lfos"].getArray())
        for (int i = 0; i < a->size() && i < kNumLfos; ++i) p.lfos[size_t (i)] = toShape (a->getReference (i), Shape());
    if (const auto* a = root["paths"].getArray())
        for (auto& v : *a) if (const int l = int (v.getProperty ("lfo", -1)); l >= 0 && l < kNumLfos) p.paths[size_t (l)] = toPath (v);
    if (const auto* a = root["clips"].getArray())
        for (auto& v : *a) if (const int slot = int (v.getProperty ("slot", 0)) - 1; slot >= 0 && slot < kNumClips) p.score.clips[size_t (slot)] = std::make_shared<const Clip> (toClip (v));
    if (const auto* a = root["arpeggios"].getArray())
        for (auto& v : *a) if (const int slot = int (v.getProperty ("slot", 0)) - 1; slot >= 0 && slot < kNumArps) p.score.patterns[size_t (slot)] = std::make_shared<const ArpPattern> (toPattern (v));
    if (const auto& t = root["tuning"]; t.isObject())
    {
        std::string why; // it was read once already: only a damaged project has something to say, and it plays without
        p.tuning = Tuning::make (t["name"].toString().substring (0, 200).toStdString(), t["scale"].toString().toStdString(), t["keys"].toString().toStdString(), why);
    }
    p.previewClip = juce::jlimit (-1, kNumClips - 1, int (root.getProperty ("previewClip", 0)) - 1);
    if (const auto* a = root["drawnFilters"].getArray())
        for (int i = 0; i < a->size() && i < P::numFilters; ++i) p.drawn[size_t (i)] = toDrawn (a->getReference (i));
    if (const auto* a = root["macros"].getArray())
        for (int i = 0; i < a->size() && i < kNumMacros; ++i) p.macroNames[size_t (i)] = a->getReference (i).toString().substring (0, 40).toStdString();
    if (const auto* a = root["remaps"].getArray())
        for (auto& v : *a)
            if (const int slot = int (v.getProperty ("slot", -1)); slot >= 0 && slot < int (p.remaps.size())) p.remaps[size_t (slot)] = toShape (v, Route::straight());
    for (size_t k = 0; k < Sample::noiseNames().size(); ++k) if (root["noise"].toString() == juce::String (Sample::noiseNames()[k])) p.noise = Sample::noise (int (k));
    if (const auto file = root["noiseFile"].toString(); file.isNotEmpty())
    {
        juce::String error;
        if (auto s = loadSample (fileAt (file), error)) p.noise = s; else missing.add ("the noise " + file);
    }
    if (const auto* a = root["tables"].getArray())
        for (auto& v : *a)
        {
            const int o = int (v.getProperty ("osc", -1));
            if (o < 0 || o >= P::numOscs) continue;
            const auto ours = v["factory"].toString(), file = v["file"].toString();
            auto t = ours.isNotEmpty() ? factory::table (ours.toStdString()) : loadTable (fileAt (file)).table;
            if (t) p.tables[size_t (o)] = std::move (t); else missing.add ("the wavetable " + (ours.isNotEmpty() ? ours + notInThisVersion : file));
        }
    if (const auto* a = root["recordings"].getArray())
        for (auto& v : *a)
        {
            const int o = int (v.getProperty ("osc", -1));
            if (o < 0 || o >= P::numOscs) continue;
            auto& x = p.recordings[size_t (o)];
            if (const auto file = v["file"].toString(); file.isNotEmpty())
            {
                juce::String error;
                if (auto t = loadSample (fileAt (file), error, longestSample)) x.sample = t; else missing.add ("the recording " + file);
            }
            float last = 0;
            if (const auto* s = v["slices"].getArray(); s && x.sample) for (auto& q : *s) if (x.slices.size() < 128) x.slices.push_back (last = number (q, last, 1, last));
            if (! x.slices.empty()) x.slices[0] = 0;
            if (const auto place = v["instrument"].toString(); place.isNotEmpty() && ! x.instrument)
            {
                const auto f = findInstrument (place);
                const auto folder = v["instrumentFolder"].toString();
                auto t = loadInstrument (f, findFolder (folder));
                if (! t.missing.isEmpty()) missing.add (juce::String (t.missing.size()) + " recordings of " + f.getFileName());
                else if (! t.instrument) missing.add ("the instrument " + place);
                if (t.instrument) x.instrument = t.instrument;
                else
                {
                    // Remembered, so that it can be looked for elsewhere and is not lost when the project is saved again.
                    auto lost = std::make_shared<Instrument>();
                    lost->name = v["instrumentName"].toString().substring (0, 200).toStdString(); lost->file = place.toStdString(); lost->folder = folder.toStdString();
                    x.instrument = std::move (lost);
                }
            }
        }
    p.velocity = toShape (root["velocityCurve"], Route::straight());
    p.note = toShape (root["noteCurve"], Route::straight());
    extras = Extras();
    extras.missing = missing;
    if (const auto* a = root["locks"].getArray()) for (auto& v : *a) extras.locks.add (v.toString());
    extras.editorWidth = juce::jlimit (0, 10000, int (root.getProperty ("editorWidth", 0)));
    if (const auto* a = root["midi"].getArray())
        for (auto& v : *a)
            if (const int cc = int (v[0]); cc >= 0 && cc < 128) extras.controllers[size_t (cc)] = findParam (v[1].toString().toStdString());
    sound = std::move (out);
    return true;
}
}
