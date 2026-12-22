#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include "engine/Patch.h"
#include "params/Registry.h"
#include "plugin/Processor.h"
#include "state/State.h"
#include <random>
using namespace houle;

static void hold (Engine& e, int blocks = 40)
{
    std::vector<float> l (128), r (128);
    MidiEvent on { 0, 0x90, 60, 127 };
    e.process (l.data(), r.data(), 128, &on, 1, {});
    for (int i = 0; i < blocks; ++i) e.process (l.data(), r.data(), 128, nullptr, 0, {});
}

TEST_CASE ("modulation_depth", "[quick]")
{
    // Every destination, both ways, one or two lines: the value heard is the one announced.
    const auto& reg = registry();
    double worst = 0;
    std::string where;
    for (int d = 0; d < P::Count; ++d)
    {
        const auto& info = reg[size_t (d)];
        if (! info.modulatable || d == P::matrix (0) || d == P::matrix (1)) continue;
        for (const auto& [a, b] : { std::pair { 0.307f, 0.0f }, { -0.307f, 0.0f }, { 0.413f, -0.151f }, { 1.0f, 1.0f } } /* never halfway between two steps */)
        {
            Engine e;
            const float start = info.discrete() ? info.defaultNorm() : 0.5f;
            e.setParam (d, start);
            Patch p;
            p.routes[0] = { Source::Constant, Source::None, d };
            p.routes[1] = { Source::Constant, Source::None, d };
            e.setPatch (p);
            e.setParam (P::matrix (0), reg[size_t (P::matrix (0))].toNorm (a));
            e.setParam (P::matrix (1), reg[size_t (P::matrix (1))].toNorm (b));
            hold (e);
            const float expected = info.toReal (juce::jlimit (0.0f, 1.0f, start + a + b)), got = e.shownValue (d);
            const double error = std::fabs (info.toNorm (got) - info.toNorm (expected));
            if (error > worst) { worst = error; where = info.id; }
        }
    }
    INFO ("worst: " << where);
    measure ("modulation_depth", worst, "<=", 0.001, "");
}

TEST_CASE ("A line of the matrix: bipolar, curve, auxiliary source and inversion", "[quick]")
{
    const int d = P::osc (0, P::OscPosition);
    const auto value = [&] (Route r, float macro1 = 1, float macro2 = 1)
    {
        Engine e;
        Patch p;
        r.dest = d;
        p.routes[5] = r;
        p.routes[9] = { Source::Constant, Source::None, d }; // amount 0: only there to have the value shown
        e.setPatch (p);
        e.setParam (d, 0.5f);
        e.setParam (P::macro (0), macro1); e.setParam (P::macro (1), macro2);
        e.setParam (P::matrix (5), registry()[size_t (P::matrix (5))].toNorm (0.4f));
        hold (e);
        return e.shownValue (d);
    };
    using Catch::Approx;
    CHECK (value ({ Source::Macro1 }) == Approx (0.9f));
    CHECK (value ({ Source::Macro1 }, 0) == Approx (0.5f));
    CHECK (value ({ Source::Macro1, 0, 0, true, true }) == Approx (0.7f));
    CHECK (value ({ Source::Macro1, 0, 0, true, true }, 0) == Approx (0.3f));
    CHECK (value ({ Source::Macro1, Source::Macro1 + 1 }, 1, 0.25f) == Approx (0.6f));
    CHECK (value ({ Source::Macro1, Source::Macro1 + 1, 0, true, false, true }, 1, 0.25f) == Approx (0.8f));
    CHECK (value ({ Source::Macro1, 0, 0, false }) == 0.5f);
    Route curved { Source::Macro1 };
    curved.curve.points = { { 0, 1, 0 }, { 1, 0, 0 } };
    CHECK (value (curved, 0.25f) == Approx (0.8f).margin (1e-3));
}

