#include "ui/Theme.h"
#include "HouleAssets.h"

namespace houle::theme
{
static juce::Typeface::Ptr face (int which)
{
    static const juce::Typeface::Ptr faces[] = {
        juce::Typeface::createSystemTypefaceFor (Assets::B612Regular_ttf, Assets::B612Regular_ttfSize),
        juce::Typeface::createSystemTypefaceFor (Assets::B612Bold_ttf, Assets::B612Bold_ttfSize),
        juce::Typeface::createSystemTypefaceFor (Assets::B612MonoRegular_ttf, Assets::B612MonoRegular_ttfSize) };
    return faces[which];
}
juce::Font label (float h, bool bold) { return juce::Font (juce::FontOptions (face (bold ? 1 : 0)).withHeight (h)); }
juce::Font value (float h) { return juce::Font (juce::FontOptions (face (2)).withHeight (h)); }

Look::Look()
{
    setDefaultSansSerifTypeface (face (0));
    setDefaultLookAndFeel (this);
    setColour (juce::AlertWindow::backgroundColourId, panel);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::AlertWindow::outlineColourId, line);
    setColour (juce::TextButton::buttonColourId, well);
    setColour (juce::TooltipWindow::backgroundColourId, well);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, line);
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::ScrollBar::thumbColourId, line.brighter (0.3f));
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, action);
    setColour (juce::PopupMenu::highlightedTextColourId, background);
    setColour (juce::TextEditor::backgroundColourId, well);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, action);
}
juce::Typeface::Ptr Look::getTypefaceForFont (const juce::Font& f)
{
    return f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() ? face (f.isBold() ? 1 : 0) : LookAndFeel_V4::getTypefaceForFont (f);
}
}
