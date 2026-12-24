#include "AudioThread.h"
#include "Helpers.h"
#include "ui/Ui.h"
#include "ui/Browser.h"
#include "UserFolder.h"
#include "plugin/Mix.h"
#include "state/Audition.h"
#include "state/Factory.h"
#include "state/Library.h"
#include "state/ModuleFile.h"
#include "state/SampleFile.h"
#include "state/State.h"
#include "state/TableFile.h"
#include "ui/Editor.h"
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include "ui/Curves.h"
using namespace luma;

namespace luma { template <class T> struct SlotProbe { static void announce (Slot<T>& s, const T* p) { s.inUse = p; } }; }
TEST_CASE ("What the audio thread announces too late is not read", "[quick]")
{
    // It had looked, then something else was published: it announces what is gone already, and will look again.
    Slot<int> s; auto first = std::make_shared<const int> (1), second = std::make_shared<const int> (2);
    s.publish (first); s.adopt(); CHECK (s.used() == first);
    s.publish (second); const int* gone = second.get(); std::weak_ptr<const int> there = second; second.reset();
    s.publish (std::make_shared<const int> (3)); CHECK (there.expired());
    SlotProbe<int>::announce (s, gone); CHECK (s.used() == nullptr);
    CHECK (*s.adopt() == 3); CHECK (*s.used() == 3);
}

namespace
{
struct Home // a folder of Luma's own, gone with the test
{
    juce::File at = juce::File::createTempFile ("luma");
    UserFolder user { at };
    Home() { at.createDirectory(); }
    ~Home() { at.deleteRecursively(); }
};
Sound plain (const char* name = "Plain")
{
    Sound s;
    for (auto& p : registry()) s.values.push_back (p.defaultNorm());
    s.patch.name = name;
    return s;
}
std::shared_ptr<const Wavetable> tableOf (const char* name, float a)
{
    std::vector<float> f (size_t (kFrameSize) * 3);
    for (size_t i = 0; i < f.size(); ++i) f[i] = float (std::sin (2 * kPi * double (i) / kFrameSize)) * 0.5f + a * float (std::sin (6 * kPi * double (i) / kFrameSize));
    return Wavetable::create (name, f);
}
Sound& put (Sound& s, int param, float real) { s.values[size_t (param)] = registry()[size_t (param)].toNorm (real); return s; }
Sound& link (Sound& s, int line, int source, int dest, float amount, int aux = 0)
{
    auto& r = s.patch.routes[size_t (line)];
    r = Route(); r.source = source; r.dest = dest; r.aux = aux;
    return put (s, P::matrix (line), amount);
}
template <class Done> bool wait (Editor& e, Done&& done)
{
    for (int i = 0; i < 2000; ++i) { e.frame(); if (done()) return true; std::this_thread::sleep_for (std::chrono::milliseconds (10)); }
    return false;
}
}

TEST_CASE ("factory_presets")
{
    const auto mistakes = factory::mistakes();
    for (auto& m : mistakes) UNSCOPED_INFO (m);
    CHECK (mistakes.empty());
    const auto& all = factory::presets();
    CHECK (all.size() >= 80);
    std::set<std::string> names;
    std::map<std::string, int> kinds;
    for (auto& p : all) { names.insert (p.name); ++kinds[p.category]; CHECK (p.tags.size() >= 2); }
    CHECK (names.size() == all.size());
    CHECK (kinds.size() == 8);

    std::atomic<size_t> next { 0 };
    std::mutex lock;
    std::vector<std::string> wrong;
    const auto work = [&]
    {
        for (size_t i; (i = next++) < all.size();)
        {
            std::string detail;
            const auto f = audition::faults (factory::preset (i), detail);
            const std::lock_guard l (lock);
            for (auto& x : f) wrong.push_back (all[i].name + ": " + x);
        }
    };
    std::vector<std::thread> threads;
    for (unsigned t = 1; t < std::clamp (std::thread::hardware_concurrency(), 1u, 4u); ++t) threads.emplace_back (work);
    work();
    for (auto& t : threads) t.join();
    for (auto& w : wrong) UNSCOPED_INFO (w);
    measure ("factory_presets", double (wrong.size() + mistakes.size()), "<=", 0, "to correct");
}

TEST_CASE ("The wavetables that come with Luma", "[quick]")
{
    const auto& all = factory::tables();
    CHECK (all.size() >= 40);
    std::set<std::string> names;
    std::vector<std::vector<float>> seen;
    for (auto& i : all)
    {
        CAPTURE (i.name);
        const auto t = factory::table (i.name);
        REQUIRE (t);
        CHECK (names.insert (i.name).second);
        CHECK (t == factory::table (i.name)); CHECK (factory::isFactory (t));
        const auto s = t->source();
        float top = 0;
        for (int f = 0; f < t->frames(); ++f)
        {
            double sum = 0, loud = 0;
            for (int k = 0; k < kFrameSize; ++k) { const float x = s[size_t (f * kFrameSize + k)]; REQUIRE (std::isfinite (x)); sum += x; loud += x * x; top = std::max (top, std::fabs (x)); }
            CHECK (std::fabs (sum / kFrameSize) < 0.02);
            CHECK (loud / kFrameSize > 1e-4);
        }
        CHECK (top > 0.3f); CHECK (top <= 1.001f);
        for (auto& other : seen) CHECK (other != s);
        seen.push_back (s);
    }
    // None is kept when no sound uses it, and it comes back the same. Undo only keeps the name.
    std::vector<std::weak_ptr<const Wavetable>> gone;
    double longest = 0;
    for (size_t i = 0; i < all.size(); ++i)
    {
        const auto t0 = std::chrono::steady_clock::now(); const auto t = factory::table (all[i].name);
        longest = std::max (longest, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
        CAPTURE (all[i].name); CHECK (t->source() == seen[i]); gone.push_back (t);
    }
    std::printf ("slowest wavetable: %.1f ms\n", longest);
    for (auto& g : gone) CHECK (g.expired());
    {
        const Home home; Processor p; p.prepareToPlay (48000, 512);
        for (size_t i = 0; i < 9; ++i) { auto s = plain ("S"); s.patch.tables[0] = factory::table (all[i].name); gone[i] = s.patch.tables[0]; p.load (s); }
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; for (int k = 0; k < 40; ++k) { const AudioThreadScope watch; p.processBlock (b, m); }
        p.engine.collect(); CHECK (gone[1].expired()); // only its name is kept (the last four steps are whole)
        for (int i = 0; i < 8; ++i) REQUIRE (p.undo());
        CHECK (p.patch().tables[0]->playable()); CHECK (p.patch().tables[0]->source() == seen[0]);
        REQUIRE (p.redo()); CHECK (p.patch().tables[0] == factory::table (all[1].name)); CHECK (p.patch().tables[0]->source() == seen[1]);
    }
    // The same for what else is computed.
    {
        const Home home; Processor p; p.prepareToPlay (48000, 512);
        std::vector<std::weak_ptr<const Sample>> seen;
        const auto sum = [] (const Sample& s) { double x = 0; for (int i = 0; i < s.length(); ++i) x += s.channel (0)[i] * double (i % 97) + s.channel (1)[i]; return x; };
        std::vector<double> sums;
        for (int i = 1; i < 10; ++i)
        {
            auto s = plain ("S"); s.patch.noise = Sample::noise (i); s.patch.recordings[1].sample = factory::sampled (all[size_t (i)].name);
            s.patch.fx.slots[0].type = FxKind::Convolution; s.patch.fx.racks[0] = { 0 }; s.patch.fx.slots[0].impulse = Sample::room (i);
            for (auto& x : { s.patch.noise, s.patch.recordings[1].sample, s.patch.fx.slots[0].impulse }) { seen.push_back (x); sums.push_back (sum (*x)); }
            p.load (s);
        }
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; for (int k = 0; k < 40; ++k) { const AudioThreadScope watch; p.processBlock (b, m); }
        p.engine.collect(); CHECK (seen[0].expired()); CHECK (seen[1].expired()); CHECK (seen[2].expired());
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 8; ++i) REQUIRE (p.undo());
        std::printf ("undo of everything: %.1f ms\n", std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / 8);
        const auto& q = p.patch(); CHECK (sum (*q.noise) == sums[0]); CHECK (sum (*q.recordings[1].sample) == sums[1]); CHECK (sum (*q.fx.slots[0].impulse) == sums[2]);
        CHECK (q.noise == Sample::noise (1)); CHECK (q.fx.slots[0].impulse == Sample::room (1));
    }
    CHECK (factory::table ("Nothing of the kind") == nullptr);
    CHECK (! factory::isFactory (Wavetable::basicShapes()));
}