TEST_CASE ("Macros and amounts are destinations too, for voice and global targets", "[quick]")
{
    for (int target : { P::osc (0, P::OscPosition), int (P::MasterVolume) })
    {
        CAPTURE (target);
        Engine e;
        Patch p;
        p.routes[0] = { Source::Constant, Source::None, P::macro (3) };  // macro 4 = 0.5
        p.routes[1] = { Source::Macro1 + 3, Source::None, target };      // amount 0, raised by the next line
        p.routes[2] = { Source::Constant, Source::None, P::matrix (1) };
        e.setPatch (p);
        const auto amount = [&] (int line, float a) { e.setParam (P::matrix (line), registry()[size_t (P::matrix (line))].toNorm (a)); };
        amount (0, 0.5f); amount (1, 0); amount (2, 0.4f); // of a range that goes from -1 to 1
        e.setParam (target, 0.1f);
        hold (e);
        const auto& info = registry()[size_t (target)];
        CHECK (info.toNorm (e.shownValue (target)) == Catch::Approx (0.1f + 0.5f * 0.8f).margin (1e-3));
    }
}

TEST_CASE ("A value given before the first block is not reached by a glide", "[quick]")
{
    Engine e;
    e.prepare (48000);
    e.setParam (P::osc (0, P::OscLevel), 0); // a host starting in the middle of an automation
    std::vector<float> l (512), r (512);
    MidiEvent on { 0, 0x90, 60, 127 };
    e.process (l.data(), r.data(), 512, &on, 1, {});
    CHECK (analysis::level (l.data(), 512).peak == 0);
}

TEST_CASE ("MIDI sources reach the matrix", "[quick]")
{
    struct Case { int source; std::vector<MidiEvent> events; float expected; };
    const auto e3 = [] (int s, int a, int b) { return MidiEvent { 0, uint8_t (s), uint8_t (a), uint8_t (b) }; };
    for (const auto& c : std::vector<Case> {
             { Source::Velocity, { e3 (0x90, 60, 64) }, 64 / 127.0f },
             { Source::NoteNumber, { e3 (0x90, 100, 64) }, 100 / 127.0f },
             { Source::ModWheel, { e3 (0x90, 60, 64), e3 (0xB0, 1, 90) }, 90 / 127.0f },
             { Source::PitchBend, { e3 (0x90, 60, 64), e3 (0xE0, 127, 127) }, 1.0f },
             { Source::PitchBend, { e3 (0x90, 60, 64), e3 (0xE0, 0, 0) }, 0.0f },
             { Source::ChannelPressure, { e3 (0x90, 60, 64), e3 (0xD0, 33, 0) }, 33 / 127.0f },
             { Source::PolyPressure, { e3 (0x90, 60, 64), e3 (0xA0, 60, 77) }, 77 / 127.0f },
             { Source::ReleaseVelocity, { e3 (0x90, 60, 64), e3 (0x80, 60, 25) }, 25 / 127.0f } })
    {
        CAPTURE (sourceInfo (c.source).id);
        Engine e;
        Patch p;
        const int d = P::osc (0, P::OscPosition);
        p.routes[0] = { c.source, Source::None, d };
        e.setPatch (p);
        e.setParam (P::matrix (0), 1);
        e.setParam (d, 0);
        e.prepare (48000); // no smoothing from the default values
        e.setParam (P::env (0, P::EnvRelease), 1); // still sounding when the value is read
        std::vector<float> l (128), r (128);
        for (auto& m : c.events) e.process (l.data(), r.data(), 128, &m, 1, {});
        e.process (l.data(), r.data(), 128, nullptr, 0, {});
        CHECK (e.shownValue (d) == Catch::Approx (c.expected).margin (1e-3));
    }
}

