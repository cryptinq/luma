#include "AudioThread.h"
#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include "plugin/Processor.h"
#include "ui/Editor.h"
#include "ui/Mixer.h"
#include "ui/Movement.h"
#include "state/TableFile.h"
#include "UserFolder.h"
using namespace luma;

TEST_CASE ("Editor: opens at its normal size, then remembers the one that was chosen", "[quick]")
{
    Processor p;
    { std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); CHECK (e->getWidth() == Content::width); e->setSize (1500, 950); }
    { std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); CHECK (e->getWidth() == 1500); }
    juce::MemoryBlock state;
    p.getStateInformation (state);
    Processor other;
    other.setStateInformation (state.getData(), int (state.getSize()));
    std::unique_ptr<juce::AudioProcessorEditor> e (other.createEditor());
    CHECK (e->getWidth() == 1500);
}

static void sound (Processor& p)
{
    p.prepareToPlay (48000, 512);
    juce::AudioBuffer<float> b (2, 512);
    const int before = AudioThreadScope::violations();
    for (int i = 0; i < 20; ++i) { juce::MidiBuffer m; if (i == 0) m.addEvent (juce::MidiMessage::noteOn (1, 50, juce::uint8 (100)), 0); { const AudioThreadScope scope; p.processBlock (b, m); } CHECK (std::isfinite (b.getMagnitude (0, 512))); }
    CHECK (AudioThreadScope::violations() == before);
}
static juce::Component* findControl (juce::Component& c, int param)
{
    if (auto* f = dynamic_cast<Floater*> (&c); f && f->dropParam() == param) return f;
    for (auto* child : c.getChildren()) if (auto* f = findControl (*child, param)) return f;
    return nullptr;
}
static void mouse (juce::Component& c, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = {})
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    mods = mods.withFlags (juce::ModifierKeys::leftButtonModifier);
    const auto e = [&] (juce::Point<float> p) { return juce::MouseEvent (source, p, mods, 0, 0, 0, 0, 0, &c, &c, now, from, now, 1, p != from); };
    c.mouseDown (e (from)); c.mouseDrag (e (to)); c.mouseUp (e (to));
}

TEST_CASE ("Editor: every page opens, and dropping a modulator on a control creates the line", "[quick]")
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    for (const char* page : { "osc", "mix", "fx", "arp", "clip", "matrix", "global" }) { REQUIRE (editor.content.showPage (page)); editor.frame(); e->createComponentSnapshot (e->getLocalBounds()); }
    for (int s = Source::Env1; s <= Source::Lfo10; ++s) { editor.content.showModulator (s); editor.frame(); }
    editor.content.showPage ("osc");

    const int target = P::osc (0, P::OscCoarse);
    auto* knob = findControl (editor.content, target);
    REQUIRE (knob != nullptr);
    auto& ui = editor.content.ui;
    const auto middle = editor.content.getLocalPoint (knob, knob->getLocalBounds().getCentre());
    ui.dragStart (Source::Lfo1 + 1);
    ui.dragEnd (middle);
    REQUIRE (ui.routesTo (target).size() == 1);
    CHECK (p.patch().routes[0].source == Source::Lfo1 + 1);
    ui.dragStart (Source::Lfo1); ui.dragEnd ({ 700, 20 }); // nowhere
    CHECK (ui.countFrom (Source::Lfo1) == 0);

    // The knob: vertical drag, then its band with and without Alt.
    auto& f = dynamic_cast<Floater&> (*knob);
    const auto d = f.disc();
    mouse (f, d.getCentre(), d.getCentre().translated (0, -40));
    CHECK (p.parameter (target).getValue() == Catch::Approx (0.7f).margin (0.01));
    const juce::Point<float> rim (d.getRight() + 2, d.getCentreY());
    const float before = p.parameter (P::matrix (0)).getValue();
    mouse (f, rim, rim.translated (0, -20));
    CHECK (p.parameter (P::matrix (0)).getValue() == Catch::Approx (before + 0.1f).margin (0.01));
    mouse (f, rim, rim.translated (0, -5), juce::ModifierKeys::altModifier);
    CHECK (p.patch().routes[0].bipolar);
    p.undo(); CHECK (! p.patch().routes[0].bipolar);
    p.undo(); CHECK (p.parameter (P::matrix (0)).getValue() == before);
    p.undo(); CHECK (p.parameter (target).getValue() == Catch::Approx (0.5f));
    p.undo(); CHECK (! p.patch().routes[0].used());
    CHECK (! p.canUndo());
}

