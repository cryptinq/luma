#include "ui/Theme.h"
#include "LumaAssets.h"

namespace luma::theme
{
static juce::Typeface::Ptr face (int which)
{
    static const juce::Typeface::Ptr faces[] = {
        juce::Typeface::createSystemTypefaceFor (Assets::InterMedium_ttf, Assets::InterMedium_ttfSize),
        juce::Typeface::createSystemTypefaceFor (Assets::InterSemiBold_ttf, Assets::InterSemiBold_ttfSize) };
    return faces[which];
}
static juce::FontOptions inter (int which, float h) { return juce::FontOptions (face (which)).withHeight (h * 1.14f); } // its letters are small for their line
juce::Font label (float h, bool bold) { return juce::Font (inter (bold ? 1 : 0, h)); }
juce::Font value (float h) { return juce::Font (inter (0, h).withFeatureEnabled ("tnum")); }

void display (juce::Graphics& g, juce::Rectangle<float> r) { g.setColour (well); g.fillRoundedRectangle (r, corner); }
void focus (juce::Graphics& g, juce::Rectangle<float> r, float radius) { g.setColour (accent); g.drawRoundedRectangle (r.reduced (0.75f), radius, 1.5f); }
void meter (juce::Graphics& g, juce::Rectangle<float> r, float gain)
{
    const bool lying = r.getWidth() > r.getHeight();
    const float round = std::min (r.getWidth(), r.getHeight()) / 2, n = juce::jlimit (0.0f, 1.0f, (gain > 0 ? 20 * std::log10 (gain) + 60 : 0) / 66);
    g.setColour (line); g.fillRoundedRectangle (r, round);
    if (n <= 0) return;
    g.setColour (gain > 1 ? hot : gain > 0.5f ? action : good);
    g.fillRoundedRectangle (lying ? r.withWidth (std::max (2 * round, r.getWidth() * n)) : r.withTop (r.getBottom() - std::max (2 * round, r.getHeight() * n)), round);
}
void icon (juce::Graphics& g, Icon i, juce::Rectangle<float> area)
{
    const auto c = area.getCentre();
    juce::Path p;
    const auto to = [&] (std::initializer_list<juce::Point<float>> points) { bool first = true; for (auto q : points) { q += c; std::exchange (first, false) ? p.startNewSubPath (q) : p.lineTo (q); } };
    const auto turn = [&] (float side) // an arrow that comes back
    {
        p.startNewSubPath (c.x + side * 4.5f, c.y + 4);
        p.cubicTo (c.x + side * 6.5f, c.y - 2.5f, c.x, c.y - 2.5f, c.x - side * 4.5f, c.y - 1.5f);
        to ({ { -side * 1.5f, -5 }, { -side * 5, -1.5f }, { -side * 1.5f, 2 } });
    };
    switch (i)
    {
        case Icon::None: return;
        case Icon::Left: to ({ { 2, -4 }, { -2, 0 }, { 2, 4 } }); break;
        case Icon::Right: to ({ { -2, -4 }, { 2, 0 }, { -2, 4 } }); break;
        case Icon::Down: to ({ { -3.5f, -1.75f }, { 0, 1.75f }, { 3.5f, -1.75f } }); break;
        case Icon::Close: to ({ { -3.5f, -3.5f }, { 3.5f, 3.5f } }); to ({ { 3.5f, -3.5f }, { -3.5f, 3.5f } }); break;
        case Icon::Plus: to ({ { -4.5f, 0 }, { 4.5f, 0 } }); to ({ { 0, -4.5f }, { 0, 4.5f } }); break;
        case Icon::Swap: to ({ { -3, -5 }, { -5.5f, -2.5f }, { 5, -2.5f } }); to ({ { 3, 5 }, { 5.5f, 2.5f }, { -5, 2.5f } }); break;
        case Icon::Undo: turn (1); break;
        case Icon::Redo: turn (-1); break;
        case Icon::More: for (float x : { -4.5f, 0.0f, 4.5f }) g.fillEllipse (c.x + x - 1.3f, c.y - 1.3f, 2.6f, 2.6f); return;
        case Icon::Grip: for (int k = 0; k < 6; ++k) g.fillEllipse (c.x - 3 + float (k % 2) * 4, c.y - 5 + float (k / 2) * 4, 2, 2); return;
        case Icon::Lock: g.fillRoundedRectangle (c.x - 5, c.y - 1, 10, 7.5f, 2); g.drawRoundedRectangle (c.x - 3, c.y - 6, 6, 8, 3, 1.5f); return;
    }
    g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

Look::Look()
{
    setDefaultSansSerifTypeface (face (0));
    setDefaultLookAndFeel (this);
    setColour (juce::AlertWindow::backgroundColourId, raised);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::AlertWindow::outlineColourId, line);
    setColour (juce::TextButton::buttonColourId, control);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::ScrollBar::thumbColourId, line);
    setColour (juce::PopupMenu::backgroundColourId, raised.withAlpha (0.995f)); // not opaque: what is under its corners is drawn
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::headerTextColourId, dim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, line);
    setColour (juce::PopupMenu::highlightedTextColourId, text);
    setColour (juce::TextEditor::backgroundColourId, control);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (juce::TextEditor::highlightedTextColourId, text);
    setColour (juce::TextEditor::outlineColourId, control);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::ListBox::backgroundColourId, well);
    setColour (juce::ListBox::outlineColourId, well);
}
juce::Typeface::Ptr Look::getTypefaceForFont (const juce::Font& f)
{
    return f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() ? face (f.isBold() ? 1 : 0) : LookAndFeel_V4::getTypefaceForFont (f);
}