TEST_CASE ("A preset file keeps the sound and what is said about it", "[quick]")
{
    const Home home;
    auto s = plain ("Été");
    s.patch.about = { "Bass", "Someone", "Line one\nLine two \"quoted\"", { "deep", "dark blue" } };
    s.patch.tables[0] = factory::table (factory::tables()[0].name);
    s.patch.tables[1] = tableOf ("Mine", 0.2f);
    REQUIRE (state::saveTable (state::tableFolder().getChildFile ("Sub/Mine.wav"), s.patch.tables[1]->source()));
    s.patch.tables[1] = state::loadTable (state::tableFolder().getChildFile ("Sub/Mine.wav")).table;
    s.patch.tables[2] = tableOf ("Nowhere", 0.3f);
    put (s, P::Amp, 0.5f);
    const auto inside = state::presetFolder().getChildFile ("In.luma"), named = state::presetFolder().getChildFile ("Out.luma");
    REQUIRE (state::savePreset (inside, s, true).wasOk()); REQUIRE (state::savePreset (named, s, false).wasOk());
    CHECK (named.getSize() < inside.getSize());

    state::PresetHead h;
    REQUIRE (state::readHead (inside, h));
    CHECK (h.name == juce::String::fromUTF8 ("Été")); CHECK (h.about.category == "Bass"); CHECK (h.about.author == "Someone"); CHECK (h.about.notes == s.patch.about.notes); CHECK (h.about.tags == s.patch.about.tags);

    for (auto& f : { inside, named })
    {
        Sound t;
        juce::StringArray missing;
        REQUIRE (state::loadPreset (f, t, missing).wasOk());
        CHECK (missing.isEmpty()); CHECK (t.values == s.values); CHECK (t.patch.about.notes == s.patch.about.notes);
        for (size_t o = 0; o < 3; ++o) CHECK (t.patch.tables[o]->source() == s.patch.tables[o]->source());
        CHECK (t.patch.tables[0] == s.patch.tables[0]); // ours: only named
    }
    // The file it names goes away: it says so, and plays all the same.
    state::tableFolder().deleteRecursively();
    Sound t;
    juce::StringArray missing;
    REQUIRE (state::loadPreset (named, t, missing).wasOk());
    REQUIRE (missing.size() == 1); CHECK (missing[0].contains ("Mine")); CHECK (t.patch.tables[1]); CHECK (t.patch.tables[2]->source() == s.patch.tables[2]->source());

    // Damaged, cut, empty, not one of ours, gone: an error, and nothing else.
    juce::MemoryBlock b;
    REQUIRE (inside.loadFileAsData (b));
    const auto bad = state::presetFolder().getChildFile ("Bad.luma");
    std::mt19937 g (1);
    for (int k = 0; k < 60; ++k)
    {
        juce::MemoryBlock c = b;
        if (k % 2) c.setSize (g() % c.getSize()); else for (int i = 0; i < 20; ++i) c[int (g() % 3000)] = char (g());
        REQUIRE (bad.replaceWithData (c.getData(), c.getSize()));
        Sound u; juce::StringArray m; state::PresetHead head;
        state::readHead (bad, head);
        if (const auto r = state::loadPreset (bad, u, m); r.failed()) CHECK (r.getErrorMessage().contains ("Bad")); else CHECK (u.values.size() == size_t (P::Count));
    }
    CHECK (state::loadPreset (home.at.getChildFile ("Gone.luma"), t, missing).getErrorMessage().contains ("not there"));
    // A preset never reads outside the folder, whatever it names.
    const auto outside = home.at.getParentDirectory().getChildFile (home.at.getFileName() + " outside.wav");
    REQUIRE (state::saveTable (outside, s.patch.tables[1]->source()));
    juce::MemoryBlock n;
    REQUIRE (named.loadFileAsData (n));
    const juce::String good = "Wavetables/Sub/Mine.wav", evil = "../" + outside.getFileName();
    juce::MemoryBlock out;
    for (size_t i = 0; i < n.getSize();)
        if (i + 8 <= n.getSize() && std::memcmp (&n[i], "JSON", 4) == 0) // its size comes after its name
        {
            const int size = int (juce::ByteOrder::littleEndianInt (&n[i + 4]));
            const auto json = juce::String::fromUTF8 (&n[i + 8], size).replace (good, evil).replace (good.replace ("/", "\\/"), evil);
            REQUIRE (json.contains (evil));
            const int length = int (json.getNumBytesAsUTF8());
            out.append ("JSON", 4); out.append (&length, 4); out.append (json.toRawUTF8(), size_t (length));
            i += 8 + size_t (size);
        }
        else out.append (&n[i++], 1);
    REQUIRE (bad.replaceWithData (out.getData(), out.getSize()));
    REQUIRE (state::loadPreset (bad, t, missing).wasOk());
    CHECK (missing.size() == 1);
    outside.deleteFile();
}

TEST_CASE ("Numbers with too many digits in a damaged state are refused", "[quick]")
{
    CHECK (state::fromJson (R"({"a": [1.5e-3, -2.25E+2, 0.12345678901234567890123, 123456789012]})")["a"].size() == 4);
    CHECK (double (state::fromJson (R"({"a": 1.5e-3})")["a"]) == 0.0015);
    const char* const name = R"({"e99999999999 \" 99999999999999999999": 1})"; // out of the macro, where the compiler of Microsoft misreads it
    CHECK (state::fromJson (name).isObject()); // a name is not a number
    CHECK (state::fromJson (R"({"a": 1e6160051829})").isVoid()); CHECK (state::fromJson (R"({"a": 1.5E-6160051829})").isVoid()); CHECK (state::fromJson (R"({"a": 99999999999999999999})").isVoid());
}

