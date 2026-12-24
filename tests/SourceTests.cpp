#include "Helpers.h"
#include "plugin/Modules.h"
#include "state/SampleFile.h"
#include "state/State.h"
#include "ui/Editor.h"
#include <catch2/catch_approx.hpp>
#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif
using namespace luma;

#if ! JUCE_MAC
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); } // JUCE only offers it with modal loops
#endif
static void runMessages (const std::function<bool()>& done)
{
    for (int i = 0; i < 1000 && ! done(); ++i)
    {
#if JUCE_MAC
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
#else
        while (juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
        juce::Thread::sleep (5);
#endif
    }
}

static float real (Processor& p, int i) { auto& q = p.parameter (i); return q.info().toReal (q.getValue()); }
static void put (Processor& p, int i, float v) { p.setParam (i, p.parameter (i).info().toNorm (v)); }
static int kind (int o, int s) { return P::osc (o, P::warp (s, P::WarpKind)); }
static std::vector<float> sound (Processor& p)
{
    p.prepareToPlay (48000, 512);
    std::vector<float> y;
    juce::AudioBuffer<float> b (2, 512);
    for (int i = 0; i < 40; ++i)
    {
        juce::MidiBuffer m;
        if (i == 0) m.addEvent (juce::MidiMessage::noteOn (1, 50, juce::uint8 (100)), 0);
        { const AudioThreadScope watch; p.processBlock (b, m); }
        for (int c = 0; c < 2; ++c) y.insert (y.end(), b.getReadPointer (c), b.getReadPointer (c) + 512);
    }
    return y;
}
template <class T> static T* part (juce::Component& c, const std::function<bool (T&)>& f = [] (T&) { return true; })
{
    if (auto* x = dynamic_cast<T*> (&c); x && f (*x)) return x;
    for (auto* child : c.getChildren()) if (auto* x = part<T> (*child, f)) return x;
    return nullptr;
}

TEST_CASE ("State: the Remap curves and the noise come back, computed or from a file", "[quick]")
{
    Processor p;
    p.edit ([] (Patch& q) { q.remaps[3].points = { { 0, 0, 0 }, { 0.25f, 0.75f, 0.3f }, { 1, 1, 0 } }; q.noise = Sample::noise (2); });
    const auto reload = [&] (Processor& to) { juce::MemoryBlock d; p.getStateInformation (d); to.setStateInformation (d.getData(), int (d.getSize())); };
    { Processor q; reload (q); CHECK (q.patch().remaps == p.patch().remaps); CHECK (q.patch().noise == Sample::noise (2)); }

    // A file of another rate, in 32-bit float: what is loaded and what comes back are the same samples.
    const auto file = juce::File::createTempFile (".wav");
    {
        juce::AudioBuffer<float> b (2, 5000);
        for (int i = 0; i < 5000; ++i) { b.setSample (0, i, 0.7f * std::sin (0.05f * float (i))); b.setSample (1, i, 0.3f * std::cos (0.031f * float (i))); }
        std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
        auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (32000).withNumChannels (2).withBitsPerSample (32));
        REQUIRE (w); REQUIRE (w->writeFromAudioSampleBuffer (b, 0, 5000));
    }
    juce::String error;
    const auto s = state::loadSample (file, error);
    REQUIRE (s);
    CHECK (state::loadSample (file, error, 0.01) == nullptr); // too long
    CHECK (error.isNotEmpty());
    file.replaceWithText ("not a sound");
    CHECK (state::loadSample (file, error) == nullptr);
    file.deleteFile();
    p.edit ([&] (Patch& q) { q.noise = s; });
    Processor q; reload (q);
    const auto t = q.patch().noise;
    REQUIRE (t);
    CHECK (t->name() == s->name()); CHECK (t->rate() == 32000); REQUIRE (t->length() == 5000);
    int wrong = 0;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < 5000; ++i) wrong += t->channel (c)[i] != s->channel (c)[i];
    CHECK (wrong == 0);

    // Damaged: refused, whatever the length it claims.
    juce::MemoryBlock good;
    REQUIRE (state::encodeSample (*s, good));
    CHECK (state::decodeSample (good.getData(), good.getSize(), "x") != nullptr);
    CHECK (state::decodeSample (good.getData(), 7, "x") == nullptr);
    CHECK (state::decodeSample (good.getData(), 20, "x") == nullptr);
    auto forged = good;
    auto* length = static_cast<juce::uint8*> (forged.getData()) + 8 + 4 + 4 + 13; // the number of samples, in the first block of the file
    length[0] |= 0x0F; for (int i = 1; i < 5; ++i) length[i] = 0xFF;
    CHECK (state::decodeSample (forged.getData(), forged.getSize(), "x") == nullptr);
    // A rate that FLAC does not know.
    const auto odd = Sample::create ("odd", 705600.5, std::vector<float> (100, 0.5f), std::vector<float> (100, 0.25f));
    REQUIRE (state::encodeSample (*odd, good));
    const auto back = state::decodeSample (good.getData(), good.getSize(), "odd");
    REQUIRE (back);
    CHECK (back->rate() == 705600.5); CHECK (back->length() == 100);
}