// A sound where everything that can be stored differs from the default.
static void scramble (Processor& p, uint32_t seed)
{
    std::mt19937 g (seed);
    const auto uni = [&] { return float (g() % 100001) / 100000; };
    p.edit ([&] (Patch& s)
    {
        s.name = "Été \"quoted\"";
        for (int i = 0; i < P::numRoutes; i += 5)
        {
            auto& r = s.routes[size_t (i)];
            do r.dest = int (g() % P::Count); while (! registry()[size_t (r.dest)].modulatable);
            r.source = 1 + int (g() % (Source::Constant));
            r.aux = i % 2 ? int (g() % Source::Constant) : 0;
            r.on = i % 3 != 0; r.bipolar = i % 2 == 0; r.invert = i % 4 == 0;
            r.curve.points = { { 0, uni(), 0.3f }, { 0.41f, uni(), -0.7f }, { 1, uni(), 0 } };
        }
        for (auto& l : s.lfos) { l.points = { { 0, uni(), uni() }, { uni(), uni(), -uni() }, { 1, uni(), 0 } }; l.loop = 1; }
        s.velocity.points[0].y = 0.2f; s.note.points[1].y = 0.9f;
        s.macroNames[2] = "Brillance"; s.macroNames[7] = "x";
        std::vector<float> w (size_t (kFrameSize) * 3);
        for (auto& x : w) x = uni() * 2 - 1;
        s.tables[0] = Wavetable::create ("Noise", w);
    });
    for (int i = 0; i < P::Count; ++i) p.parameter (i).setValueNotifyingHost (uni());
    for (int i : { int (P::osc (0, P::OscOn)), int (P::Amp), int (P::MasterVolume), P::osc (0, P::OscLevel) }) p.parameter (i).setValueNotifyingHost (0.9f);
    p.parameter (P::env (0, P::EnvAttack)).setValueNotifyingHost (0.1f);
    p.parameter (P::env (0, P::EnvSustain)).setValueNotifyingHost (0.9f);
}

static std::vector<float> listen (Processor& p)
{
    p.prepareToPlay (48000, 256);
    std::vector<float> out;
    juce::AudioBuffer<float> b (2, 256);
    for (int i = 0; i < 300; ++i)
    {
        juce::MidiBuffer m;
        if (i % 60 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 40 + i / 10, uint8_t (90)), i % 7);
        if (i % 60 == 40) m.addEvent (juce::MidiMessage::noteOff (1, 40 + i / 60 * 6, uint8_t (30)), 11);
        p.processBlock (b, m);
        out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + 256);
        out.insert (out.end(), b.getReadPointer (1), b.getReadPointer (1) + 256);
    }
    return out;
}

TEST_CASE ("state_roundtrip", "[quick]")
{
    double worst = -300, loudest = 0;
    for (uint32_t seed = 1; seed <= 6; ++seed)
    {
        Processor a, b;
        scramble (a, seed);
        juce::MemoryBlock first, second;
        a.getStateInformation (first);
        b.setStateInformation (first.getData(), int (first.getSize()));
        b.getStateInformation (second);
        CHECK (first == second);
        const auto x = listen (a), y = listen (b);
        for (float v : x) loudest = std::max (loudest, double (std::fabs (v)));
        worst = std::max (worst, analysis::differenceDb (x, y));
    }
    CHECK (loudest > 0.01);
    measure ("state_roundtrip", worst, "<=", -200, "dB");
}

TEST_CASE ("A damaged state changes nothing and never crashes", "[quick]")
{
    Processor a;
    scramble (a, 3);
    juce::MemoryBlock good, now;
    a.getStateInformation (good);
    std::mt19937 g (5);
    for (int size : { 0, 3, 8, 15, 60, int (good.getSize()) / 2, int (good.getSize()) - 1 })
    {
        a.setStateInformation (good.getData(), size);
        a.getStateInformation (now);
        CHECK (now == good);
    }
    for (int i = 0; i < 60; ++i)
    {
        auto bad = good;
        for (int k = 0; k < 1 + i % 9; ++k) static_cast<char*> (bad.getData())[g() % (i % 2 ? 400 : good.getSize())] = char (g());
        Processor b;
        b.setStateInformation (bad.getData(), int (bad.getSize()));
        for (float v : listen (b)) if (! std::isfinite (v)) { FAIL ("not finite, case " << i); }
    }
}

