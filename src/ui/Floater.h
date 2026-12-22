#pragma once
#include "ui/Theme.h"
#include "plugin/Processor.h"

namespace houle
{
// The project's knob: a disc in which a level rises and falls, like the water in a tide gauge.
class Floater final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    Floater (Processor&, int param, juce::String caption);
    ~Floater() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void timerCallback() override;
    void set (float norm);
    void editText();
    Parameter& param;
    juce::String caption;
    float shown = -1, dragValue = 0;
    int lastY = 0;
    bool dragging = false;
    std::unique_ptr<juce::TextEditor> editor;
};
}
