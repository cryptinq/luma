#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include <random>
#include "core/Tuning.h"
#include "plugin/Processor.h"
#include "state/Preferences.h"
#include "state/SampleFile.h"
#include "ui/Editor.h"
#include "UserFolder.h"
using namespace luma;

static const char* const quarterComma = "! meanquar.scl\n!\n1/4-comma meantone\n 12\n!\n 76.04900\n 193.15686\n 310.26471\n 5/4\n 503.42157\n 579.47057\n 696.57843\n 25/16\n 889.73529\n 1006.84314\n 1082.89214\n 2/1\n";
static const char* const nineteen = "! 19.scl\n!\n19 equal\n 19\n!\n 63.15789\n 126.31579\n 189.47368\n 252.63158\n 315.78947\n 378.94737\n 442.10526\n 505.26316\n 568.42105\n 631.57895\n 694.73684\n 757.89474\n 821.05263\n 884.21053\n 947.36842\n 1010.52632\n 1073.68421\n 1136.84211\n 2/1\n";

// Frequency of the last half second: from the first to the last rise through zero.
static double heard (const std::vector<float>& x, size_t from, size_t to, double rate = 48000)
{
    double first = -1, last = 0; int turns = -1;
    for (size_t i = from; i + 1 < to; ++i) if (x[i] < 0 && x[i + 1] >= 0) { last = double (i) + double (x[i] / (x[i] - x[i + 1])); if (first < 0) first = last; ++turns; }
    return rate * turns / (last - first);
}
static double cents (double a, double b) { return 1200 * std::log2 (a / b); }
struct Playing
{
    Engine e; Patch patch; std::vector<float> l, r;
    Playing() { e.prepare (48000); set (P::osc (0, P::OscPosition), 0); set (P::env (0, P::EnvAttack), 0); e.setPatch (patch); } // a sine
    void set (int p, float real) { e.setParam (p, registry()[size_t (p)].toNorm (real)); }
    void play (std::vector<MidiEvent> m, int samples = 24000)
    {
        const size_t at = l.size(); l.resize (at + size_t (samples)); r.resize (l.size());
        const int before = AudioThreadScope::violations();
        {
        const AudioThreadScope watched;
        for (int i = 0; i < samples; i += 256) { const AudioThreadScope watch; e.process (l.data() + at + i, r.data() + at + i, std::min (256, samples - i), i == 0 ? m.data() : nullptr, i == 0 ? int (m.size()) : 0, {}); }
        }
        CHECK (AudioThreadScope::violations() == before);
    }
    double heardNow() const { return heard (l, l.size() - 9600, l.size()); }
    double pitch() const { return heard (l, l.size() - 12000, l.size()); }
};