TEST_CASE ("The library: search, favourites, packs", "[quick]")
{
    const Home home;
    auto s = plain ("Deep One");
    s.patch.about = { "Bass", "Ann", "for the chorus", { "dark blue", "round" } };
    s.patch.tables[0] = tableOf ("Mine", 0.2f);
    REQUIRE (state::savePreset (state::presetFolder().getChildFile ("Set/Low/Deep One.luma"), s, true).wasOk());
    REQUIRE (state::presetFolder().getChildFile ("Broken.luma").replaceWithText ("nothing"));
    auto all = state::scan();
    REQUIRE (all.size() == factory::presets().size() + 2);
    const auto count = [&] (const char* q) { return std::count_if (all.begin(), all.end(), [&] (auto& e) { return state::matches (e, juce::String (q).toLowerCase()); }); };
    CHECK (count ("") == int (all.size())); CHECK (count ("deep one ann") == 1); CHECK (count ("tag:\"dark blue\" author:ann") == 1); CHECK (count ("CHORUS author:ann") == 1); CHECK (count ("in:low") >= 1); CHECK (count ("author:nobody") == 0); CHECK (count ("in:bass") >= 14);
    const auto find = [&] (const char* id) { const auto i = std::find_if (all.begin(), all.end(), [&] (auto& e) { return e.id == id; }); REQUIRE (i != all.end()); return *i; };
    CHECK (find ("Set/Low/Deep One.luma").folder == "Set/Low");
    Sound t; juce::StringArray missing;
    CHECK (state::load (find ("Broken.luma"), t, missing).failed());
    REQUIRE (state::setFavourite ("Set/Low/Deep One.luma", true)); REQUIRE (state::setFavourite ("factory/" + juce::String (factory::presets()[0].name), true));
    all = state::scan();
    CHECK (std::count_if (all.begin(), all.end(), [] (auto& e) { return e.favourite; }) == 2);
    REQUIRE (state::setFavourite ("Set/Low/Deep One.luma", false));
    CHECK (state::favourites().size() == 1);

    // Out in a pack, and in again in another folder.
    const auto pack = home.at.getChildFile ("My pack.zip");
    CHECK (state::exportPack (pack, { all[0] }, "My pack").failed()); // ours only
    REQUIRE (state::exportPack (pack, { find ("Set/Low/Deep One.luma") }, "My pack").wasOk());
    {
        const Home other;
        const auto r = state::importPack (pack);
        CHECK (r.error == ""); CHECK (r.added == 1); CHECK (r.kept == 0);
        const auto again = state::importPack (pack);
        CHECK (again.added == 0); CHECK (again.kept == 0);
        auto found = state::presetFolder().findChildFiles (juce::File::findFiles, true);
        REQUIRE (found.size() == 1);
        REQUIRE (state::loadPreset (found[0], t, missing).wasOk());
        CHECK (t.patch.tables[0]->source() == s.patch.tables[0]->source());
        // Another file of that name is never written over.
        REQUIRE (found[0].replaceWithText ("mine"));
        const auto third = state::importPack (pack);
        CHECK (third.added == 0); CHECK (third.kept == 1); CHECK (found[0].loadFileAsString() == "mine");

        // Paths that lead out of the folder, files that have nothing to do there.
        juce::ZipFile::Builder zip;
        for (const char* n : { "../out.luma", "/abs.luma", "Presets/../../out.luma", "Presets/a/run.sh", ".hidden.luma", "C:\\x.luma", "Presets\\..\\..\\out.luma" }) zip.addEntry (std::make_unique<juce::MemoryInputStream> ("x", 1, true), 0, n, juce::Time());
        zip.addEntry (std::make_unique<juce::MemoryInputStream> ("x", 1, true), 0, "Kit/good.luma", juce::Time());
        const auto evil = other.at.getChildFile ("evil.zip");
        { juce::FileOutputStream o (evil); REQUIRE (zip.writeToStream (o, nullptr)); }
        const auto before = other.at.getParentDirectory().getNumberOfChildFiles (juce::File::findFiles, "*.luma");
        const auto e = state::importPack (evil);
        CHECK (e.added == 1); CHECK (state::presetFolder().getChildFile ("evil/Kit/good.luma").existsAsFile());
        CHECK (other.at.getParentDirectory().getNumberOfChildFiles (juce::File::findFiles, "*.luma") == before);
        REQUIRE (evil.replaceWithText ("not a zip"));
        CHECK (state::importPack (evil).error.contains ("damaged")); CHECK (state::importPack (other.at.getChildFile ("none.zip")).error.isNotEmpty());
    }
}

TEST_CASE ("Files with the extension of the first name are still found, dropped and unpacked", "[quick]")
{
    const Home home;
    const auto made = home.at.getChildFile ("made.luma"), old = state::presetFolder().getChildFile ("Set/Old One.houle");
    REQUIRE (state::savePreset (made, plain ("Old One"), true).wasOk());
    REQUIRE (old.getParentDirectory().createDirectory().wasOk());
    REQUIRE (made.copyFileTo (old));
    const auto listed = [] (const char* id) { const auto all = state::scan(); return std::any_of (all.begin(), all.end(), [&] (auto& e) { return e.id == id && e.name == "Old One"; }); };
    CHECK (listed ("Set/Old One.houle"));
    CHECK (state::filesOf (old.getParentDirectory()).size() == 1); // presets of a module, of a rack
    Processor p;
    juce::Component root;
    Ui ui (p, root);
    Browser browser (ui, [] {});
    CHECK (browser.isInterestedInFileDrag ({ old.getFullPathName() })); CHECK (browser.isInterestedInFileDrag ({ made.getFullPathName() })); CHECK (browser.isInterestedInFileDrag ({ "/a/b.zip" })); CHECK (! browser.isInterestedInFileDrag ({ "/a/b.txt" }));
    juce::ZipFile::Builder zip;
    zip.addFile (old, 6, "Kit/Old One.houle");
    const auto pack = home.at.getChildFile ("Kit.zip");
    { juce::FileOutputStream o (pack); REQUIRE (zip.writeToStream (o, nullptr)); }
    const auto r = state::importPack (pack);
    CHECK (r.error == ""); CHECK (r.added == 1);
    CHECK (listed ("Kit/Kit/Old One.houle"));
}

TEST_CASE ("A locked module stays when the sound changes", "[quick]")
{
    using namespace module;
    auto now = plain ("Now"), next = plain ("Next");
    now.patch.tables[0] = tableOf ("Kept", 0.1f); next.patch.tables[0] = tableOf ("New", 0.4f); next.patch.tables[1] = tableOf ("New B", 0.3f);
    put (now, P::osc (0, P::OscLevel), 0.3f); put (next, P::osc (0, P::OscLevel), 0.9f); put (next, P::osc (1, P::OscLevel), 0.8f);
    link (now, 0, Source::Velocity, P::osc (0, P::OscPosition), 0.5f);       // stays
    link (now, 1, Source::Lfo1, P::osc (0, P::OscLevel), 0.5f);              // LFO 1 is another one from now on
    link (now, 2, Source::Macro1, P::osc (0, P::OscPan), 0.5f);
    link (now, 3, Source::Lfo1 + 1, P::osc (0, P::OscFine), 0.25f);          // LFO 2 is locked too
    link (next, 0, Source::Env1 + 1, P::osc (0, P::OscPosition), 0.7f);      // would move what is locked
    link (next, 1, Source::Macro1, P::matrix (0), 0.7f);                     // and so would this one
    link (next, 2, Source::Env1 + 1, P::osc (1, P::OscPosition), 0.7f);
    Locks l {}; l[OscA] = l[Lfo1 + 1] = true;
    auto s = next;
    keepLocked (now, l, s);
    CHECK (s.patch.tables[0] == now.patch.tables[0]); CHECK (s.patch.tables[1] == next.patch.tables[1]);
    CHECK (s.values[size_t (P::osc (0, P::OscLevel))] == now.values[size_t (P::osc (0, P::OscLevel))]);
    CHECK (s.values[size_t (P::osc (1, P::OscLevel))] == next.values[size_t (P::osc (1, P::OscLevel))]);
    std::set<std::pair<int, int>> lines;
    for (auto& r : s.patch.routes) if (r.used()) lines.insert ({ r.source, r.dest });
    CHECK (lines == std::set<std::pair<int, int>> { { Source::Velocity, P::osc (0, P::OscPosition) }, { Source::Lfo1 + 1, P::osc (0, P::OscFine) }, { Source::Env1 + 1, P::osc (1, P::OscPosition) } });
    s = next; keepLocked (now, {}, s);
    CHECK (s.values == next.values);

    // In the plug-in: one step of undo, the quality is the user's, the locks go with the project.
    Processor p;
    p.setSound (now);
    p.setParam (P::Quality, 0);
    p.setLock (OscA, true); p.setLock (Effects, true);
    const int slot = addEffect (p, 0, FxKind::Chorus);
    REQUIRE (slot >= 0);
    const auto held = p.sound();
    p.loadPreset (next);
    CHECK (p.patch().tables[0] == now.patch.tables[0]); CHECK (p.patch().fx.racks[0] == held.patch.fx.racks[0]); CHECK (p.patch().name == "Next");
    CHECK (p.parameter (P::Quality).getValue() == 0);
    REQUIRE (p.undo()); CHECK (p.sound().values == held.values); CHECK (p.patch().name == "Now");
    juce::MemoryBlock b;
    p.getStateInformation (b);
    Processor q;
    q.setStateInformation (b.getData(), int (b.getSize()));
    CHECK (q.locked() == p.locked()); CHECK (q.locks[OscA]); CHECK (! q.locks[OscB]);
}