TEST_CASE ("Swapping two oscillators takes the keys they play with them", "[quick]")
{
    Processor p;
    put (p, P::osc (1, P::OscOn), 1); put (p, P::osc (1, P::OscSemi), 12); put (p, P::osc (0, P::OscPhaseRandom), 0); put (p, P::osc (1, P::OscPhaseRandom), 0);
    for (bool low : { true, false }) // the note of the render is heard in one of the zones, then in the other
    {
        CAPTURE (low);
        const int cut = low ? 100 : 10; // A below, B above
        put (p, P::zone (0, P::ZoneKeyHigh), float (cut - 1)); put (p, P::zone (1, P::ZoneKeyLow), float (cut));
        const auto y = sound (p);
        module::swapOscs (p, 0, 1);
        CHECK (real (p, P::zone (1, P::ZoneKeyHigh)) == float (cut - 1)); CHECK (real (p, P::zone (0, P::ZoneKeyLow)) == float (cut));
        CHECK (real (p, P::zone (0, P::ZoneKeyHigh)) == 127); CHECK (real (p, P::zone (1, P::ZoneKeyLow)) == 0);
        CHECK (*std::max_element (y.begin(), y.end()) > 0.01f); CHECK (analysis::differenceDb (y, sound (p)) < -90);
        p.undo();
        CHECK (real (p, P::zone (0, P::ZoneKeyHigh)) == float (cut - 1)); CHECK (real (p, P::zone (1, P::ZoneKeyLow)) == float (cut));
    }
}