// --- What floats
static void floating (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (raised); g.fillRoundedRectangle (r, radius);
    g.setColour (line); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1);
}
void Look::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&) { floating (g, juce::Rectangle<int> (w, h).toFloat(), 8); }
void Look::getIdealPopupMenuItemSize (const juce::String& s, bool separator, int standard, int& w, int& h)
{
    if (separator) { w = 50; h = 9; return; }
    h = standard > 0 ? standard : 22;
    w = juce::GlyphArrangement::getStringWidthInt (getPopupMenuFont(), s) + 52;
}
void Look::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool separator, bool active, bool highlighted, bool ticked, bool sub, const juce::String& t, const juce::String& shortcut, const juce::Drawable*, const juce::Colour* own)
{
    auto r = area.reduced (5, 0);
    if (separator) { g.setColour (line); g.fillRect (r.withSizeKeepingCentre (r.getWidth() - 8, 1)); return; }
    if (highlighted && active) { g.setColour (line); g.fillRoundedRectangle (r.toFloat(), 5); }
    const auto mark = r.removeFromLeft (18).toFloat();
    if (ticked) { g.setColour (accent); g.fillEllipse (mark.withSizeKeepingCentre (5, 5)); }
    const auto end = r.removeFromRight (18).toFloat();
    if (sub) { g.setColour (dim); icon (g, Icon::Right, end); }
    g.setColour (! active ? dim.withMultipliedAlpha (faded) : own ? *own : ticked ? accent : text);
    g.setFont (getPopupMenuFont());
    g.drawFittedText (t, r, juce::Justification::centredLeft, 1);
    if (shortcut.isNotEmpty()) { g.setColour (dim); g.drawText (shortcut, r, juce::Justification::centredRight); }
}
void Look::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& t)
{
    g.setColour (dim); g.setFont (label (11, true));
    g.drawFittedText (t, area.reduced (12, 0), juce::Justification::centredLeft, 1);
}
void Look::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool down)
{
    const auto r = (vertical ? juce::Rectangle<int> (x, start, w, size) : juce::Rectangle<int> (start, y, size, h)).toFloat();
    const auto thumb = vertical ? r.withSizeKeepingCentre (std::min (r.getWidth(), 6.0f), r.getHeight()) : r.withSizeKeepingCentre (r.getWidth(), std::min (r.getHeight(), 6.0f));
    g.setColour (over || down ? dim : line.brighter (0.15f)); g.fillRoundedRectangle (thumb, 3);
}
void Look::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId)); g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat(), corner);
}
void Look::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e) { if (e.hasKeyboardFocus (true)) focus (g, juce::Rectangle<int> (w, h).toFloat()); }
static juce::TextLayout tipLayout (const juce::String& t)
{
    juce::AttributedString s;
    s.setJustification (juce::Justification::centredLeft);
    s.append (t, label (12), text);
    juce::TextLayout l;
    l.createLayoutWithBalancedLineLengths (s, 320);
    return l;
}
juce::Rectangle<int> Look::getTooltipBounds (const juce::String& t, juce::Point<int> at, juce::Rectangle<int> area)
{
    const auto l = tipLayout (t);
    const int w = int (l.getWidth()) + 20, h = int (l.getHeight()) + 12;
    return juce::Rectangle<int> (at.x > area.getCentreX() ? at.x - (w + 12) : at.x + 24, at.y > area.getCentreY() ? at.y - (h + 6) : at.y + 6, w, h).constrainedWithin (area);
}
void Look::drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h)
{
    // A window of its own, opaque: square.
    g.fillAll (raised);
    g.setColour (line); g.drawRect (0, 0, w, h);
    tipLayout (t).draw (g, juce::Rectangle<int> (w, h).toFloat().reduced (10, 6));
}
void Look::drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics& g, const juce::Path& p, juce::Image&)
{
    g.setColour (raised); g.fillPath (p);
    g.setColour (line); g.strokePath (p, juce::PathStrokeType (1));
}
void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat();
    g.setColour (over || down ? line : c); g.fillRoundedRectangle (r, corner);
    if (b.hasKeyboardFocus (false)) focus (g, r);
}
}