TEST_CASE ("preset_change", "[quick]")
{
    // Soft sounds, so that what remains is the change itself. Fourth difference, as for the effects.
    auto a = plain ("A"), b = plain ("B");
    for (auto* s : { &a, &b }) { put (*s, P::osc (0, P::OscPosition), 0); put (*s, P::osc (0, P::OscLevel), 0.4f); put (*s, P::osc (0, P::OscPhaseRandom), 0); put (*s, P::env (0, P::EnvAttack), 0.03f); put (*s, P::env (0, P::EnvRelease), 0.2f); }
    put (b, P::osc (0, P::OscCoarse), 7); put (b, P::MasterVolume, 0.5f);
    b.patch.fx.slots[0].type = FxKind::Reverb; b.patch.fx.racks[0] = { 0 };
    b.values[size_t (P::fx (0, P::FxOn))] = 1; b.values[size_t (P::fx (0, P::FxMix))] = 0.5f;
    a.patch.fx.slots[0].type = FxKind::Delay; a.patch.fx.racks[0] = { 0 };
    a.values[size_t (P::fx (0, P::FxOn))] = 1; a.values[size_t (P::fx (0, P::FxMix))] = 0.5f;
    double worst = -300, loudest = 0;
    for (int block : { 64, 441, 1024 })
        for (int way = 0; way < 3; ++way) // another preset, undo and redo, one on top of the other
        {
            Processor p;
            p.setPlayConfigDetails (0, 2, 48000, block);
            p.prepareToPlay (48000, block);
            p.setSound (a);
            std::vector<float> out;
            juce::AudioBuffer<float> x (2, block);
            const int blocks = 4 * 48000 / block, each = std::max (1, 12000 / block);
            for (int k = 0; k < blocks; ++k)
            {
                juce::MidiBuffer m;
                if (k % each == 0) for (int key : { 45, 52 }) { m.addEvent (juce::MidiMessage::noteOff (1, key), 0); m.addEvent (juce::MidiMessage::noteOn (1, key, 0.8f), 1); }
                if (k % each == each / 2)
                {
                    const bool odd = k / each % 2 == 0;
                    if (way == 1 && k / each > 1) { if (odd) CHECK (p.undo()); else CHECK (p.redo()); }
                    else p.loadPreset (odd ? b : a);
                    if (way == 2) { p.loadPreset (a); p.loadPreset (odd ? b : a); }
                }
                x.clear();
                { const AudioThreadScope watch; p.processBlock (x, m); }
                out.insert (out.end(), x.getReadPointer (0), x.getReadPointer (0) + block);
            }
            double top = 0;
            for (size_t i = 4800; i < out.size(); ++i) { top = std::max (top, std::fabs (double (out[i]) - 4.0 * out[i - 1] + 6.0 * out[i - 2] - 4.0 * out[i - 3] + out[i - 4])); loudest = std::max (loudest, double (std::fabs (out[i]))); }
            CAPTURE (block, way, analysis::db (top));
            CHECK (analysis::db (top) <= -60);
            worst = std::max (worst, analysis::db (top));
        }
    CHECK (loudest > 0.05);
    measure ("preset_change", worst, "<=", -60, "dB");
}

TEST_CASE ("Changing the sound does not disturb the audio thread nor lose notes", "[quick]")
{
    Engine e;
    e.prepare (48000);
    std::vector<float> l (256), r (256);
    std::array<Sound, 3> s { factory::preset (0), factory::preset (20), factory::preset (40) };
    const auto block = [&] (std::initializer_list<MidiEvent> ev = {}) { const AudioThreadScope watched; e.process (l.data(), r.data(), 256, ev.begin(), int (ev.size()), {}); };
    for (int k = 0; k < 60; ++k)
    {
        e.hold (true);
        e.setPatch (s[size_t (k % 3)].patch);
        if (k % 4 == 0) block ({ { 3, 0x90, 50, 100 } }); // while it is being written
        for (int i = 0; i < P::Count; ++i) e.setParam (i, s[size_t (k % 3)].values[size_t (i)]);
        e.hold (false);
        block ({ { 0, 0x90, 60, 100 }, { 5, 0x90, 64, 100 }, { 9, 0x80, 64, 0 } }); // during the fade
        for (int j = 0; j < 6; ++j) block();
        CHECK (e.activeVoices() >= 1);
        for (float x : l) REQUIRE (std::isfinite (x));
        block ({ { 0, 0x80, 60, 0 }, { 0, 0x80, 50, 0 } });
    }
}

TEST_CASE ("Variations, hybrids and new sounds", "[quick]")
{
    const auto a = factory::preset (0), b = factory::preset (30), c = factory::preset (60);
    std::set<std::vector<float>> seen;
    for (uint64_t seed = 1; seed <= 6; ++seed)
        for (auto& s : { mix::hybrid (a, b, seed), mix::vary (c, 0.5f, seed), mix::random ({ a, b, c }, seed) })
        {
            CHECK (s.values.size() == size_t (P::Count));
            for (float v : s.values) { REQUIRE (v >= 0); REQUIRE (v <= 1); }
            const auto h = audition::play (s);
            CHECK (h.finite); CHECK (audition::dB (h.rms) > -70); CHECK (h.peak < 1);
            CHECK (! s.patch.name.empty());
            seen.insert (s.values);
        }
    CHECK (seen.size() >= 15);
    CHECK (mix::hybrid (a, b, 3).values == mix::hybrid (a, b, 3).values);
    CHECK (mix::random ({}, 1).values.empty());
    // A line on the amount of a line follows it, and a macro keeps its name.
    auto x = plain ("X y"), y = plain ("Z w");
    for (auto* s : { &x, &y }) { link (*s, 0, Source::Env1 + 1, P::osc (0, P::OscPosition), 0.5f); link (*s, 1, Source::Macro1 + 2, P::matrix (0), 0.5f); s->patch.macroNames[2] = s == &x ? "Of X" : "Of Z"; link (*s, 2, Source::Velocity, P::filter (0, 0) + 1, 0.2f); }
    for (uint64_t seed = 1; seed < 9; ++seed)
    {
        const auto h = mix::hybrid (x, y, seed);
        int lines = 0;
        for (auto& r : h.patch.routes) if (r.used())
        {
            ++lines;
            if (r.source < Source::Macro1 || r.source > Source::Macro8) continue;
            CHECK (P::isMatrix (r.dest)); CHECK (h.patch.routes[size_t (r.dest - P::matrix (0))].source == Source::Env1 + 1);
            const auto n = h.patch.macroNames[size_t (r.source - Source::Macro1)];
            CHECK ((n == "Of X" || n == "Of Z"));
        }
        CHECK (lines == 3);
    }
}