TEST_CASE ("Modules: copy, paste, initialise and swap, each in one step of undo", "[quick]")
{
    Processor p;
    put (p, P::osc (1, P::OscOn), 1); put (p, P::osc (0, P::OscSemi), 7); put (p, P::osc (0, P::OscPhaseRandom), 0); put (p, P::osc (1, P::OscPhaseRandom), 0); put (p, P::osc (1, P::OscPosition), 0.4f);
    put (p, kind (0, 0), WarpMode::Fm + NodeB); put (p, P::osc (0, P::OscWarp1Amount), 0.3f); put (p, kind (0, 1), WarpMode::Remap1); put (p, P::osc (0, P::OscWarp2Amount), 0.6f);
    put (p, kind (1, 0), WarpMode::Pd + NodeB); put (p, P::osc (1, P::OscWarp1Amount), 0.2f);
    p.edit ([] (Patch& q) { q.remaps[1].points = { { 0, 0, 0 }, { 0.5f, 0.2f, 0 }, { 1, 1, 0 } }; });
    p.addRoute (Source::Env1 + 1, P::osc (0, P::OscLevel), -0.3f); p.addRoute (Source::OscA, P::osc (1, P::OscPan), 0.4f);
    p.edit ([] (Patch& q)
    {
        auto c = std::make_shared<Clip> (*q.score.clips[3]);
        for (int t : { P::osc (0, P::OscLevel), P::strip (1, 0), int (P::ArpOn), int (Lane::Expression1), P::osc (0, P::OscWarp1Amount), P::osc (0, P::OscWarp2Amount) }) { Lane l; l.target = t; l.points = { { 0, 0.5f } }; c->lanes.push_back (l); }
        q.score.clips[3] = c;
    });

    put (p, P::zone (0, P::ZoneKeyLow), 20); put (p, P::zone (0, P::ZoneVelHigh), 126); put (p, P::zone (1, P::ZoneKeyHigh), 110); put (p, P::zone (1, P::ZoneVelLow), 2);

    const auto before = p.sound();
    const auto y = sound (p);
    module::swapOscs (p, 0, 1);
    CHECK (int (real (p, kind (1, 0))) == WarpMode::Fm + NodeA);
    CHECK (int (real (p, kind (0, 0))) == WarpMode::Pd + NodeA);
    CHECK (p.patch().routes[0].dest == P::osc (1, P::OscLevel));
    CHECK (p.patch().routes[1].source == Source::OscB);
    std::vector<int> lanes; for (auto& l : p.patch().score.clips[3]->lanes) lanes.push_back (l.target);
    CHECK (lanes == std::vector<int> { P::osc (1, P::OscLevel), P::strip (0, 0), int (P::ArpOn), int (Lane::Expression1), P::osc (1, P::OscWarp1Amount), P::osc (1, P::OscWarp2Amount) }); // the automations of the clips too
    CHECK (analysis::differenceDb (y, sound (p)) < -90); // the same sound, the names have changed
    p.undo();
    CHECK (p.sound().values == before.values); CHECK (p.patch() == before.patch);

    module::swapWarps (p, 0);
    CHECK (int (real (p, kind (0, 1))) == WarpMode::Fm + NodeB);
    CHECK (p.patch().remaps[0] == before.patch.remaps[1]);
    CHECK (p.patch().score.clips[3]->lanes[4].target == P::osc (0, P::OscWarp2Amount)); CHECK (p.patch().score.clips[3]->lanes[5].target == P::osc (0, P::OscWarp1Amount));
    module::swapWarps (p, 0);
    auto twice = p.patch(); // its clip was written anew: the same in content
    REQUIRE (*twice.score.clips[3] == *before.patch.score.clips[3]); twice.score.clips[3] = before.patch.score.clips[3];
    CHECK (p.sound().values == before.values); CHECK (twice == before.patch);
    p.undo(); p.undo();
    CHECK (p.patch() == before.patch);

    // A, modulated by B, copied onto B: B modulated by A.
    const auto a = module::copy (p, 0);
    module::paste (p, 1, a, false);
    CHECK (real (p, P::osc (1, P::OscSemi)) == 7);
    CHECK (int (real (p, kind (1, 0))) == WarpMode::Fm + NodeA);
    CHECK (p.patch().routes[1] == before.patch.routes[1]); // the modulations of B stay
    CHECK_FALSE (p.patch().routes[2].used());
    p.undo();
    CHECK (p.sound().values == before.values); CHECK (p.patch() == before.patch);
    module::paste (p, 1, a, true);
    int lines = 0, level = 0;
    for (auto& r : p.patch().routes) if (r.used()) { ++lines; level += r.dest == P::osc (1, P::OscLevel) && r.source == Source::Env1 + 1; }
    CHECK (lines == 2); CHECK (level == 1);
    p.undo();
    CHECK (p.sound().values == before.values); CHECK (p.patch() == before.patch);

    module::paste (p, module::Sub, a, true); // another kind: nothing
    CHECK (p.sound().values == before.values);
    module::initialise (p, 0);
    const Patch fresh;
    CHECK (real (p, P::osc (0, P::OscSemi)) == 0); CHECK (int (real (p, kind (0, 0))) == 0);
    CHECK (p.patch().remaps[1] == fresh.remaps[1]); CHECK_FALSE (p.patch().routes[0].used());
    p.undo();
    CHECK (p.sound().values == before.values); CHECK (p.patch() == before.patch);

    // The others, one of each kind: a copy lands on its sibling.
    for (const auto& [from, to] : { std::pair (int (module::Filter1), int (module::Filter2)), std::pair (int (module::Env1), module::Env1 + 2), std::pair (int (module::Lfo1), module::Lfo1 + 9) })
    {
        p.setParam (module::first (from) + 2, 0.77f);
        module::paste (p, to, module::copy (p, from), true);
        for (int i = 0; i < module::size (from); ++i) CHECK (p.parameter (module::first (to) + i).getValue() == p.parameter (module::first (from) + i).getValue());
    }
    // An initialised module that was on stays on.
    put (p, P::sub (P::SubOn), 1); put (p, P::sub (P::SubPan), 0.5f);
    module::initialise (p, module::Sub);
    CHECK (real (p, P::sub (P::SubOn)) == 1); CHECK (real (p, P::sub (P::SubPan)) == 0);
}

