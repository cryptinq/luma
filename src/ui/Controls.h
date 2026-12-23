#pragma once
#include "ui/Ui.h"

namespace luma
{
juce::Colour parameterColour (int param); // that of its module
int switchOf (int param);                 // what turns its module on, or -1

// The knob: an arc that starts from zero, in the colour of the module it belongs to. Its name and its value are beside it
// where there is room, else under it. Each modulation is a band around the arc, between the two values it goes through.
class Floater final : public juce::Component, public juce::SettableTooltipClient, public DropTarget, private Live
{
public:
    Floater (Ui&, int param, juce::String caption, juce::String help = {});
    ~Floater() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { overRim = false; repaint(); }
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    int dropParam() const override { return param.index; }
    juce::Rectangle<float> disc() const;
    juce::Rectangle<int> captionArea() const, valueArea() const; // empty where there is no room for it
    Floater& asFader() { fader = true; return *this; } // drawn standing, for a level
    void setCaption (const juce::String& c) { caption = c; repaint(); }

private:
    bool beside() const { return ! fader && caption.isNotEmpty() && getHeight() >= 28 && getWidth() >= 76 && getWidth() * 10 >= getHeight() * 16; }
    bool compact() const { return ! fader && caption.isNotEmpty() && ! beside() && getHeight() < 54; } // one line of text: the caption, or the value under the mouse
    bool flat() const { return ! fader && caption.isNotEmpty() && ! beside() && getHeight() < 40; }    // too low for a knob: a field, its modulations side by side under it
    juce::Colour colour() const { return heard ? parameterColour (param.index) : theme::dim; }
    float ring (int count) const;         // between two bands
    void paintField (juce::Graphics&);
    void paintFader (juce::Graphics&, float strength);
    void paintKnob (juce::Graphics&, float strength);
    void tick() override;
    void set (float norm);
    void editText();
    int lineAt (juce::Point<float>);      // the modulation whose band is there, or -1
    float step (bool fine) const;
    Parameter& param;
    juce::String caption;
    float shown = -1, live = -1, dragValue = 0;
    int version = -1, lastY = 0, line = -1;
    bool toggled = false, overRim = false, fader = false, heard = true;
    std::unique_ptr<Gesture> gesture;
};

// A switch bound to a parameter: a pill with its name beside, for what works or not, or a key that lights up.
class Switch final : public juce::Button, private Live
{
public:
    Switch (Ui&, int param, juce::String caption, juce::String help = {});
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void clicked() override;
    void mouseDown (const juce::MouseEvent&) override;
    Switch& asPill() { pill = true; return *this; }
    juce::Colour colour;
private:
    void tick() override;
    Parameter& param;
    bool pill = false;
};

// A list bound to a parameter. The wheel goes from one item to the next.
class Choice final : public juce::Button, public DropTarget, private Live
{
public:
    Choice (Ui&, int param, juce::String caption = {}, juce::String help = {});
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void clicked() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    int dropParam() const override { return param.index; }
    juce::String prefix;                 // said before the value, where there is no room for a caption
private:
    void tick() override;
    Parameter& param;
    juce::String caption;
    float shown = -1;
};

// A plain button drawn in the style of the project.
class Push final : public juce::Button
{
public:
    Push (juce::String text, std::function<void()> action, juce::String help = {});
    void paintButton (juce::Graphics&, bool over, bool down) override;
    bool selected = false, flat = false;
    juce::Colour colour = theme::accent;
    theme::Icon icon = theme::Icon::None; // instead of the text
};

// The tab of a modulator: dragging it onto a control creates a modulation.
class ModTab final : public juce::Component, public juce::SettableTooltipClient, private Live
{
public:
    ModTab (Ui&, int source, juce::String caption, std::function<void()> select = {});
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    bool keyPressed (const juce::KeyPress&) override;
    std::function<void()> menu;          // the right click
    std::function<void (juce::Point<int> inRoot)> copied; // dropped with Alt held
    const juce::String& shortName() const { return caption; }
    const int source;
    bool selected = false;
private:
    void tick() override;
    juce::String caption;
    std::function<void()> select;
    int count = -1;
    float level = -1;
    bool copying = false;
};

void drawPanel (juce::Graphics&, juce::Rectangle<int>, const juce::String& title = {});
}