TEST_CASE ("What is asked in the middle of a block waits for the present sound to be out", "[quick]")
{
    // The request comes from another thread: here, from inside the block, through a table that is being replaced.
    Engine e;
    e.prepare (48000);
    std::vector<float> l (8192), r (8192);
    const auto run = [&] (int n, std::initializer_list<MidiEvent> ev = {}) { const AudioThreadScope watched; e.process (l.data(), r.data(), n, ev.begin(), int (ev.size()), {}); };
    // Notes and controllers during the fade: nothing hangs.
    const std::vector<std::vector<MidiEvent>> endings { { { 1, 0x90, 60, 100 }, { 20, 0xB0, 123, 0 } }, { { 1, 0x90, 60, 100 }, { 20, 0xB0, 120, 0 } }, { { 1, 0xB0, 64, 127 }, { 2, 0x90, 60, 100 }, { 20, 0xB0, 121, 0 }, { 30, 0x80, 60, 0 } } };
    for (auto& ending : endings)
    {
        run (256, { { 0, 0x90, 50, 100 } }); run (4096);
        e.hold (true); e.setPatch (factory::preset (3).patch); e.hold (false);
        { const AudioThreadScope watched; e.process (l.data(), r.data(), 256, ending.data(), int (ending.size()), {}); }
        for (int k = 0; k < 400 && e.activeVoices() > 0; ++k) run (4096);
        CHECK (e.activeVoices() == 0);
        run (64, { { 0, 0xB0, 64, 0 } });
    }
    // One thread writes two silent sounds, the other plays long blocks. One has an empty table, the other no
    // level: anything heard is a mixture of the two.
    auto high = plain(), low = plain();
    high.patch.tables[0] = Wavetable::create ("Nothing", std::vector<float> (size_t (kFrameSize), 0.0f));
    low.values[size_t (P::osc (0, P::OscLevel))] = 0;
    e.hold (true); e.setPatch (low.patch); for (int i = 0; i < P::Count; ++i) e.setParam (i, low.values[size_t (i)]); e.hold (false);
    run (8192);
    std::atomic<bool> stop { false };
    std::atomic<int> faults { 0 };
    std::thread audio ([&]
    {
        std::vector<float> a (8192), b (8192);
        const MidiEvent on { 0, 0x90, 60, 100 };
        const int before = AudioThreadScope::violations();
        while (! stop) { { const AudioThreadScope scope; e.process (a.data(), b.data(), 8192, &on, 1, {}); } for (float x : a) if (! (std::fabs (x) < 1e-4f)) ++faults; }
        if (AudioThreadScope::violations() != before) ++faults;
    });
    for (int k = 0; k < 300; ++k)
    {
        const auto& s = k & 1 ? high : low;
        e.hold (true);
        e.setPatch (s.patch);
        for (int i = 0; i < P::Count; ++i) e.setParam (i, s.values[size_t (i)]);
        e.hold (false);
        e.collect();
        if (k % 7 == 0) std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    stop = true; audio.join();
    CHECK (faults == 0);
}

// The same, as often as possible: a sound begins to be written while the audio thread is taking the one before.
// One has no level, the other no volume. A pause between the two writes: anything heard is a mixture.
TEST_CASE ("A sound that begins to be written while another is taken is not mixed with it", "[quick]")
{
    const auto s = plain();
    Engine e; e.prepare (48000);
    const int level = P::osc (0, P::OscLevel);
    const auto spin = [] (int us) { const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds (us); while (std::chrono::steady_clock::now() < until) {} };
    std::vector<float> l (8192), r (8192);
    e.hold (true); e.setPatch (s.patch); for (int i = 0; i < P::Count; ++i) e.setParam (i, s.values[size_t (i)]); e.setParam (level, 0); e.hold (false);
    e.process (l.data(), r.data(), 8192, nullptr, 0, {});
    std::atomic<bool> stop { false };
    int faults = 0;
    std::thread audio ([&]
    {
        std::vector<float> a (64), b (64);
        const MidiEvent on { 0, 0x90, 60, 100 };
        while (! stop) { { const AudioThreadScope scope; e.process (a.data(), b.data(), 64, &on, 1, {}); } for (float x : a) faults += ! (std::fabs (x) < 1e-4f); }
    });
    std::minstd_rand dice (1);
    for (int k = 0; k < 4000; ++k)
    {
        const int first = k & 1 ? P::MasterVolume : level, second = k & 1 ? level : P::MasterVolume;
        e.hold (true); e.setParam (first, s.values[size_t (first)]); spin (5); e.setParam (second, 0); e.hold (false);
        spin (int (dice() % 400));
    }
    stop = true; audio.join();
    CHECK (faults == 0);
}

TEST_CASE ("The phrases of the preview", "[quick]")
{
    for (double bpm : { 1e12, 1e-12, 0.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() }) // a host may say anything
    {
        Preview v; v.play (0);
        std::array<MidiEvent, 64> e;
        CHECK (v.add (e.data(), 0, 64, 8192, 48000, bpm) == 0);
    }
    for (int clip = 0; clip < int (phrases().size()); ++clip)
    {
        std::vector<std::vector<std::array<int, 4>>> all;
        for (int block : { 32, 512, 6000 })
        {
            Preview v;
            v.play (clip);
            std::vector<std::array<int, 4>> got;
            std::array<int, 128> down {};
            std::array<MidiEvent, 256> e;
            for (int at = 0; at < 48000 * 9; at += block)
            {
                const int n = [&] { const AudioThreadScope watched; return v.add (e.data(), 0, int (e.size()), block, 48000, 120); }();
                for (int i = 0; i < n; ++i)
                {
                    if (i) CHECK (e[size_t (i)].offset >= e[size_t (i - 1)].offset);
                    CHECK (e[size_t (i)].offset < block);
                    down[e[size_t (i)].d1] += e[size_t (i)].status == 0x90 ? 1 : -1;
                    CHECK (down[e[size_t (i)].d1] >= 0);
                    if (e[size_t (i)].status == 0x90 && at + e[size_t (i)].offset < 48000 * 8) got.push_back ({ (at + e[size_t (i)].offset + 2) / 8, e[size_t (i)].d1, e[size_t (i)].d2, 0 });
                }
            }
            std::sort (got.begin(), got.end());
            CHECK (got.size() >= 3);
            all.push_back (got);
            v.stop();
            const int n = v.add (e.data(), 0, int (e.size()), block, 48000, 120);
            for (int i = 0; i < n; ++i) --down[e[size_t (i)].d1];
            for (int d : down) CHECK (d == 0);
            CHECK (v.add (e.data(), 0, int (e.size()), block, 48000, 120) == 0);
        }
        CAPTURE (clip);
        CHECK (all[0].size() == all[1].size()); CHECK (all[1].size() == all[2].size());
    }
}

TEST_CASE ("Presets of a module and of a rack", "[quick]")
{
    const Home home;
    using namespace module;
    Processor p;
    auto s = factory::preset (1);
    p.setSound (s);
    const auto f = state::moduleFolder (OscA).getChildFile ("Mine.luma");
    REQUIRE (state::saveModule (f, p.sound(), OscA).wasOk());
    Copy c; juce::StringArray missing;
    REQUIRE (state::loadModule (f, c, missing).wasOk());
    CHECK (c.from == OscA); CHECK (c.table->source() == s.patch.tables[0]->source());
    paste (p, OscB, c, false);
    for (int i = 0; i < size (OscA); ++i) CHECK (p.sound().values[size_t (first (OscB) + i)] == s.values[size_t (first (OscA) + i)]);
    // What modulates it stays the same, wherever it is saved from and loaded to, as with a copy.
    for (int from = OscA; from <= OscC; ++from)
        for (int source = OscA; source <= OscC; ++source)
            for (int to = OscA; to <= OscC; ++to)
            {
                CAPTURE (from, source, to);
                const auto fm = [&] (int osc) { for (int k = 0; k < WarpMode::Count; ++k) if (std::string (warpInfo (k).name).rfind ("FM", 0) == 0 && WarpMode::source (k) == osc) return k; return -1; };
                REQUIRE (fm (source) > 0);
                auto x = plain();
                x.values[size_t (P::osc (from, P::OscWarp1))] = registry()[size_t (P::osc (0, P::OscWarp1))].toNorm (float (fm (source)));
                x.patch.remaps[size_t (from) * 2 + 1].points[0].y = 0.25f;
                const auto h = state::moduleFolder (from).getChildFile ("Fm.luma");
                REQUIRE (state::saveModule (h, x, from).wasOk()); REQUIRE (state::loadModule (h, c, missing).wasOk());
                CHECK (c.from == from); CHECK (c.values == copy (x, from).values); CHECK (c.curves == copy (x, from).curves);
                Processor q;
                paste (q, to, c, false);
                const int expected = source == from ? to : source == to ? from : source; // B modulated by A, on A, is A modulated by B
                CHECK (int (registry()[size_t (P::osc (0, P::OscWarp1))].toReal (q.sound().values[size_t (P::osc (to, P::OscWarp1))]) + 0.5f) == fm (expected));
            }
    for (int m : { int (Sub), int (Noise), int (Filter2), int (Env1) + 2, int (Lfo1) + 4 })
    {
        CAPTURE (m);
        const auto g = state::moduleFolder (m).getChildFile ("One.luma");
        REQUIRE (state::saveModule (g, p.sound(), m).wasOk()); REQUIRE (state::loadModule (g, c, missing).wasOk());
        CHECK (alike (c.from, m)); CHECK (c.values == copy (p, m).values);
    }
    // A rack, over another one.
    const auto rack = state::rackFolder().getChildFile ("Two.luma");
    auto t = plain();
    t.patch.fx.slots[3].type = FxKind::Delay; t.patch.fx.slots[1].type = FxKind::Drive; t.patch.fx.racks[0] = { 3, 1 };
    t.values[size_t (P::fx (3, P::FxMix))] = 0.3f; t.values[size_t (P::fx (1, P::FxMix))] = 0.7f;
    REQUIRE (state::saveRack (rack, t, 0).wasOk());
    const auto before = p.sound();
    REQUIRE (state::loadRack (rack, p, 0, missing).wasOk());
    const auto fx = p.patch().fx;
    REQUIRE (fx.racks[0].size() == 2);
    CHECK (fx.slots[size_t (fx.racks[0][0])].type == FxKind::Delay); CHECK (fx.slots[size_t (fx.racks[0][1])].type == FxKind::Drive);
    CHECK (p.sound().values[size_t (P::fx (fx.racks[0][1], P::FxMix))] == 0.7f);
    REQUIRE (p.undo()); CHECK (p.sound().values == before.values);
    // A whole sound is not a module.
    REQUIRE (state::savePreset (state::rackFolder().getChildFile ("Whole.luma"), s, true).wasOk());
    CHECK (state::loadRack (state::rackFolder().getChildFile ("Whole.luma"), p, 0, missing).getErrorMessage().contains ("browser"));
}

TEST_CASE ("The arrows work before the browser was ever opened", "[quick]")
{
    const Home home;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    auto& e = dynamic_cast<Editor&> (*window);
    auto& b = e.content.presets();
    b.step (1); b.step (1); b.step (1); // clicks made while the list is read all count
    REQUIRE (wait (e, [&] { return ! b.busy(); }));
    CHECK (p.patch().name == b.entry (2).name.toStdString());
    b.step (-5);
    REQUIRE (wait (e, [&] { return ! b.busy(); }));
    CHECK (p.patch().name == b.entry (b.count() - 3).name.toStdString());

    // Init is a preset like the others: locks and oversampling stay.
    p.setLock (module::Filter1, true);
    p.setParam (P::Quality, 1); p.setParam (P::filter (0, P::FltCutoff), 0.123f); p.setParam (P::osc (0, P::OscLevel), 0.123f);
    p.initialise();
    CHECK (p.patch().name == "Init"); CHECK (p.parameter (P::Quality).getValue() == 1);
    CHECK (p.parameter (P::filter (0, P::FltCutoff)).getValue() == 0.123f); CHECK (p.parameter (P::osc (0, P::OscLevel)).getValue() != 0.123f);

    // An armed hybrid does not outlive the page.
    e.content.browse (true); b.hybrid(); e.content.browse (false);
    b.step (1); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    CHECK (p.patch().name == b.entry (b.currentRow()).name.toStdString());

    // The preset of a module is not a sound.
    const auto f = state::moduleFolder (module::Env1).getChildFile ("Slow.luma");
    REQUIRE (state::saveModule (f, p.sound(), module::Env1).wasOk());
    b.importFiles ({ f }); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    CHECK (b.message().contains ("module"));
    REQUIRE (state::presetFolder().createDirectory()); REQUIRE (f.copyFileTo (state::presetFolder().getChildFile ("Slow.luma")));
    b.rescan(); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    const auto now = p.sound().values;
    b.load ("Slow.luma"); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    CHECK (b.message().contains ("module")); CHECK (p.sound().values == now);
    // Mixing with a damaged file says that it is damaged.
    REQUIRE (state::presetFolder().getChildFile ("Bad.luma").replaceWithText ("x"));
    b.rescan(); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    b.hybrid(); b.load ("Bad.luma"); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    CHECK (b.message().contains ("damaged")); CHECK (p.sound().values == now);
}

TEST_CASE ("The last thing asked for wins, whatever takes longer to load", "[quick]")
{
    const Home home;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    auto& e = dynamic_cast<Editor&> (*window);
    auto& ui = e.content.ui; auto& b = e.content.presets();
    const auto end = [&] { CHECK (ui.working()); REQUIRE (wait (e, [&] { return ! ui.working() && ! b.busy(); })); e.frame(); };
    e.content.browse (true); REQUIRE (wait (e, [&] { return b.count() > 10; }));

    // A preset on its way, then INIT, the project of the host, or undo.
    b.load (b.entry (3).id); p.initialise(); const auto empty = p.sound(); end(); CHECK (p.sound().values == empty.values); CHECK (p.patch() == empty.patch);
    const Sound other = factory::preset (7); b.load (b.entry (3).id); p.setSound (other); end(); CHECK (p.patch() == other.patch);
    b.random(); p.setSound (other); end(); CHECK (p.patch() == other.patch);
    b.load (b.entry (3).id); end(); CHECK (p.patch().name == b.entry (3).name.toStdString()); // and otherwise it comes
    const auto third = p.sound(); b.load (b.entry (4).id); end(); b.load (b.entry (5).id); REQUIRE (p.undo()); end(); CHECK (p.sound().values == third.values);
    CHECK (b.currentRow() == 3); // and the browser knows where it is
    b.load (b.entry (6).id); REQUIRE (p.redo()); e.frame(); end(); CHECK (b.currentRow() == 4);
    // Two at once, the first one slower: the arrows go on from the second.
    Sound heavy = plain ("Heavy"); Random h; h.seed (5); std::vector<float> x (48000 * 60); for (auto& v : x) v = 0.5f * h.uni();
    heavy.patch.recordings[0].sample = Sample::create ("Heavy", 48000, x, x);
    REQUIRE (state::savePreset (state::presetFolder().getChildFile ("Heavy.luma"), heavy, true).wasOk());
    b.rescan(); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    b.load ("Heavy.luma"); b.load (b.entry (6).id); end(); CHECK (b.currentRow() == 6); CHECK (p.patch().name == b.entry (6).name.toStdString());
    b.step (1); end(); CHECK (b.currentRow() == 7);

    // Presets of a module: the large one first, then a small one.
    std::vector<float> noise (48000 * 60); Random r; r.seed (3); for (auto& x : noise) x = 0.5f * r.uni();
    Sound large = plain ("L"), smaller = plain ("S");
    large.patch.recordings[0].sample = Sample::create ("Large", 48000, noise, noise); smaller.patch.recordings[0].sample = Sample::create ("Small", 48000, std::vector<float> (4800, 0.1f), {});
    const auto f = home.at.getChildFile ("Large.luma"), g = home.at.getChildFile ("Small.luma");
    REQUIRE (state::saveModule (f, large, module::OscA).wasOk()); REQUIRE (state::saveModule (g, smaller, module::OscA).wasOk());
    const auto name = [&] { const auto s = p.patch().recordings[0].sample; return s ? s->name() : std::string ("none"); };
    loadModulePreset (ui, module::OscA, f, e); loadModulePreset (ui, module::OscA, g, e); end(); CHECK (name() == "Small");
    loadModulePreset (ui, module::OscA, g, e); loadModulePreset (ui, module::OscA, f, e); end(); CHECK (name() == "Large");
    loadModulePreset (ui, module::OscA, g, e); module::initialise (p, module::OscA); end(); CHECK (name() == "none");
    loadModulePreset (ui, module::OscA, g, e); module::initialise (p, module::OscB); end(); CHECK (name() == "Small"); // another module: it comes

    // A file or a table chosen after it, on the same module; and the other way round.
    const auto tone = home.at.getChildFile ("Tone.wav"); REQUIRE (state::writeWav (tone, std::vector<float> (4800, 0.1f), std::vector<float> (4800, 0.1f), 48000).wasOk());
    RecordingPart* part = nullptr; NoisePanel* noisy = nullptr; OscPanel* first = nullptr;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& c)
    {
        if (auto* x = dynamic_cast<RecordingPart*> (&c); x && ! part) part = x;
        if (auto* x = dynamic_cast<NoisePanel*> (&c)) noisy = x;
        if (auto* x = dynamic_cast<OscPanel*> (&c); x && ! first) first = x;
        for (auto* k : c.getChildren()) look (*k);
    };
    e.content.browse (false); e.content.showPage ("osc"); e.frame(); look (e.content); REQUIRE (part); REQUIRE (noisy); REQUIRE (first);
    loadModulePreset (ui, module::OscA, f, e); part->load (tone); end(); CHECK (name() == "Tone");
    part->load (tone); loadModulePreset (ui, module::OscA, g, e); end(); CHECK (name() == "Small");
    loadModulePreset (ui, module::OscA, f, e); first->loadTable ({ tone }); end(); CHECK (name() == "Small"); CHECK (p.patch().tables[0]->name() == "Tone");
    large.patch.noise = large.patch.recordings[0].sample; const auto n = state::moduleFolder (module::Noise).getChildFile ("Long.luma"); REQUIRE (state::saveModule (n, large, module::Noise).wasOk());
    loadModulePreset (ui, module::Noise, n, e); noisy->useNoise (4); end(); CHECK (p.patch().noise == Sample::noise (4));
    loadModulePreset (ui, module::Noise, n, e); end(); CHECK (p.patch().noise->name() == "Large");
}

