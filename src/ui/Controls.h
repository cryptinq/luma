#pragma once
#include "ui/Ui.h"

namespace houle
{
// The project's knob: a disc in which a level rises and falls, like the water in a tide gauge.
// Each modulation is a coloured band on the rim, between the two levels it goes through.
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
    void setCaption (const juce::String& c) { caption = c; repaint(); }

private:
    bool compact() const { return caption.isNotEmpty() && getHeight() < 54; } // one line of text: the caption, or the value under the mouse
    bool flat() const { return caption.isNotEmpty() && getHeight() < 40; }      // too low for a disc: a field, its modulations side by side under it
    void paintField (juce::Graphics&);
    void tick() override;
    void set (float norm);
    void editText();
    int lineAt (juce::Point<float>);      // the modulation whose band is there, or -1
    float step (bool fine) const;
    Parameter& param;
    juce::String caption;
    float shown = -1, live = -1, dragValue = 0;
    int version = -1, lastY = 0, line = -1;
    bool toggled = false, overRim = false;
    std::unique_ptr<Gesture> gesture;
};

// A switch bound to a parameter.
class Switch final : public juce::Button, private Live
{
public:
    Switch (Ui&, int param, juce::String caption, juce::String help = {});
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void clicked() override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    void tick() override;
    Parameter& param;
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
    juce::Colour colour = theme::action;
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