TEST_CASE ("Curve editor: a drawn point is one step of undo, order is kept", "[quick]")
{
    Processor p;
    juce::Component root;
    Ui ui (p, root);
    ShapeEditor s (ui, [&] { return p.patch().lfos[0]; }, [&] (const Shape& v) { p.edit ([&] (Patch& q) { q.lfos[0] = v; }); });
    s.setSize (814, 214); // 800 x 200 inside its margins
    ui.tick();
    const auto at = [] (float x, float y) { return juce::Point<float> (7 + x * 800, 7 + (1 - y) * 200); };
    mouse (s, at (0.5f, 1), at (0.75f, 0.4f));
    CHECK (p.patch().lfos[0].points[1].x == Catch::Approx (0.75f));
    CHECK (p.patch().lfos[0].points[1].y == Catch::Approx (0.4f).margin (0.01));
    mouse (s, at (0.75f, 0.4f), at (1.5f, 0.4f));
    CHECK (p.patch().lfos[0].points[1].x == 1);
    p.undo(); p.undo();
    CHECK (p.patch().lfos[0] == Shape());
    CHECK (! p.canUndo());
    s.tool = ShapeEditor::Step;
    for (int i = 0; i < 40; ++i) mouse (s, at (0.05f, 0.75f), at (0.95f, 0.25f));
    const auto drawn = p.patch().lfos[0];
    CHECK (drawn.points.size() < 12);
    CHECK (drawn.at (0.06f) == Catch::Approx (0.75f));
    CHECK (drawn.at (0.93f) == Catch::Approx (0.25f));
}

TEST_CASE ("Editor: closing it in the middle of a gesture, or with a curve open, leaves nothing behind", "[quick]")
{
    Processor p;
    struct Listener final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++open; ++count; }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { --open; }
        int open = 0, count = 0;
    } host;
    p.addListener (&host);
    const auto press = [] (juce::Component& c, juce::Point<float> at, juce::ModifierKeys m)
    {
        const auto now = juce::Time::getCurrentTime();
        c.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, m, 0, 0, 0, 0, 0, &c, &c, now, at, now, 1, false));
    };
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        auto& c = dynamic_cast<Editor&> (*e).content;
        auto* knob = findControl (c, P::osc (0, P::OscCoarse));
        press (*knob, dynamic_cast<Floater&> (*knob).disc().getCentre(), juce::ModifierKeys::leftButtonModifier);
        CHECK (host.open == 1);
        auto editor = std::make_unique<ShapeEditor> (c.ui, [] { return Shape(); }, [] (const Shape&) {});
        editor->setSize (200, 160);
        c.ui.showPopup (std::move (editor), { 300, 300, 20, 20 });
        c.ui.typeValue (P::Amp, *knob, knob->getLocalBounds());
    }
    CHECK (host.open == 0);
    p.setParam (P::macro (0), 0.3f);
    CHECK (p.canUndo()); // the recording has not stopped

    // Every way of dragging tells the host where the gesture starts and ends.
    host.count = 0;
    juce::Component root;
    Ui ui (p, root);
    WaveView w (ui, 0);
    w.setSize (200, 100);
    mouse (w, { 50, 50 }, { 50, 30 });
    EnvEditor v (ui, 0);
    v.setSize (400, 150);
    p.setParam (P::env (0, P::EnvDecay), 0.4f);
    const int before = host.count;
    for (float x = 5; x < 395; x += 5) mouse (v, { x, 10 }, { x + 10, 30 });
    CHECK (host.count > before);
    CHECK (host.open == 0);
    mouse (w, { 50, 50 }, { 50, 50 }, juce::ModifierKeys::commandModifier);
    CHECK (p.parameter (P::osc (0, P::OscPosition)).getValue() == 0);
    p.removeListener (&host);
}

template <class T> static T* findPart (juce::Component& c, const std::function<bool (T&)>& wanted)
{
    if (auto* t = dynamic_cast<T*> (&c); t && wanted (*t)) return t;
    for (auto* child : c.getChildren()) if (auto* t = findPart<T> (*child, wanted)) return t;
    return nullptr;
}

