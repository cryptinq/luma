#include "Helpers.h"
#include "plugin/Modules.h"
#include "plugin/Processor.h"
#include "ui/Editor.h"
#include "ui/Theme.h"
#include <set>
using namespace luma;

static double light (juce::Colour c)
{
    const auto f = [] (float x) { return x <= 0.03928f ? double (x) / 12.92 : std::pow ((double (x) + 0.055) / 1.055, 2.4); };
    return 0.2126 * f (c.getFloatRed()) + 0.7152 * f (c.getFloatGreen()) + 0.0722 * f (c.getFloatBlue());
}
static double contrast (juce::Colour text, juce::Colour ground)
{
    double a = light (ground.overlaidWith (text)), b = light (ground);
    if (a < b) std::swap (a, b);
    return (a + 0.05) / (b + 0.05);
}

TEST_CASE ("text_contrast", "[quick]")
{
    using namespace theme;
    double least = 21;
    const auto look = [&] (juce::Colour text, juce::Colour ground) { least = std::min (least, contrast (text, ground)); };
    for (auto ground : { background, panel, well, raised, control })
    {
        for (auto c : { text, dim, accent, wave, action }) look (c, ground);
        for (int m = 0; m < P::numStrips; ++m) look (moduleColour (m), ground);
        look (text.withMultipliedAlpha (faded), ground);
        if (ground != control) look (dim.withMultipliedAlpha (faded), ground); // what is off is not written on a button in this colour
        for (int s = 1; s < Source::Count; ++s) look (sourceColour (s), ground);
    }
    // What is on is written in its colour, on a tint of it; what is under the mouse, on a lighter ground.
    look (accent, tint (accent)); look (hot, tint (hot)); look (text, line); look (dim, line);
    for (int m = 0; m < P::numStrips; ++m) look (moduleColour (m), tint (moduleColour (m)));
    for (int s = 1; s < Source::Count; ++s) look (sourceColour (s), tint (sourceColour (s)));
    for (int s = 1; s < Source::Count; ++s) look (text, under (sourceColour (s))); // the amount of a line of the matrix, over its bar
    look (text, under (dim));
    look (background, action); look (background, wave);
    for (int s = 1; s < Source::Count; ++s) look (background, sourceColour (s));
    // And as it is drawn, for what cannot be used at the moment.
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    int faint = 0;
    for (const char* page : { "osc", "mix", "fx", "arp", "clip", "global" })
    {
        REQUIRE (editor.content.showPage (page)); editor.frame();
        std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
        {
            if (! c.isVisible() || c.getWidth() < 8 || c.getHeight() < 8) return;
            const bool written = dynamic_cast<Floater*> (&c) || (dynamic_cast<juce::Button*> (&c) && dynamic_cast<juce::Button*> (&c)->getButtonText().isNotEmpty());
            if (written && ! c.isEnabled())
            {
                ++faint;
                const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 4.0f);
                // Each line of text on its own: a bright outline does not make up for it.
                const auto line = [&] (juce::Rectangle<int> r)
                {
                    double best = 1;
                    for (int y = r.getY() * 4; y < r.getBottom() * 4; ++y) for (int x = r.getX() * 4; x < r.getRight() * 4; ++x) if (const auto q = image.getPixelAt (x, y); q.getAlpha() > 0) best = std::max (best, contrast (q.withMultipliedAlpha (c.getAlpha()), panel));
                    CAPTURE (page, c.getTitle(), r.toString()); CHECK (best >= 4.5); least = std::min (least, best);
                };
                auto r = c.getLocalBounds();
                if (auto* f = dynamic_cast<Floater*> (&c)) { for (auto a : { f->captionArea(), f->valueArea() }) if (! a.isEmpty()) line (a.getIntersection (r)); }
                else line (r.reduced (3));
            }
            for (auto* k : c.getChildren()) visit (*k);
        };
        visit (editor.content);
    }
    CHECK (faint > 5);
    measure ("text_contrast", least, ">=", 4.5, ":1");
}

// A screen reader says the name of a control; the keyboard reaches it.
TEST_CASE ("accessible_controls", "[quick]")
{
    Processor p;
    p.setParam (P::osc (1, P::OscOn), 1); p.setParam (P::osc (2, P::OscOn), 1);
    p.setParam (P::osc (1, P::OscType), registry()[size_t (P::osc (1, P::OscType))].toNorm (3)); // another type, other controls
    for (int t = 0; t < 8; ++t) module::addEffect (p, 0, t);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    juce::StringArray wrong;
    int seen = 0;
    const auto look = [&] (const juce::String& place)
    {
        editor.frame();
        const auto reached = juce::KeyboardFocusTraverser().getAllComponents (&editor.content);
        std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
        {
            if (! c.isVisible()) return;
            const bool control = dynamic_cast<juce::Button*> (&c) || dynamic_cast<Floater*> (&c) || dynamic_cast<ModTab*> (&c) || dynamic_cast<juce::TextEditor*> (&c) || dynamic_cast<ShapeEditor*> (&c);
            if (control || c.getWantsKeyboardFocus())
            {
                ++seen;
                const auto where = place + ": " + juce::String (typeid (c).name()) + " \"" + c.getTitle() + "\" at " + editor.content.getLocalArea (&c, c.getLocalBounds()).toString();
                const auto handler = c.createAccessibilityHandler();
                if (! handler || (handler->getTitle().isEmpty() && c.getTitle().isEmpty())) wrong.add (where + ": no name");
                if (control && c.isEnabled() && ! c.getWantsKeyboardFocus()) wrong.add (where + ": not for the keyboard");
                else if (&c != &editor.content && c.isEnabled() && ! c.isParentOf (&c) && std::find (reached.begin(), reached.end(), &c) == reached.end()) wrong.add (where + ": out of reach");
            }
            for (auto* k : c.getChildren()) visit (*k);
        };
        visit (editor.content);
    };
    for (const char* page : { "osc", "mix", "fx", "arp", "clip", "matrix", "global" }) { REQUIRE (editor.content.showPage (page)); look (page); }
    editor.content.showPage ("osc");
    for (int s : { int (Source::Env1), int (Source::Lfo1), int (Source::Lfo10) }) { editor.content.showModulator (s); look (sourceInfo (s).name); }
    wrong.removeDuplicates (false);
    INFO (wrong.joinIntoString ("\n"));
    CHECK (seen > 400);
    measure ("accessible_controls", wrong.size(), "<=", 0, "without");
}