TEST_CASE ("The browser", "[quick]")
{
    const Home home;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    auto& e = dynamic_cast<Editor&> (*window);
    e.content.browse (true);
    auto& b = e.content.presets();
    const int ours = int (factory::presets().size());
    REQUIRE (wait (e, [&] { return b.count() == ours; }));
    b.category ("Bass");
    const int basses = b.count();
    CHECK (basses >= 10); CHECK (basses < ours);
    b.category (""); b.search ("Acid Tide"); REQUIRE (b.count() == 1);
    b.load (b.entry (0).id);
    REQUIRE (wait (e, [&] { return p.patch().name == "Acid Tide"; }));
    REQUIRE (p.undo()); CHECK (p.patch().name != "Acid Tide"); REQUIRE (p.redo()); e.frame();

    // One after the other, in the list as it was filtered.
    b.search ("in:bass");
    const auto first = b.entry (0).name.toStdString(), last = b.entry (b.count() - 1).name.toStdString();
    b.load (b.entry (0).id); b.step (-1); // the second is asked for before the first has come
    REQUIRE (wait (e, [&] { return ! b.busy(); })); CHECK (p.patch().name == last);
    b.step (1); REQUIRE (wait (e, [&] { return ! b.busy(); })); CHECK (p.patch().name == first);

    // Saved, found again, never over another one without a word.
    b.saveForm();
    b.name.setText ("Mine/2", false); b.kind.setText ("Lead", false); b.tags.setText ("one, two words", false); b.author.setText ("Me", false); b.folder.setText ("../Set\\Low", false);
    CHECK (b.save (false));
    REQUIRE (wait (e, [&] { return ! b.busy(); }));
    const auto file = state::presetFolder().getChildFile ("Set/Low/Mine2.luma");
    CHECK (file.existsAsFile()); CHECK (p.patch().name == "Mine2");
    b.search ("tag:\"two words\" author:me"); REQUIRE (b.count() == 1); CHECK (b.entry (0).folder == "Set/Low");
    b.saveForm(); b.folder.setText ("Set/Low", false); CHECK (! b.save (false)); CHECK (b.message().contains ("already")); CHECK (b.save (true));
    REQUIRE (wait (e, [&] { return ! b.busy(); }));
    b.search (""); b.place ("Set"); CHECK (b.count() == 1); b.place ("*"); CHECK (b.count() == 0);

    // A damaged file says so and changes nothing.
    REQUIRE (state::presetFolder().getChildFile ("Bad.luma").replaceWithText ("x"));
    b.place (""); b.rescan(); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    b.search ("bad"); 
    const auto now = p.sound().values;
    b.load ("Bad.luma"); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    CHECK (b.message().contains ("damaged")); CHECK (p.sound().values == now);

    // New sounds; what is locked stays.
    b.search ("");
    p.setLock (module::Filter1, true);
    const int cutoff = module::first (module::Filter1) + 2;
    const float kept = p.sound().values[size_t (cutoff)];
    b.random(); REQUIRE (wait (e, [&] { return ! b.busy(); })); CHECK (p.sound().values != now); CHECK (p.sound().values[size_t (cutoff)] == kept);
    const auto rolled = p.sound().values;
    b.vary(); REQUIRE (wait (e, [&] { return ! b.busy(); })); CHECK (p.sound().values != rolled); CHECK (p.sound().values[size_t (cutoff)] == kept);
    b.hybrid(); b.load (b.entry (5).id); REQUIRE (wait (e, [&] { return ! b.busy(); })); CHECK (p.sound().values[size_t (cutoff)] == kept);
    CHECK (b.message().contains ("Half"));
    b.revert(); CHECK (p.patch().name == "Init");

    // The wheel over the name goes to the next one, with the page closed.
    e.content.browse (false);
    b.search ("in:bass"); b.load (b.entry (0).id); REQUIRE (wait (e, [&] { return ! b.busy(); }));
    const std::function<PresetBar* (juce::Component&)> find = [&] (juce::Component& c) -> PresetBar* { if (auto* x = dynamic_cast<PresetBar*> (&c)) return x; for (auto* k : c.getChildren()) if (auto* x = find (*k)) return x; return nullptr; };
    auto* bar = find (e.content); REQUIRE (bar != nullptr);
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto t0 = juce::Time::getCurrentTime();
    juce::MouseWheelDetails w {}; w.deltaY = -0.2f;
    bar->mouseWheelMove (juce::MouseEvent (source, {}, {}, 0, 0, 0, 0, 0, bar, bar, t0, {}, t0, 1, false), w);
    REQUIRE (wait (e, [&] { return ! b.busy(); })); CHECK (p.patch().name == b.entry (1).name.toStdString());
    b.search ("");

    // The phrase stops with the page.
    e.content.browse (true);
    b.togglePreview(); CHECK (p.preview.playing());
    e.content.browse (false); CHECK (! p.preview.playing());
    b.rescan(); // and the window may close while the disk is read
    window.reset();
}