TEST_CASE ("Filter panel: types, curve, sources and the drawn path do what they show", "[quick]")
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("osc"); editor.frame();
    const auto real = [&] (int i) { auto& q = p.parameter (i); return q.info().toReal (q.getValue()); };
    for (int f = 0; f < 2; ++f)
    {
        auto* panel = findPart<FilterPanel> (editor.content, [&] (FilterPanel& x) { return findControl (x, P::filter (f, P::FltRes)) != nullptr; });
        REQUIRE (panel != nullptr);
        const auto press = [&] (const char* text)
        {
            auto* b = findPart<juce::Button> (*panel, [&] (juce::Button& x) { return x.getButtonText() == text; });
            REQUIRE (b != nullptr);
            REQUIRE (b->onClick != nullptr);
            b->onClick(); editor.frame();
        };
        const int count = int (filterTypes().size()), type = P::filter (f, P::FltType);
        const int first = int (real (type));
        press (">"); CHECK (int (real (type)) == (first + 1) % count);
        CHECK (real (P::filter (f, P::FltVar)) == Catch::Approx (filterTypes()[size_t ((first + 1) % count)].varDefault));
        press ("<"); press ("<"); CHECK (int (real (type)) == (first + count - 1) % count); // around the end
        p.undo(); CHECK (int (real (type)) == first); // the type and its control: one step
        editor.frame();

        auto* view = findPart<FilterView> (*panel, [] (FilterView&) { return true; });
        REQUIRE (view != nullptr);
        const float w = float (view->getWidth()), h = float (view->getHeight());
        const float cut = p.parameter (P::filter (f, P::FltCutoff)).getValue(), res = p.parameter (P::filter (f, P::FltRes)).getValue();
        mouse (*view, { w / 2, h / 2 }, { w / 2 - w / 4, h / 2 - h / 4 });
        CHECK (p.parameter (P::filter (f, P::FltCutoff)).getValue() == Catch::Approx (cut - 0.25f).margin (0.02));
        CHECK (p.parameter (P::filter (f, P::FltRes)).getValue() == Catch::Approx (res + 0.25f).margin (0.02));
    }

    // A, B, C, Sub and Noise: every combination of the two filters, from the buttons.
    for (int o = 0; o < P::numSources; ++o)
        for (int f : { 0, 1, 0, 1 })
        {
            auto* panel = findPart<FilterPanel> (editor.content, [&] (FilterPanel& x) { return findControl (x, P::filter (f, P::FltRes)) != nullptr; });
            auto* other = findPart<FilterPanel> (editor.content, [&] (FilterPanel& x) { return findControl (x, P::filter (1 - f, P::FltRes)) != nullptr; });
            const auto button = [&] (FilterPanel* x) { return findPart<Push> (*x, [&] (Push& b) { return b.getButtonText() == juce::String::charToString (juce::juce_wchar ("ABCSN"[o])); }); };
            const bool here = button (panel)->selected, there = button (other)->selected;
            button (panel)->onClick(); editor.frame();
            CAPTURE (o, f, here, there);
            CHECK (button (panel)->selected == ! here);
            CHECK (button (other)->selected == there);
        }

    auto* path = findPart<PathView> (editor.content, [] (PathView&) { return true; });
    REQUIRE (path != nullptr);
    const auto click = [&] (float x, float y) { const juce::Point<float> at (x * float (path->getWidth()), y * float (path->getHeight())); mouse (*path, at, at); editor.frame(); };
    const auto flips = [&] (int param, float x, float y)
    {
        const float before = p.parameter (param).getValue();
        click (x, y); CHECK (p.parameter (param).getValue() == 1 - before);
        click (x, y); CHECK (p.parameter (param).getValue() == before);
    };
    for (int o = 0; o < P::numOscs; ++o) flips (P::osc (o, P::OscOn), 40.0f / float (path->getWidth()), (float (o) + 0.5f) / 3);
    for (int s : { 3, 4 }) flips (P::sourceOn (s), 100.0f / float (path->getWidth()), float (s - 2) / 3);
    flips (P::filter (0, P::FltOn), 0.3f, 0.5f);
    flips (P::filter (1, P::FltOn), 0.55f, 0.5f);
    flips (P::FilterSeries, 0.27f + 0.5f * (0.25f + 84.0f / float (path->getWidth())), 0.5f);
}

