#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include "engine/Patch.h"
#include "params/Registry.h"
#include "plugin/Processor.h"
#include "state/State.h"
#include <map>
#include <random>
#include <thread>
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
        for (int i = 0; i < 16; ++i) e.process (l.data(), r.data(), 128, nullptr, 0, {}); // controllers are smoothed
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
    // As the auxiliary source, inverted; then on both sides of the same line.
    p.edit ([] (Patch& s) { auto& r = s.routes[3]; r.source = Source::NoteNumber; r.aux = Source::Macro1 + 2; r.invert = true; r.dest = P::osc (0, P::OscCoarse); });
    p.setParam (P::matrix (3), 0.6f);
    p.edit ([] (Patch& s) { auto& r = s.routes[4]; r.source = r.aux = Source::Macro1 + 2; r.dest = P::osc (0, P::OscFine); });
    p.setParam (P::matrix (4), 0.8f);
    p.setParam (P::osc (0, P::OscPhaseRandom), 0);
    const auto before = listen (p);
    p.bakeMacro (2);
    for (auto& r : p.patch().routes) { CHECK (r.source != Source::Macro1 + 2); CHECK (r.aux != Source::Macro1 + 2); }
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

TEST_CASE ("Every destination changes the sound, not only the display", "[quick]")
{
    // Each one in a setting where it matters. The same line, with an amount of zero, is the reference.
    int silent = 0;
    for (int d = 0; d < P::Count; ++d)
    {
        const auto& info = registry()[size_t (d)];
        if (! info.modulatable || d == P::matrix (63)) continue;
        for (int variant = 0; variant < 2; ++variant) // LFOs: shared by the voices, then one for each
        {
            if (variant == 1 && ! P::isLfo (d)) continue;
            const auto play = [&] (float amount)
            {
                Engine e;
                Patch p;
                p.routes[63] = { Source::Constant, Source::None, d };
                const auto put = [&] (int i, float real) { e.setParam (i, registry()[size_t (i)].toNorm (real)); };
                for (int o = 0; o < P::numOscs; ++o) { put (P::osc (o, P::OscOn), 1); put (P::osc (o, P::OscPosition), 0.3f); put (P::osc (o, P::OscPhaseRandom), 0.3f); put (P::osc (o, P::OscLevel), 0.6f); }
                if (d >= P::oscBase && d < P::filterBase) put (P::osc ((d - P::oscBase) / P::OscParams, P::OscUnison), 4);
                if (d >= P::varyBase) put (P::VarySteps, 8);
                put (P::PortaTime, 0.1f); put (P::BendUp, 5);
                if (d >= P::filterBase || (d >= P::oscBase && (d - P::oscBase) % P::OscParams == P::OscBalance))
                    for (int f = 0; f < P::numFilters; ++f)
                    {
                        put (P::filter (f, P::FltOn), 1); put (P::filter (f, P::FltCutoff), f ? 3000.0f : 600.0f); put (P::filter (f, P::FltRes), 0.4f);
                        for (int o = 0; o < P::numOscs; ++o) put (P::osc (o, P::OscBalance), d >= P::filterBase ? 0.5f : 0.1f);
                    }
                if (P::isMacro (d)) p.routes[0] = { Source::Macro1 + d - P::macroBase, Source::None, P::osc (0, P::OscCoarse) };
                if (P::isMatrix (d)) p.routes[size_t (d - P::matrixBase)] = { Source::Constant, Source::None, P::osc (0, P::OscCoarse) };
                if (P::isLfo (d))
                {
                    const int l = (d - P::lfoBase) / P::LfoParams, which = (d - P::lfoBase) % P::LfoParams;
                    p.routes[0] = { Source::Lfo1 + l, Source::None, P::osc (0, P::OscCoarse) };
                    put (P::lfo (l, P::LfoMode), float (variant)); put (P::lfo (l, P::LfoSync), which == P::LfoRate ? 0.0f : 1.0f);
                }
                if (d >= P::envBase && d < P::lfoBase)
                {
                    const int v = (d - P::envBase) / P::EnvParams;
                    if (v > 0) p.routes[0] = { Source::Env1 + v, Source::None, P::osc (0, P::OscCoarse) };
                    put (P::env (v, P::EnvAttack), 0.05f); put (P::env (v, P::EnvHold), 0.05f); put (P::env (v, P::EnvDecay), 0.1f); put (P::env (v, P::EnvSustain), 0.4f); put (P::env (v, P::EnvRelease), 0.1f);
                    put (P::env (0, P::EnvRelease), 0.2f);
                }
                put (P::matrix (0), 0.2f);
                e.setPatch (p);
                e.setParam (P::matrix (63), registry()[size_t (P::matrix (63))].toNorm (amount));
                if (d >= P::varyBase) // one note for each step of the variation
                {
                    std::vector<Note> each;
                    for (int s = 0; s < P::maxVarySteps; ++s) each.push_back ({ s * 0.2, 0.15, 48 + s });
                    return render (e, 48000, 1.8, 256, each).l;
                }
                return render (e, 48000, 0.8, 256, { { 0, 0.5, 48 }, { 0.3, 0.6, 55 } }).l;
            };
            const auto a = play (0), b = play (info.toNorm (info.def) > 0.6f ? -0.35f : 0.35f);
            CAPTURE (info.id, variant);
            const double change = analysis::differenceDb (a, b);
            CHECK (change > -50);
            silent += change <= -50;
        }
    }
    measure ("destinations_without_effect", silent, "<=", 0, "");
}