TEST_CASE ("tuning_files", "[quick]")
{
    std::string why;
    const auto t = Tuning::make ("Meantone", quarterComma, {}, why);
    REQUIRE (t); CHECK (t->steps == 12); CHECK (t->period == Catch::Approx (12));
    double worst = 0;
    Playing p; p.patch.tuning = t; p.e.setPatch (p.patch);
    const double c = 440 * std::pow (2.0, -9.0 / 12); // the scale begins on the usual middle C
    for (auto [key, ratio] : { std::pair { 60, 1.0 }, { 64, 1.25 }, { 67, std::pow (2.0, 696.57843 / 1200) }, { 72, 2.0 }, { 76, 2.5 } })
    {
        p.play ({ { 0, 0x90, uint8_t (key), 100 } }); worst = std::max (worst, std::fabs (cents (p.pitch(), c * ratio)));
        p.play ({ { 0, 0x80, uint8_t (key), 0 } }, 4800);
    }
    const auto n = Tuning::make ("19", nineteen, {}, why); REQUIRE (n); CHECK (n->steps == 19); CHECK (n->period == Catch::Approx (12));
    p.patch.tuning = n; p.e.setPatch (p.patch);
    p.play ({ { 0, 0x90, 79, 100 } }); worst = std::max (worst, std::fabs (cents (p.pitch(), c * 2)));
    // Octaves and semitones along the scale: five of its steps, then a whole period.
    p.set (P::osc (0, P::OscTuning), 3); p.set (P::osc (0, P::OscSemi), 5); p.play ({}); worst = std::max (worst, std::fabs (cents (p.pitch(), c * 2 * std::pow (2.0, 5.0 / 19))));
    p.set (P::osc (0, P::OscOctave), 1); p.play ({}); worst = std::max (worst, std::fabs (cents (p.pitch(), c * 4 * std::pow (2.0, 5.0 / 19))));
    // Back to the usual one while the note is held, then another A.
    p.patch.tuning = nullptr; p.e.setPatch (p.patch); p.set (P::osc (0, P::OscTuning), 0); p.set (P::osc (0, P::OscSemi), 0); p.set (P::osc (0, P::OscOctave), 0); p.play ({});
    worst = std::max (worst, std::fabs (cents (p.pitch(), 440 * std::pow (2.0, 10.0 / 12))));
    p.set (P::A4, 432); p.play ({}); worst = std::max (worst, std::fabs (cents (p.pitch(), 432 * std::pow (2.0, 10.0 / 12))));
    measure ("tuning_files", worst, "<=", 1, "cents");

    // A mapping: the white keys only, A at 220.
    const auto k = Tuning::make ("White", {}, "! k\n12\n0\n127\n60\n69\n442.0\n12\n0\nx\n2\nx\n4\n5\nx\n7\nx\n9\nx\n11\n", why); REQUIRE (k);
    CHECK (! k->mapped[61]); CHECK (k->mapped[62]); CHECK (k->pitch[69] == Catch::Approx (69 + 12 * std::log2 (442.0 / 440)));
    Playing q; q.patch.tuning = k; q.e.setPatch (q.patch);
    q.play ({ { 0, 0x90, 61, 100 } }); CHECK (q.e.activeVoices() == 0); // there is no note there
    q.play ({ { 0, 0x80, 61, 0 }, { 0, 0x90, 62, 100 } }); CHECK (q.e.activeVoices() == 1);
}

TEST_CASE ("Tunings: what is damaged says why, in the end", "[quick]")
{
    std::string why;
    CHECK (! Tuning::make ("", "", "", why)); CHECK (! why.empty());
    for (const char* bad : { "x", "! a\nb\n-3\n1/2\n", "! a\nb\n999999999\n100.0\n", "! a\nb\n3\n100.0\n", "! a\nb\n1\nhello\n", "! a\nb\n1\n0/0\n" }) { CAPTURE (bad); const auto t = Tuning::make ("", bad, "", why); if (! t) CHECK (! why.empty()); else for (float p : t->pitch) CHECK (std::isfinite (p)); }
    std::mt19937 dice (3);
    for (int i = 0; i < 2000; ++i)
    {
        std::string s = nineteen, k = "! k\n12\n0\n127\n60\n69\n440.0\n12\n0\nx\n2\nx\n4\n5\nx\n7\nx\n9\nx\n11\n";
        for (int j = 0; j < 4; ++j) { s[dice() % s.size()] = char (32 + dice() % 90); k[dice() % k.size()] = char (32 + dice() % 90); }
        if (const auto t = Tuning::make ("", s, i % 2 ? k : "", why)) for (int key = -200; key < 400; key += 7) REQUIRE (std::isfinite (t->at (key)));
    }
}

TEST_CASE ("A tuning belongs to the project: kept by its file, untouched by presets, undone", "[quick]")
{
    std::string why;
    Processor p; const auto t = Tuning::make ("Meantone", quarterComma, {}, why);
    p.edit ([&] (Patch& x) { x.tuning = t; });
    p.setParam (P::A4, registry()[size_t (P::A4)].toNorm (415)); p.setParam (P::Mpe, 1);
    juce::MemoryBlock b; p.getStateInformation (b);
    Processor q; q.setStateInformation (b.getData(), int (b.getSize()));
    REQUIRE (q.patch().tuning); CHECK (*q.patch().tuning == *t); CHECK (q.patch().tuning->pitch == t->pitch);
    q.initialise(); CHECK (q.patch().tuning); CHECK (q.parameter (P::A4).getCurrentValueAsText() == "415.0 Hz"); CHECK (q.parameter (P::Mpe).getValue() == 1);
    q.edit ([] (Patch& x) { x.tuning = nullptr; }); q.undo(); CHECK (q.patch().tuning);
}