TEST_CASE ("Effects page: added, set, moved, copied, removed, and each step undone", "[quick]")
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("fx"); editor.frame();
    auto* page = findPart<FxPage> (editor.content, [] (FxPage&) { return true; });
    REQUIRE (page != nullptr);
    const auto rack = [&] { std::vector<int> t; const auto q = p.patch(); for (int s : q.fx.racks[0]) t.push_back (q.fx.slots[size_t (s)].type); return t; };
    const auto panel = [&] (int slot) { return findPart<EffectPanel> (*page, [&] (EffectPanel& x) { return x.slot == slot; }); };
    const auto empty = p.patch();

    // Every module: its panel opens, each of its knobs moves its own parameter, whatever the choices.
    for (int t = 0; t < FxKind::Count; ++t)
    {
        const int slot = module::addEffect (p, 0, t);
        REQUIRE (slot == 0);
        editor.frame();
        REQUIRE (panel (slot) != nullptr);
        CHECK (panel (slot)->type == t);
        const auto& list = fxTypes()[size_t (t)].params;
        for (int k = 0; k < int (list.size()); ++k)
        {
            const int d = P::fx (slot, P::FxFirst + k);
            CHECK (p.parameter (d).getValue() == Catch::Approx (list[size_t (k)].defaultNorm()));
            if (list[size_t (k)].discrete()) for (int v = 0; v < p.parameter (d).getNumSteps(); ++v) { p.setParam (d, float (v) / float (p.parameter (d).getNumSteps() - 1)); editor.frame(); }
            else if (auto* knob = findControl (*page, d))
            {
                const auto c = dynamic_cast<Floater&> (*knob).disc().getCentre();
                const float before = p.parameter (d).getValue();
                mouse (*knob, c, c.translated (0, before > 0.5f ? 30.0f : -30.0f));
                CAPTURE (fxTypes()[size_t (t)].id, list[size_t (k)].id);
                CHECK (std::fabs (p.parameter (d).getValue() - before) > 0.05f);
            }
            CHECK (p.parameter (d).getName (200).contains (juce::String (list[size_t (k)].name)));
        }
        e->createComponentSnapshot (e->getLocalBounds());
        while (p.canUndo()) p.undo();
        CHECK (p.patch() == empty);
        editor.frame();
        CHECK (panel (slot) == nullptr);
    }

    for (int t : { 0, 4, 6 }) module::addEffect (p, 0, t);
    p.addRoute (Source::Lfo1, P::fx (1, P::FxFirst + int (FxP::DelayFeedback)), 0.3f);
    p.setParam (P::fx (1, P::FxFirst + int (FxP::DelayFeedback)), 0.77f);
    CHECK (rack() == std::vector<int> { 0, 4, 6 });
    // Moved: its settings and its modulation go with it.
    module::moveEffect (p, 1, 0, 0); CHECK (rack() == std::vector<int> { 4, 0, 6 });
    module::moveEffect (p, 1, 0, 3); CHECK (rack() == std::vector<int> { 0, 6, 4 });
    CHECK (p.parameter (P::fx (1, P::FxFirst + int (FxP::DelayFeedback))).getValue() == 0.77f);
    const int twin = module::duplicateEffect (p, 1);
    REQUIRE (twin == 3);
    CHECK (rack() == std::vector<int> { 0, 6, 4, 4 });
    CHECK (p.parameter (P::fx (3, P::FxFirst + int (FxP::DelayFeedback))).getValue() == 0.77f);
    CHECK (p.patch().routes[1].dest == P::fx (3, P::FxFirst + int (FxP::DelayFeedback)));
    module::removeEffect (p, 1);
    CHECK (rack() == std::vector<int> { 0, 6, 4 }); CHECK (! p.patch().routes[0].used());
    p.undo(); CHECK (rack() == std::vector<int> { 0, 6, 4, 4 }); CHECK (p.patch().routes[0].used()); CHECK (p.parameter (P::fx (1, P::FxFirst + int (FxP::DelayFeedback))).getValue() == 0.77f);
    p.undo(); CHECK (rack() == std::vector<int> { 0, 6, 4 });

    // By dragging in the list: the first one, below the second.
    editor.frame();
    auto* row = findPart<juce::Component> (*page, [] (juce::Component& c) { return c.getTitle().startsWith ("Distortion, in"); });
    REQUIRE (row != nullptr);
    mouse (*row, { 60, 12 }, { 60, 60 });
    CHECK (rack() == std::vector<int> { 6, 0, 4 });
    editor.frame();
    row = findPart<juce::Component> (*page, [] (juce::Component& c) { return c.getTitle().startsWith ("Distortion, in"); });
    row->keyPressed (juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::altModifier, 0));
    CHECK (rack() == std::vector<int> { 0, 6, 4 });

    // Everything comes back from the state, in a new instance.
    p.edit ([] (Patch& q) { q.fx.slots[0].curves[1].points = { { 0, 0.5f, 0 }, { 1, 1, 0 } }; });
    juce::MemoryBlock d; p.getStateInformation (d);
    Processor q; q.setStateInformation (d.getData(), int (d.getSize()));
    CHECK (q.patch().fx == p.patch().fx);
    for (int i = 0; i < P::Count; ++i) if (p.parameter (i).used()) CHECK (q.parameter (i).getValue() == p.parameter (i).getValue());

    // A word missing in the saved text, or something else in its place: read as well as possible, never a crash.
    int broken = 0;
    for (const char* key : { "\"curves\"", "\"effects\"", "\"racks\"", "\"slot\"", "\"type\"", "\"distortion\"", "[1", "[[" })
    {
        auto bad = d;
        const std::string_view all (static_cast<const char*> (d.getData()), d.getSize());
        for (size_t at = all.find (key); at != all.npos; at = all.find (key, at + 1), ++broken) static_cast<char*> (bad.getData())[at + 1] = key[0] == '[' ? '9' : 'X';
        Processor r; r.setStateInformation (bad.getData(), int (bad.getSize()));
        sound (r);
    }
    CHECK (broken >= 8);

    // As many as there is room for, and no more.
    while (module::addEffect (p, 0, FxKind::Eq) >= 0) {}
    CHECK (rack().size() == size_t (kFxSlots));
    editor.frame(); e->createComponentSnapshot (e->getLocalBounds());
}