TEST_CASE ("Undo leaves alone what automation and MIDI controllers have moved", "[quick]")
{
    Processor p;
    const int knob = P::osc (0, P::OscCoarse), other = P::macro (0);
    p.setParam (knob, 0.7f);
    p.parameter (other).setValueNotifyingHost (0.4f); // the host
    REQUIRE (p.undo());
    CHECK (p.parameter (knob).getValue() == 0.5f);
    CHECK (p.parameter (other).getValue() == 0.4f);
    p.beginEdit(); p.parameter (other).setValueNotifyingHost (0.6f); p.endEdit(); // a click while automation runs
    CHECK (! p.canUndo());
    CHECK (p.canRedo());
}

TEST_CASE ("A project of the first format still opens the same", "[quick]")
{
    // Every value from 0 to 1, as version 1 wrote them.
    juce::String params;
    for (auto& [id, v] : std::map<std::string, double> { { "osc_a_level", 0.31 }, { "osc_a_unison", 0.4 }, { "lfo2_division", 9.0 / 13 }, { "env1_attack", 0.25 } }) params << (params.isEmpty() ? "" : ",") << "\"" << juce::String (id) << "\":" << v;
    const juce::String json = "{\"version\":1,\"name\":\"Old\",\"params\":{" + params + "}}";
    juce::MemoryOutputStream s;
    s.write ("HOUL", 4); s.writeInt (1); s.write ("JSON", 4); s.writeInt (int (json.getNumBytesAsUTF8())); s.write (json.toRawUTF8(), json.getNumBytesAsUTF8());
    Processor p;
    p.setStateInformation (s.getData(), int (s.getDataSize()));
    CHECK (p.patch().name == "Old");
    CHECK (p.parameter (P::osc (0, P::OscLevel)).getValue() == 0.31f);
    CHECK (p.parameter (P::osc (0, P::OscUnison)).info.toReal (p.parameter (P::osc (0, P::OscUnison)).getValue()) == 7);
    CHECK (p.parameter (P::lfo (1, P::LfoDivision)).getText (p.parameter (P::lfo (1, P::LfoDivision)).getValue(), 0) == "1/16");
    CHECK (p.parameter (P::env (0, P::EnvAttack)).getValue() == 0.25f);
}