TEST_CASE ("The tuning shared by a session: followed, or taken at note-on only", "[quick]")
{
    struct Fake final : Retuner
    {
        bool connected() noexcept override { return on; }
        bool changed() noexcept override { return std::exchange (moved, false); }
        bool mapped (int key, int) noexcept override { return key != 61; }
        double frequency (int key, int) noexcept override { return base * std::pow (2.0, (key - 69) / 19.0); }
        double period() noexcept override { return 12; }
        bool on = true, moved = false; double base = 440;
    } fake;
    Playing p; p.e.setRetuner (&fake);
    p.play ({ { 0, 0x90, 70, 100 } }); CHECK (std::fabs (cents (p.pitch(), 440 * std::pow (2.0, 1 / 19.0))) < 1);
    fake.base = 450; fake.moved = true; p.play ({}); CHECK (std::fabs (cents (p.pitch(), 450 * std::pow (2.0, 1 / 19.0))) < 1);
    p.set (P::A4, 415); p.play ({}); CHECK (std::fabs (cents (p.pitch(), 450 * std::pow (2.0, 1 / 19.0))) < 1); p.set (P::A4, 440); // the session says where its A is
    p.set (P::MtsNoteOn, 1); p.play ({}); fake.base = 430; fake.moved = true; p.play ({}); CHECK (std::fabs (cents (p.pitch(), 450 * std::pow (2.0, 1 / 19.0))) < 1);
    p.play ({ { 0, 0x90, 61, 100 } }); CHECK (p.e.activeVoices() == 1);
    p.set (P::MtsEsp, 0); p.play ({}); CHECK (std::fabs (cents (p.pitch(), 440 * std::pow (2.0, 1 / 12.0))) < 1);
}

TEST_CASE ("MIDI Tuning Standard messages retune when no program does", "[quick]")
{
    Processor p; p.prepareToPlay (48000, 512);
    if (p.mts.fromProgram()) return; // the machine of someone who uses MTS-ESP
    p.setParam (P::osc (0, P::OscPosition), 0);
    // A single note: key 69 goes to the pitch of 70 and a half.
    const uint8_t m[] = { 0x7F, 0x7F, 0x08, 0x02, 0x00, 0x01, 69, 70, 0x40, 0x00 };
    juce::AudioBuffer<float> b (2, 512); std::vector<float> x;
    for (int i = 0; i < 60; ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0) { midi.addEvent (juce::MidiMessage::createSysExMessage (m, int (sizeof m)), 0); midi.addEvent (juce::MidiMessage::noteOn (1, 69, 0.8f), 1); }
        const int before = AudioThreadScope::violations();
        { const AudioThreadScope watched; p.processBlock (b, midi); }
        CHECK (AudioThreadScope::violations() == before);
        x.insert (x.end(), b.getReadPointer (0), b.getReadPointer (0) + 512);
    }
    CHECK (std::fabs (cents (heard (x, x.size() - 12000, x.size()), 440 * std::pow (2.0, 1.5 / 12))) < 1);
}

