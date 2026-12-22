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