TEST_CASE ("A drawn curve being edited closes with its effect", "[quick]")
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("fx");
    REQUIRE (module::addEffect (p, 0, FxKind::Drive) == 0);
    editor.frame();
    p.setParam (P::fx (0, P::FxFirst + int (FxP::DriveShape)), 1);
    editor.frame();
    auto* b = findPart<Push> (editor.content, [] (Push& x) { return x.getButtonText() == "Curve 2"; });
    REQUIRE (b != nullptr);
    b->onClick(); editor.frame();
    const auto open = [&] { return findPart<juce::CallOutBox> (editor.content, [] (juce::CallOutBox&) { return true; }) != nullptr; };
    CHECK (open());
    while (p.canUndo()) p.undo();
    editor.frame(); editor.frame();
    CHECK_FALSE (open());
}

TEST_CASE ("The displays of the effects follow the sound", "[quick]")
{
    // With the audio running: each view then reads the engine. Under ASan, this also checks what they write.
    for (int t = 0; t < FxKind::Count; ++t)
    {
        CAPTURE (fxTypes()[size_t (t)].id);
        Processor p;
        const int slot = module::addEffect (p, 0, t);
        p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        auto& editor = dynamic_cast<Editor&> (*e);
        editor.content.showPage ("fx");
        juce::AudioBuffer<float> b (2, 512);
        const auto run = [&] (int blocks, bool note)
        {
            for (int i = 0; i < blocks; ++i)
            {
                juce::MidiBuffer m;
                if (note && i == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48, juce::uint8 (120)), 0);
                const int before = AudioThreadScope::violations();
                { const AudioThreadScope scope; p.processBlock (b, m); }
                CHECK (AudioThreadScope::violations() == before);
                editor.frame();
            }
        };
        run (12, false);
        auto* panel = findPart<EffectPanel> (editor.content, [&] (EffectPanel& x) { return x.slot == slot; });
        REQUIRE (panel != nullptr);
        const auto quiet = panel->createComponentSnapshot (panel->getLocalBounds());
        run (40, true);
        const auto loud = panel->createComponentSnapshot (panel->getLocalBounds());
        int changed = 0;
        for (int y = 0; y < quiet.getHeight(); ++y) for (int x = 0; x < quiet.getWidth(); ++x) changed += quiet.getPixelAt (x, y) != loud.getPixelAt (x, y);
        if (t == FxKind::Eq || t == FxKind::Compressor) CHECK (changed > 200); // its spectrum, its reduction
    }
}