TEST_CASE ("mpe", "[quick]")
{
    Playing p; p.set (P::Mpe, 1); p.set (P::Polyphony, 8);
    const auto bend = [] (int channel, double x) { const int v = int (std::lround (8192 + x * 8191)); return MidiEvent { 0, uint8_t (0xE0 | channel), uint8_t (v & 127), uint8_t (v >> 7) }; };
    double worst = 0;
    // The bend of a finger comes before its note, and moves this note alone.
    p.play ({ bend (1, 2.0 / 48), { 0, 0x91, 60, 100 } }); worst = std::max (worst, std::fabs (cents (p.pitch(), 440 * std::pow (2.0, (62 - 69) / 12.0))));
    p.play ({ bend (2, 1) }); worst = std::max (worst, std::fabs (cents (p.pitch(), 440 * std::pow (2.0, (62 - 69) / 12.0))));
    p.play ({ bend (1, -12.0 / 48) }); worst = std::max (worst, std::fabs (cents (p.pitch(), 440 * std::pow (2.0, (48 - 69) / 12.0)))); 
    p.play ({ bend (0, 1) }); worst = std::max (worst, std::fabs (cents (p.pitch(), 440 * std::pow (2.0, (50 - 69) / 12.0)))); // the main channel moves all of them, with its own range
    measure ("mpe", worst, "<=", 1, "cents");

    // Pressure and the vertical axis: each note its own.
    Playing q; q.set (P::Mpe, 1); q.set (P::osc (0, P::OscLevel), 0);
    q.patch.routes[0] = { Source::MpeZ, Source::None, P::osc (0, P::OscLevel) }; q.set (P::matrix (0), 1); q.e.setPatch (q.patch);
    const auto level = [&] { float m = 0; for (size_t i = q.l.size() - 4800; i < q.l.size(); ++i) m = std::max (m, std::fabs (q.l[i])); return m; };
    q.play ({ { 0, 0x91, 60, 100 }, { 0, 0x92, 67, 100 } }); CHECK (level() < 1e-4f);
    q.play ({ { 0, 0xD1, 127, 0 } }); const float one = level(); CHECK (one > 0.05f);
    CHECK (std::fabs (cents (q.pitch(), 440 * std::pow (2.0, -9 / 12.0))) < 1); // only the first is heard
    q.play ({ { 0, 0xD2, 127, 0 } }); CHECK (level() > one * 1.5f);
    q.patch.routes[0].source = Source::MpeY; q.e.setPatch (q.patch); q.play ({ { 0, 0xB1, 74, 0 }, { 0, 0xB2, 74, 0 } }); CHECK (level() < 1e-3f);
    q.play ({ { 0, 0xB1, 74, 127 } }); CHECK (level() == Catch::Approx (one).margin (0.02));

    // The key is up: the note that dies keeps its bend, the next finger has the channel.
    Playing k; k.set (P::Mpe, 1); k.set (P::Polyphony, 8); k.set (P::env (0, P::EnvRelease), 4);
    k.play ({ bend (1, 2.0 / 48), { 0, 0x91, 60, 100 } }); k.play ({ { 0, 0x81, 60, 0 }, bend (1, -1) }, 14400); CHECK (std::fabs (cents (k.heardNow(), 440 * std::pow (2.0, (62 - 69) / 12.0))) < 2);
    Playing h; h.set (P::Mpe, 1); h.play ({ { 0, 0xB0, 64, 127 }, bend (1, 2.0 / 48), { 0, 0x91, 60, 100 } }); h.play ({ { 0, 0x81, 60, 0 }, bend (1, 1) }); CHECK (std::fabs (cents (h.pitch(), 440 * std::pow (2.0, (62 - 69) / 12.0))) < 1); // held by the pedal

    // A controller that says how many channels it uses switches it on by itself; without either, all channels are the same.
    Playing c; c.play ({ { 0, 0xB0, 101, 0 }, { 0, 0xB0, 100, 6 }, { 0, 0xB0, 6, 5 }, bend (3, 0.5), { 0, 0x93, 60, 100 } }); CHECK (std::fabs (cents (c.pitch(), 440 * std::pow (2.0, (84 - 69) / 12.0))) < 1);
    CHECK (c.e.announcedMpe() == 1); CHECK (c.e.announcedMpe() == -1);
    c.set (P::Mpe, 1); c.play ({ { 0, 0x83, 60, 0 } }); c.set (P::Mpe, 0); c.play ({ bend (3, 1), { 0, 0x91, 60, 100 } }); CHECK (std::fabs (cents (c.pitch(), 440 * std::pow (2.0, (62 - 69) / 12.0))) < 1); // the switch was moved after: it decides
    Playing z; z.play ({ { 0, 0xB0, 101, 0 }, { 0, 0xB0, 100, 6 }, { 0, 0xB0, 6, 5 } }); z.e.prepare (48000); z.play ({ bend (3, 0.5), { 0, 0x93, 60, 100 } }); CHECK (std::fabs (cents (z.pitch(), 440 * std::pow (2.0, (84 - 69) / 12.0))) < 1); // kept when the audio starts again
    Playing d; d.play ({ bend (3, 1), { 0, 0x91, 60, 100 } }); CHECK (std::fabs (cents (d.pitch(), 440 * std::pow (2.0, (62 - 69) / 12.0))) < 1);
}

