#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include "plugin/Processor.h"
#include "ui/Editor.h"
using namespace houle;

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
    for (const char* page : { "osc", "matrix", "global" }) { REQUIRE (editor.content.showPage (page)); editor.frame(); e->createComponentSnapshot (e->getLocalBounds()); }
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
    const auto real = [&] (int i) { auto& q = p.parameter (i); return q.info.toReal (q.getValue()); };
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