TEST_CASE ("Oscillator page: warps, tuning, sub and noise panels", "[quick]")
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("osc"); editor.frame();
    const auto knob = [&] (int i) { return part<Floater> (editor.content, [i] (Floater& f) { return f.dropParam() == i; }); };
    const auto image = [&] { editor.frame(); auto* w = part<WaveView> (editor.content); return w->createComponentSnapshot (w->getLocalBounds()); };
    const auto differ = [] (const juce::Image& a, const juce::Image& b) { int n = 0; for (int y = 0; y < a.getHeight(); ++y) for (int x = 0; x < a.getWidth(); ++x) n += a.getPixelAt (x, y) != b.getPixelAt (x, y); return n; };

    // The knobs follow the tuning mode.
    for (int mode = 0; mode < 3; ++mode)
    {
        put (p, P::osc (0, P::OscTuning), float (mode)); editor.frame();
        CHECK (knob (P::osc (0, P::OscOctave))->isVisible() == (mode == 0));
        CHECK (knob (P::osc (0, P::OscHarmonic))->isVisible() == (mode == 1));
        CHECK (knob (P::osc (0, P::OscRatioUp))->isVisible() == (mode == 2));
    }
    // A mode is chosen with the amount where it starts, in one step; the display follows.
    auto* slot = part<WarpSlot> (editor.content);
    REQUIRE (slot != nullptr);
    const auto plain = image();
    slot->choose (WarpMode::Bend); editor.frame();
    CHECK (real (p, P::osc (0, P::OscWarp1Amount)) == Catch::Approx (0.5f));
    put (p, P::osc (0, P::OscWarp1Amount), 0.9f);
    const auto bent = image();
    CHECK (differ (plain, bent) > 100);
    slot->choose (WarpMode::Remap1); editor.frame();
    auto* curve = part<Push> (*slot, [] (Push& b) { return b.getButtonText() == "Curve"; });
    CHECK (curve->isVisible());
    put (p, P::osc (0, P::OscWarp1Amount), 1);
    const auto straight = image();
    curve->onClick();
    auto* drawing = part<ShapeEditor> (editor.content, [] (ShapeEditor& x) { return x.getWidth() == 220 && x.getHeight() == 180; });
    CHECK (drawing != nullptr);
    p.edit ([] (Patch& q) { q.remaps[0].points = { { 0, 0, 0 }, { 0.3f, 0.9f, 0 }, { 1, 1, 0 } }; });
    CHECK (differ (straight, image()) > 100);
    slot->choose (WarpMode::LowPass); editor.frame();
    CHECK_FALSE (curve->isVisible());
    CHECK (knob (P::osc (0, P::OscWarp1Var))->isVisible());

    // An oscillator dropped onto another one.
    put (p, P::osc (0, P::OscSemi), 5);
    auto* grip = part<ModuleButton> (*part<OscPanel> (editor.content));
    auto* target = part<OscPanel> (editor.content, [] (OscPanel& o) { return o.module() == module::OscC; });
    const auto at = grip->getLocalPoint (target, juce::Point<float> (60, 200));
    const auto event = [&] (juce::Point<float> q) { const auto now = juce::Time::getCurrentTime(); return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), q, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, grip, grip, now, { 5, 5 }, now, 1, true); };
    static_cast<juce::Component*> (grip)->mouseDown (event ({ 5, 5 })); grip->mouseDrag (event (at));
    CHECK (editor.content.ui.moduleTarget == module::OscC);
    grip->mouseUp (event (at));
    CHECK (editor.content.ui.moduleTarget == -1);
    CHECK (real (p, P::osc (2, P::OscSemi)) == 5);

    // The noise of a file, loaded in the background.
    const auto file = juce::File::createTempFile (".wav");
    {
        juce::AudioBuffer<float> b (1, 1000); b.clear(); b.setSample (0, 10, 0.5f);
        std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
        auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (w); w->writeFromAudioSampleBuffer (b, 0, 1000);
    }
    auto* noise = part<NoisePanel> (editor.content);
    const juce::StringArray files { file.getFullPathName() };
    REQUIRE (noise->isInterestedInFileDrag (files));
    noise->filesDropped (files, 5, 5);
    runMessages ([&] { return p.patch().noise->length() == 1000; });
    CHECK (p.patch().noise->length() == 1000);
    file.deleteFile();
}