TEST_CASE ("Mixer page: every control moves its own parameter, and racks open from there", "[quick]")
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    CHECK (editor.content.showPage ("mix")); editor.frame();
    auto* page = findPart<MixPage> (editor.content, [] (MixPage&) { return true; });
    REQUIRE (page != nullptr);
    std::vector<int> knobs, choices;
    for (int s = 0; s < P::numStrips; ++s) { for (int k : { int (P::StripBus1), int (P::StripBus2), int (P::StripAmount), int (P::StripDirect) }) knobs.push_back (P::strip (s, k)); choices.push_back (P::strip (s, P::StripOut)); }
    for (int s = 0; s < P::numSources; ++s) knobs.push_back (P::sourceBalance (s));
    for (int m = 0; m < 4; ++m) for (int k : { int (P::MixPan), int (P::MixLevel) }) knobs.push_back (P::mixStrip (m, k));
    for (int f = 0; f < P::numFilters; ++f) { knobs.push_back (P::filterPan (f)); knobs.push_back (P::filter (f, P::FltLevel)); }
    for (int o = 0; o < P::numOscs; ++o) { knobs.push_back (P::osc (o, P::OscPan)); knobs.push_back (P::osc (o, P::OscLevel)); }
    choices.push_back (P::busOut (0)); choices.push_back (P::busOut (1));
    for (int d : knobs)
    {
        CAPTURE (registry()[size_t (d)].id);
        auto* knob = dynamic_cast<Floater*> (findControl (*page, d));
        REQUIRE (knob != nullptr);
        const auto c = knob->disc().getCentre();
        const float before = p.parameter (d).getValue();
        mouse (*knob, c, c.translated (0, before > 0.5f ? 30.0f : -30.0f));
        CHECK (std::fabs (p.parameter (d).getValue() - before) > 0.05f);
    }
    for (int d : choices) { CAPTURE (registry()[size_t (d)].id); auto* c = findPart<Choice> (*page, [&] (Choice& x) { return x.dropParam() == d; }); REQUIRE (c != nullptr); const float before = p.parameter (d).getValue(); c->keyPressed (juce::KeyPress (juce::KeyPress::downKey)); CHECK (p.parameter (d).getValue() != before); }
    int mutes = 0;
    for (auto* strip : page->getChildren())
        if (auto* m = findPart<Switch> (*strip, [] (Switch& s) { return s.getButtonText() == "M"; })) { m->triggerClick(); ++mutes; }
    CHECK (mutes == P::numStrips + 4);
    editor.frame();

    // As many effects as a rack can hold are all there.
    for (int i = 0; i < 20; ++i) REQUIRE (module::addEffect (p, 2, FxKind::Eq) >= 0);
    editor.frame();
    int listed = 0;
    std::function<void (juce::Component&)> count = [&] (juce::Component& c) { if (auto* s = dynamic_cast<Switch*> (&c); s && s->getButtonText() == "EQ" && s->getHeight() > 10) ++listed; for (auto* k : c.getChildren()) count (*k); };
    count (*page); CHECK (listed == 20);
    while (p.patch().fx.racks[2].size() > 0) module::removeEffect (p, p.patch().fx.racks[2][0]);

    // The effects of a mix are listed in its strip, those of the lanes too.
    REQUIRE (module::addEffect (p, 1, FxKind::SplitLowHigh) == 0);
    REQUIRE (module::addEffect (p, { 1, 0, 1 }, FxKind::Reverb) == 1);
    editor.frame();
    auto* bus = findPart<juce::Component> (*page, [] (juce::Component& c) { return c.getTitle() == "Bus 1"; });
    REQUIRE (bus != nullptr);
    for (int t : { int (FxKind::SplitLowHigh), int (FxKind::Reverb) }) CHECK (findPart<Switch> (*bus, [&] (Switch& x) { return x.getButtonText() == fxTypes()[size_t (t)].name; }) != nullptr);
    findPart<Push> (*bus, [] (Push& b) { return b.getButtonText() == "Effects"; })->onClick();
    editor.frame();
    auto* fx = findPart<FxPage> (editor.content, [] (FxPage&) { return true; });
    REQUIRE (fx != nullptr); CHECK (fx->isShowing() == e->isShowing()); CHECK (fx->isVisible());
    CHECK (findPart<EffectPanel> (*fx, [] (EffectPanel& x) { return x.slot == 1; }) != nullptr);
    e->createComponentSnapshot (e->getLocalBounds());
}

TEST_CASE ("Racks and lanes: modules go from one to the other by dragging", "[quick]")
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("fx"); editor.frame();
    auto* page = findPart<FxPage> (editor.content, [] (FxPage&) { return true; });
    REQUIRE (page != nullptr);
    module::addEffect (p, 0, FxKind::Drive); module::addEffect (p, 0, FxKind::SplitThree); module::addEffect (p, 0, FxKind::Reverb);
    const auto lanes = [&] { const auto q = p.patch(); return q.fx.slots[1].lanes; };
    const auto rack = [&] { const auto q = p.patch(); return q.fx.racks[0]; };
    const auto row = [&] (const juce::String& title) { editor.frame(); auto* r = findPart<juce::Component> (*page, [&] (juce::Component& c) { return c.getTitle() == title; }); REQUIRE (r != nullptr); return r; };
    using V = std::vector<int>;
    // Rows: Distortion 0, splitter 1, Low 2, Mid 3, High 4, Reverb 5; 30 pixels each.
    auto* r = row ("Reverb, in the rack");
    mouse (*r, { 60, 15 }, { 60, 15 - 45 });        // under Mid
    CHECK (rack() == V { 0, 1 }); CHECK (lanes()[1] == V { 2 });
    r = row ("Distortion, in the rack");
    mouse (*r, { 60, 15 }, { 60, 15 + 135 });       // under the reverb, in its lane
    CHECK (rack() == V { 1 }); CHECK (lanes()[1] == V { 2, 0 });
    p.undo(); CHECK (rack() == V { 0, 1 }); CHECK (lanes()[1] == V { 2 }); p.redo();
    // A lane inside a lane does not exist: a splitter stays in the rack.
    module::addEffect (p, 0, FxKind::SplitMidSide);
    r = row ("Mid / Side, in the rack");
    mouse (*r, { 60, 15 }, { 60, 15 - 100 });
    CHECK (rack().size() == 2); CHECK (lanes()[1] == V { 2, 0 });
    // Out of the lane, at the left edge or above everything.
    r = row ("Reverb, in the rack");
    mouse (*r, { 60, 15 }, { 60, -200 });
    CHECK (rack()[0] == 2); CHECK (lanes()[1] == V { 0 });
    // Nor is it pasted there.
    module::paste (p, module::Fx1, module::copy (p, module::Fx1 + 1), true); CHECK (p.patch().fx.slots[0].type == FxKind::Drive);
    // The splitter leaves with what it holds, in one step of undo.
    module::removeEffect (p, 1); CHECK (p.patch().fx.slots[0].type < 0); CHECK (p.patch().fx.slots[1].type < 0);
    p.undo(); CHECK (lanes()[1] == V { 0 });
    // Everything goes from a rack to another.
    module::moveEffect (p, 1, 2, 0); CHECK (p.patch().fx.racks[2] == V { 1 }); CHECK (lanes()[1] == V { 0 });
    page->showRack (2); editor.frame();
    CHECK (findPart<EffectPanel> (*page, [] (EffectPanel& x) { return x.slot == 0; }) != nullptr);
    CHECK (findPart<EffectPanel> (*page, [] (EffectPanel& x) { return x.slot == 2; }) == nullptr);
    e->createComponentSnapshot (e->getLocalBounds());
    juce::MemoryBlock d; p.getStateInformation (d);
    Processor q; q.setStateInformation (d.getData(), int (d.getSize()));
    CHECK (q.patch().fx == p.patch().fx);
}