TEST_CASE ("The plug-in's audio thread neither allocates nor locks, keyboard on screen included", "[quick]")
{
    Processor p;
    p.prepareToPlay (48000, 256);
    juce::AudioBuffer<float> b (2, 256);
    p.assign (20, P::macro (0));
    int found = 0;
    double loudest = 0;
    for (int i = 0; i < 200; ++i)
    {
        juce::MidiBuffer m;
        for (int k = 0; k < 6; ++k) m.addEvent (juce::MidiMessage::noteOn (1, 40 + (i + k) % 30, uint8_t (90)), k * 10);
        m.addEvent (juce::MidiMessage::controllerEvent (1, 20, i % 128), 99);
        if (i > 100) m.clear();
        if (i == 100) p.engine.reset();
        if (i == 120) p.keyboard.noteOn (1, 60, 0.9f);
        const int before = AudioThreadScope::violations();
        { const AudioThreadScope watched; p.processBlock (b, m); }
        found += AudioThreadScope::violations() - before;
        if (i > 125) loudest = std::max (loudest, analysis::level (b.getReadPointer (0), 256).peak);
    }
    CHECK (loudest > 0.01); // the key on screen is heard
    measure ("audio_thread_violations", found, "<=", 0, "");
}

TEST_CASE ("Values can be typed with units and note lengths", "[quick]")
{
    const auto real = [] (int i, const char* text, double bpm = 120) { float n = -1; const auto& p = registry()[size_t (i)]; return p.parse (text, n, bpm) ? p.toReal (n) : -999.0f; };
    using Catch::Approx;
    CHECK (real (P::osc (0, P::OscLevel), "-6 dB") == Approx (std::sqrt (0.5012f)).margin (1e-3)); // the level follows a square law
    CHECK (real (P::Amp, "-6 dB") == Approx (0.5012f).margin (1e-3));
    CHECK (real (P::osc (0, P::OscDetune), "-6 dB") == -999.0f);
    CHECK (real (P::MasterVolume, "-6 dB") == Approx (0.5012f).margin (1e-3));
    CHECK (real (P::env (0, P::EnvDecay), "1/8") == Approx (0.25f).margin (1e-4));
    CHECK (real (P::env (0, P::EnvDecay), "1/8", 60) == Approx (0.5f).margin (1e-4));
    CHECK (real (P::env (0, P::EnvDecay), "1/4t") == Approx (1 / 3.0f).margin (1e-4));
    CHECK (real (P::env (0, P::EnvDecay), "1/4 d") == Approx (0.75f).margin (1e-4));
    CHECK (real (P::env (0, P::EnvDecay), "2 bar") == Approx (4).margin (1e-3));
    CHECK (real (P::env (0, P::EnvDecay), "1/0") == -999.0f);
    CHECK (real (P::lfo (0, P::LfoRate), "1/4") == Approx (2).margin (1e-3));
    CHECK (real (P::lfo (0, P::LfoRate), "0.44 k") == Approx (100));
    CHECK (real (P::lfo (0, P::LfoDivision), "1/8") == 8);
}

TEST_CASE ("Editing while the audio runs on its own thread", "[quick]")
{
    // Mostly there for the thread sanitizer.
    Processor p;
    p.prepareToPlay (48000, 128);
    std::atomic<bool> stop { false }, finite { true };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> b (2, 128);
        for (int i = 0; ! stop; ++i)
        {
            juce::MidiBuffer m;
            if (i % 20 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 40 + i / 20 % 30, uint8_t (90)), 3);
            p.processBlock (b, m);
            if (! std::isfinite (b.getSample (0, 127))) finite = false;
        }
    });
    std::mt19937 g (1);
    for (int i = 0; i < 400; ++i)
    {
        switch (g() % 6)
        {
            case 0: p.addRoute (1 + int (g() % 20), P::osc (0, P::OscPosition), 0.3f); break;
            case 1: p.edit ([&] (Patch& s) { s.lfos[g() % 10].points[0].y = float (g() % 100) / 100; }); break;
            case 2: p.edit ([&] (Patch& s) { s.tables[0] = Wavetable::create ("t", std::vector<float> (size_t (kFrameSize) * (1 + g() % 3), 0.2f)); }); break;
            case 3: p.undo(); break;
            case 4: p.setParam (int (g() % P::Count), float (g() % 100) / 100); break;
            default: p.keyboard.noteOn (1, 60, 0.5f); p.keyboard.noteOff (1, 60, 0); p.engine.collect(); break;
        }
        juce::MemoryBlock m;
        if (i % 50 == 0) p.getStateInformation (m);
    }
    stop = true;
    audio.join();
    CHECK (finite);
}