#if defined(__GLIBC__)
#include <malloc.h>
TEST_CASE ("Effects that come and go while the audio is stopped are not kept", "[quick]")
{
    Processor p; p.prepareToPlay (48000, 512);
    juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
    std::array<Sound, 2> s { plain ("Delay"), plain ("Reverb") };
    for (size_t i = 0; i < 2; ++i) { s[i].patch.fx.slots[0].type = i ? FxKind::Reverb : FxKind::Delay; s[i].patch.fx.racks[0] = { 0 }; }
    for (bool started : { false, true }) // never started, then stopped
    {
        if (started) for (int k = 0; k < 40; ++k) { const AudioThreadScope watch; p.processBlock (b, m); }
        for (int k = 0; k < 4; ++k) p.load (s[size_t (k % 2)]);
        const auto before = pagesHeld.load();
       #ifdef LUMA_PAGES
        CHECK (before > 0); // the sanitizers replace this allocator: nothing is counted there
       #endif
        for (int k = 0; k < 200; ++k) p.load (s[size_t (k % 2)]);
        for (int k = 0; k < 200; ++k) p.undo();
        CHECK (pagesHeld.load() <= before);
        for (int k = 0; k < 40; ++k) { { const AudioThreadScope watch; p.processBlock (b, m); } } // what remained is still good
    }
}