static void twice (juce::Component& c, juce::Point<float> at)
{
    const auto now = juce::Time::getCurrentTime();
    c.mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &c, &c, now, at, now, 2, false));
}

TEST_CASE ("The square of an LFO: points, freehand, keys", "[quick]")
{
    Processor p;
    juce::Component root;
    Ui ui (p, root);
    const auto path = [&] { return p.patch().paths[2]; };
    const auto at = [] (PathPoint q) { return juce::Point<float> (8 + q.x * 200, 108 - q.y * 100); };
    p.edit ([] (Patch& q) { q.paths[2] = {}; q.paths[2].points = { { 0.1f, 0.1f }, { 0.9f, 0.1f }, { 0.5f, 0.9f } }; });
    SquareView w (ui, 2);                                // 200 x 100 inside
    w.setSize (216, 116);
    mouse (w, at ({ 0.9f, 0.1f }), at ({ 0.7f, 0.3f }));
    CHECK (path().points[1].x == Catch::Approx (0.7f).margin (0.01)); CHECK (path().points[1].y == Catch::Approx (0.3f).margin (0.01));
    w.keyPressed (juce::KeyPress (juce::KeyPress::rightKey)); CHECK (path().points[1].x == Catch::Approx (0.73f).margin (0.01));
    twice (w, at ({ 0.3f, 0.5f })); CHECK (path().points.size() == 4); // on the side from the last to the first
    CHECK (path().points[3].x == Catch::Approx (0.3f).margin (0.01));
    twice (w, at ({ 0.3f, 0.5f })); CHECK (path().points.size() == 3);
    mouse (w, at ({ 0.1f, 0.1f }), at ({ 0.1f, 0.1f }));
    for (int i = 0; i < 4; ++i) w.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
    CHECK (path().points.size() >= 2);                   // never less than a line
    w.freehand = true;
    mouse (w, at ({ 0.1f, 0.2f }), at ({ 0.9f, 0.8f }));
    CHECK (path().points.size() >= 2);
    for (auto& f : factoryPaths()) { CHECK (f.second.points.size() >= 2); for (auto& q : f.second.points) CHECK ((q.x >= 0 && q.x <= 1 && q.y >= 0 && q.y <= 1)); }
    for (int kind = LfoKind::Path; kind < LfoKind::Count; ++kind) { w.kind = kind; w.createComponentSnapshot (w.getLocalBounds()); }
}

TEST_CASE ("The bands of a knob stay inside it, however many there are", "[quick]")
{
    Processor p;
    const int knob = P::osc (0, P::OscDetune);
    p.setParam (knob, 0.35f);
    p.edit ([&] (Patch& x) { for (int k = 0; k < 6; ++k) { x.routes[size_t (k)].source = Source::Env1 + k % 3; x.routes[size_t (k)].dest = knob; } });
    juce::Component root;
    Ui ui (p, root);
    for (int k = 0; k < 6; ++k) p.setParam (P::matrix (k), registry()[size_t (P::matrix (k))].toNorm (1));
    Floater f (ui, knob, "Detune");
    for (auto size : { juce::Point<int> (95, 38), juce::Point<int> (60, 56), juce::Point<int> (58, 74) })
    {
        f.setSize (size.x, size.y);
        const auto image = f.createComponentSnapshot (f.getLocalBounds(), true, 2.0f);
        int cut = 0;
        for (int x = 0; x < image.getWidth(); ++x) cut += image.getPixelAt (x, 0).getAlpha() > 90;
        INFO (size.x << " x " << size.y); CHECK (cut == 0);
    }
}