TEST_CASE ("Undo restores everything, step by step", "[quick]")
{
    Processor p;
    const auto snap = [&] { juce::MemoryBlock m; p.getStateInformation (m); return m; };
    std::vector<juce::MemoryBlock> states { snap() };
    const auto done = [&] { states.push_back (snap()); };
    p.setParam (P::macro (0), 0.7f); done();
    REQUIRE (p.addRoute (Source::Lfo1, P::osc (0, P::OscCoarse), 0.3f) == 0); done();
    p.edit ([] (Patch& s) { s.lfos[2].points[0].y = 0.123f; }); done();
    p.beginEdit(); p.setParam (P::macro (1), 0.2f); p.setParam (P::macro (2), 0.9f); p.endEdit(); done();
    p.removeRoute (0); done();
    p.edit ([] (Patch& s) { s.tables[0] = Wavetable::create ("t", std::vector<float> (kFrameSize, 0.5f)); }); done();
    p.initialise(); done();
    p.beginEdit(); p.endEdit(); // nothing changed: not a step
    for (size_t i = states.size() - 1; i-- > 0;) { REQUIRE (p.undo()); CHECK (snap() == states[i]); }
    CHECK (! p.undo());
    for (size_t i = 1; i < states.size(); ++i) { REQUIRE (p.redo()); CHECK (snap() == states[i]); }
    CHECK (! p.redo());
    p.undo(); p.setParam (P::macro (5), 0.5f);
    CHECK (! p.canRedo());
}

TEST_CASE ("Matrix lines can be moved and sorted without changing the sound", "[quick]")
{
    Processor p;
    p.addRoute (Source::Lfo1, P::osc (0, P::OscPosition), 0.5f);
    p.addRoute (Source::Velocity, P::osc (0, P::OscLevel), -0.7f);
    p.addRoute (Source::Env1 + 1, P::matrix (0), 0.3f); // follows line 0 wherever it goes
    p.setParam (P::osc (0, P::OscPhaseRandom), 0);
    const auto before = listen (p);
    p.moveRoute (0, 10);
    CHECK (p.patch().routes[10].source == Source::Lfo1);
    CHECK (p.patch().routes[1].dest == P::matrix (10));
    CHECK (analysis::differenceDb (before, listen (p)) < -120);
    p.sortRoutes (Processor::RouteOrder::Amount);
    CHECK (p.patch().routes[0].source == Source::Velocity);
    CHECK (analysis::differenceDb (before, listen (p)) < -120);
    p.undo(); p.undo();
    CHECK (p.patch().routes[0].source == Source::Lfo1);
}

TEST_CASE ("Applying a macro then removing it leaves the sound as it is", "[quick]")
{
    Processor p;
    p.setParam (P::macro (2), 0.6f);
    p.addRoute (Source::Macro1 + 2, P::osc (0, P::OscPosition), 0.5f);
    p.addRoute (Source::Macro1 + 2, P::osc (0, P::OscLevel), -0.4f);
    p.edit ([] (Patch& s) { auto& r = s.routes[2]; r.source = Source::Macro1 + 2; r.aux = Source::Velocity; r.dest = P::osc (0, P::OscPan); });
    p.setParam (P::matrix (2), 0.9f);
    p.setParam (P::osc (0, P::OscPhaseRandom), 0);
    const auto before = listen (p);
    p.bakeMacro (2);
    for (auto& r : p.patch().routes) CHECK (r.source != Source::Macro1 + 2);
    CHECK (analysis::differenceDb (before, listen (p)) < -90);
}

TEST_CASE ("A MIDI controller moves the parameter it is assigned to, and is saved", "[quick]")
{
    Processor p;
    p.assign (21, P::macro (4));
    p.assign (22, P::macro (4)); // one controller per parameter
    CHECK (p.controllerOf (P::macro (4)) == 22);
    juce::MemoryBlock m;
    p.getStateInformation (m);
    Processor q;
    q.setStateInformation (m.getData(), int (m.getSize()));
    q.prepareToPlay (48000, 64);
    juce::AudioBuffer<float> b (2, 64);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (3, 22, 127), 5);
    q.processBlock (b, midi);
    CHECK (q.parameter (P::macro (4)).getValue() == 1);
}