TEST_CASE ("Going through the presets again and again keeps nothing", "[memory]")
{
    const Home home;
    Processor p;
    p.prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    auto& e = dynamic_cast<Editor&> (*window);
    auto& b = e.content.presets();
    juce::AudioBuffer<float> audio (2, 512);
    std::vector<double> live;
    for (int turn = 0; turn < 5; ++turn)
    {
        for (int i = 0; i < int (factory::presets().size()); ++i)
        {
            b.step (1);
            REQUIRE (wait (e, [&] { return ! b.busy(); }));
            for (int k = 0; k < 40; ++k) { juce::MidiBuffer m; if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48, 0.8f), 0); if (k == 20) m.addEvent (juce::MidiMessage::noteOff (1, 48), 0); { const AudioThreadScope watch; p.processBlock (audio, m); } }
            for (int k = 0; k < 4; ++k) e.frame();
        }
        const auto m = mallinfo2();
        live.push_back (double (m.uordblks + m.hblkhd + pagesHeld.load()) / 1048576);
        std::printf ("turn %d: live %.2f MB, free in the heap %.2f MB\n", turn, live.back(), double (m.fordblks) / 1048576);
    }
    // The steps of undo are all there, and exact.
    const auto last = p.sound();
    int back = 0; while (p.undo()) ++back;
    CHECK (back == 5 * int (factory::presets().size()));
    CHECK (p.patch().routes.size() == size_t (P::numRoutes)); CHECK (p.patch() == Sound (plain ("Init")).patch);
    while (p.redo()) {}
    CHECK (p.sound().values == last.values); CHECK (p.patch().fx == last.patch.fx); CHECK (p.patch().routes == last.patch.routes); CHECK (p.patch().lfos == last.patch.lfos);
    measure ("memory_presets", live[4] - live[2], "<=", 2, "MB");
}
#endif

// Everything that is announced is there, sounds like something, and nothing is there twice.
TEST_CASE ("factory_content", "[quick]")
{
    int faults = 0;
    const auto fault = [&] (const std::string& what) { ++faults; FAIL_CHECK (what); };
    std::map<std::string, std::vector<std::vector<float>>> seen; // by kind: a summary of each, to compare
    std::set<std::string> names;
    const auto look = [&] (const std::string& kind, const std::string& name, const std::vector<float>& x, float most, bool steady)
    {
        if (name.empty() || ! names.insert (kind + "/" + name).second) fault (kind + " " + name + ": name used twice");
        if (x.empty()) { fault (kind + " " + name + ": empty"); return; }
        double sum = 0, peak = 0, power = 0;
        for (float v : x) { if (! std::isfinite (v)) { fault (kind + " " + name + ": not finite"); return; } sum += v; peak = std::max (peak, double (std::fabs (v))); power += double (v) * v; }
        if (peak > most || peak < 0.1) fault (kind + " " + name + ": peak " + std::to_string (peak));
        if (steady && std::fabs (sum / double (x.size())) > 0.02) fault (kind + " " + name + ": offset " + std::to_string (sum / double (x.size())));
        std::vector<float> s; const double scale = 1 / std::sqrt (std::max (power, 1e-12));
        for (float v : x) s.push_back (float (v * scale));
        for (auto& o : seen[kind])
        {
            if (o.size() != s.size()) continue;
            double like = 0; for (size_t i = 0; i < s.size(); ++i) like += double (s[i]) * o[i];
            if (std::fabs (like) > 0.9999) { fault (kind + " " + name + ": the same as another"); break; }
        }
        seen[kind].push_back (std::move (s));
    };
    const auto count = [&] (const char* what, size_t there, size_t asked) { if (there != asked) fault (std::string (what) + ": " + std::to_string (there)); };
    count ("wavetables", factory::tables().size(), 80); count ("noises", Sample::noiseNames().size(), 30); count ("rooms", Sample::roomNames().size(), 20);
    count ("shapes and arpeggios", factoryShapes().size() + factory::patterns().size(), 80); count ("presets", factory::presets().size(), 200);
    for (auto& t : factory::tables()) if (const auto w = factory::table (t.name)) look ("wavetable", t.name, w->source(), 1.001f, true); else fault (t.name + ": missing");
    const auto start = [] (const Sample& s, int most) { const int n = std::min (most, s.length()); return std::vector<float> (s.channel (0), s.channel (0) + n); };
    for (int i = 0; i < int (Sample::noiseNames().size()); ++i) look ("noise", Sample::noiseNames()[size_t (i)], start (*Sample::noise (i), 1 << 20), 1.001f, true);
    for (int i = 0; i < int (Sample::roomNames().size()); ++i) look ("room", Sample::roomNames()[size_t (i)], start (*Sample::room (i), 1 << 20), 4.0f, false);
    for (auto& [name, shape] : factoryShapes())
    {
        std::vector<float> x; for (int i = 0; i < 512; ++i) x.push_back (shape.at (float (i) / 512));
        look ("shape", name.toStdString(), x, 1.001f, false);
    }
    for (size_t i = 0; i < factory::patterns().size(); ++i)
    {
        const auto& a = *factory::patterns()[i];
        if (a.steps.empty() || ! names.insert ("arpeggio/" + a.name).second) fault ("arpeggio " + a.name);
        for (size_t k = 0; k < i; ++k) if (factory::patterns()[k]->steps == a.steps) fault ("arpeggio " + a.name + ": the same as another");
    }
    measure ("factory_content", faults, "<=", 0, "faults");
}