TEST_CASE ("The four drawn filters: elements added, dragged, changed, removed", "[quick]")
{
    Processor p;
    juce::Component root;
    Ui ui (p, root);
    std::shared_ptr<const DrawnFilter> filter = DrawnFilter::usual();
    DrawnFilterEditor v (ui, [&] { return filter; }, [&] (std::shared_ptr<const DrawnFilter> f) { filter = f; }, P::filter (0, P::FltVar), P::filter (0, P::FltY));
    v.setSize (560, 270);
    const auto press = [&] (const char* text) { auto* b = findPart<Push> (v, [&] (Push& x) { return x.getButtonText() == text; }); REQUIRE (b != nullptr); b->onClick(); };
    press ("3");
    const auto state = [&] { return filter->states[2]; };
    const size_t had = state().size();
    const auto others = filter->states;
    press ("+ Add"); REQUIRE (state().size() == had + 1);
    // The graph is 8, 34, 414 x 228: from 20 Hz to 20 kHz, 30 dB each way or as it says.
    int found = -1;
    for (float y = 40; y < 260 && found < 0; y += 6) for (float x = 12; x < 420 && found < 0; x += 6)
    {
        const auto before = state();
        mouse (v, { x, y }, { x, y });
        v.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
        for (size_t i = 0; i < before.size(); ++i) if (state()[i].hz > before[i].hz * 1.01f) found = int (i);
        if (found >= 0)
        {
            const float hz = state()[size_t (found)].hz;
            mouse (v, { x, y }, { x - 60, y });
            CHECK (state()[size_t (found)].hz < hz * 0.6f);
            const int kind = state()[size_t (found)].kind;
            twice (v, { x - 60, y });
            CHECK (state()[size_t (found)].kind == (kind + 1) % DrawnElement::Count);
        }
    }
    REQUIRE (found >= 0);
    v.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    v.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
    CHECK (state().size() == had);
    for (int c : { 0, 1, 3 }) CHECK (filter->states[size_t (c)] == others[size_t (c)]); // the others were not touched
    for (int i = 0; i < 40; ++i) press ("+ Add");
    CHECK (state().size() == size_t (DrawnFilter::most));
    // The pad moves the two parameters.
    mouse (v, { 560 - 130 + 61, 34 + 61 }, { 560 - 130 + 122 * 0.25f, 34 + 122 * 0.25f });
    CHECK (p.parameter (P::filter (0, P::FltVar)).getValue() == Catch::Approx (0.25f).margin (0.01)); CHECK (p.parameter (P::filter (0, P::FltY)).getValue() == Catch::Approx (0.75f).margin (0.01));
    v.createComponentSnapshot (v.getLocalBounds());
}

TEST_CASE ("An impulse response dropped on the convolution", "[quick]")
{
    const auto folder = juce::File::createTempFile ("luma");
    const UserFolder mine (folder);
    Processor p;
    p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("fx");
    REQUIRE (module::addEffect (p, 0, FxKind::Convolution) == 0);
    editor.frame();
    auto* panel = findPart<EffectPanel> (editor.content, [] (EffectPanel& x) { return x.slot == 0; });
    REQUIRE (panel != nullptr);
    auto& target = dynamic_cast<juce::FileDragAndDropTarget&> (*panel);
    const auto file = folder.getChildFile ("Shed.wav");
    folder.createDirectory();
    table::Frames x (4 * kFrameSize); for (size_t i = 0; i < x.size(); ++i) x[i] = i == 0 ? 0.9f : 0.1f * std::sin (float (i));
    REQUIRE (state::saveTable (file, x));
    CHECK (target.isInterestedInFileDrag ({ file.getFullPathName() })); CHECK_FALSE (target.isInterestedInFileDrag ({ "a.txt" }));
    const auto name = [&] { const auto q = p.patch(); return q.fx.slots[0].impulse ? q.fx.slots[0].impulse->name() : std::string(); };
    const auto wait = [&] (const std::function<bool()>& until) { for (int i = 0; i < 500 && ! until(); ++i) { juce::Thread::sleep (5); editor.frame(); } };
    target.filesDropped ({ file.getFullPathName() }, 0, 0);
    wait ([&] { return name() == "Shed"; }); CHECK (name() == "Shed");
    // A file that is not one says so and changes nothing.
    const auto bad = folder.getChildFile ("Bad.wav"); bad.replaceWithText ("nothing");
    target.filesDropped ({ bad.getFullPathName() }, 0, 0);
    { int n = 0; wait ([&] { return ++n > 60; }); } CHECK (name() == "Shed");
    // Kept with the project, wherever the file goes.
    juce::MemoryBlock d; p.getStateInformation (d);
    folder.deleteRecursively();
    Processor q; q.setStateInformation (d.getData(), int (d.getSize()));
    REQUIRE (q.patch().fx.slots[0].impulse); CHECK (q.patch().fx.slots[0].impulse->length() == p.patch().fx.slots[0].impulse->length());
    p.undo(); CHECK (name() != "Shed");
}
