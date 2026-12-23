#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// The look of Nova, the workstation this instrument was first made for: a neutral dark ground, and colour only where
// it says something. Panels are told apart by their ground, never by an outline; an outline is the keyboard focus.
namespace luma::theme
{
const juce::Colour background { 0xff08090b },  // between the panels
                   well { 0xff101114 },        // displays: curves, lists, rolls
                   panel { 0xff17181c },
                   raised { 0xff1e1f24 },      // menus, what floats
                   control { 0xff282a31 },     // buttons, fields, the cap of a knob
                   line { 0xff343741 },        // the part of a track that is not lit, grids, a control under the mouse
                   text { 0xffedeef2 }, dim { 0xffa8abb6 },
                   accent { 0xff93a1ff },      // what has no colour of its own
                   wave { accent }, action { 0xfff6c453 }, // a curve; what is held, chosen or passing on it
                   hot { 0xffff6b70 }, good { 0xff4ade80 };

constexpr float faded = 0.78f; // of the text of what is off: still 4.5:1 on every ground
constexpr float corner = 6;    // of a control, 10 for a panel

inline juce::Colour under (juce::Colour c) { return control.interpolatedWith (c, 0.3f); } // a bar that a text may cross
inline juce::Colour tint (juce::Colour c) { return panel.interpolatedWith (c, 0.2f); } // the ground of what is on: its text has the full colour

juce::Font label (float height, bool bold = false);
juce::Font value (float height); // the digits all have the same width
void display (juce::Graphics&, juce::Rectangle<float>); // the ground of a curve or of a list
void focus (juce::Graphics&, juce::Rectangle<float>, float radius = corner);
void meter (juce::Graphics&, juce::Rectangle<float>, float gain); // lying when wider than high

enum class Icon { None, Left, Right, Down, Close, More, Swap, Plus, Undo, Redo, Lock, Grip };
void icon (juce::Graphics&, Icon, juce::Rectangle<float>); // in the current colour, 16 x 16 in the middle

struct Look final : juce::LookAndFeel_V4
{
    Look();                              // also for what JUCE draws outside of our components
    ~Look() override { setDefaultLookAndFeel (nullptr); }
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int width, int height, const juce::PopupMenu::Options&) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool separator, bool active, bool highlighted, bool ticked, bool sub, const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour*) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void getIdealPopupMenuItemSize (const juce::String&, bool separator, int standardHeight, int& width, int& height) override;
    juce::Font getPopupMenuFont() override { return label (12); }
    int getPopupMenuBorderSize() override { return 5; }
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool down) override;
    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return label (12.5f); }
};
}