TEST_CASE ("What was just played comes out as a WAV file", "[quick]")
{
    Processor p; p.prepareToPlay (48000, 480);
    const auto play = [&] (int blocks, std::initializer_list<juce::MidiMessage> first = {}) { juce::AudioBuffer<float> b (2, 480); for (int i = 0; i < blocks; ++i) { juce::MidiBuffer m; if (i == 0) for (auto& x : first) m.addEvent (x, 0); const int before = AudioThreadScope::violations(); { const AudioThreadScope watched; p.processBlock (b, m); } CHECK (AudioThreadScope::violations() == before); } };
    play (50, { juce::MidiMessage::noteOn (1, 60, 0.8f) }); CHECK (p.takes.length() == 0); // no editor yet: nothing is kept
    play (300, { juce::MidiMessage::noteOff (1, 60) });
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    play (50, { juce::MidiMessage::noteOn (1, 60, 0.8f) }); play (200, { juce::MidiMessage::noteOff (1, 60) });
    CHECK (p.takes.length() == Catch::Approx (0.5).margin (0.1));
    play (100, { juce::MidiMessage::noteOn (1, 64, 0.8f) }); play (200, { juce::MidiMessage::noteOff (1, 64) }); // another take
    CHECK (p.takes.length() == Catch::Approx (1).margin (0.1));
    play (7000); CHECK (p.takes.length() == Catch::Approx (1).margin (0.1)); // more than a minute of silence: it is still there
    std::vector<float> l, r; REQUIRE (p.takes.get (l, r) == 48000); CHECK (double (l.size()) == Catch::Approx (p.takes.length() * 48000).margin (2));
    const juce::TemporaryFile f (".wav"); REQUIRE (state::writeWav (f.getFile(), l, r, 48000).wasOk());
    juce::String error; const auto back = state::loadSample (f.getFile(), error); REQUIRE (back); CHECK (back->length() == int (l.size()));
}

TEST_CASE ("Preferences: the same for every instance, and a damaged file is the usual ones", "[quick]")
{
    const auto folder = juce::File::createTempFile ("prefs"); folder.createDirectory();
    { const UserFolder there (folder);
    CHECK (state::preferences() == state::Preferences());
    state::Preferences p; p.width = 1500; p.relief = false; p.tips = false; p.wheelInverted = true;
    CHECK (state::setPreferences (p)); CHECK (state::preferences() == p);
    Processor one; std::unique_ptr<juce::AudioProcessorEditor> e (one.createEditor()); CHECK (e->getWidth() == 1500);
    auto& editor = dynamic_cast<Editor&> (*e); auto& ui = editor.content.ui;
    CHECK (! ui.prefs.relief);
    editor.frame();
    const auto views = [&] { int n = 0; std::function<void (juce::Component&)> visit = [&] (juce::Component& c) { if (auto* b = dynamic_cast<juce::Button*> (&c); b && b->getButtonText() == "2D") ++n; for (auto* k : c.getChildren()) visit (*k); }; visit (editor.content); return n; };
    CHECK (views() == 0); { auto n = ui.prefs; n.relief = true; ui.setPrefs (n, editor.content); } editor.frame(); CHECK (views() == P::numOscs); // the open window follows
    state::preferencesFile().replaceWithText ("{ broken"); CHECK (state::preferences() == state::Preferences()); }
    folder.deleteRecursively();
}
