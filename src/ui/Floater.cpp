#include "ui/Floater.h"

namespace houle
{
Floater::Floater (Processor& p, int index, juce::String c) : param (p.parameter (index)), caption (std::move (c))
{
    setWantsKeyboardFocus (true);
    setTitle (param.getName (64));
    startTimerHz (30);
}
Floater::~Floater() = default;

void Floater::timerCallback() { if (param.getValue() != shown) { shown = param.getValue(); repaint(); } }

void Floater::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    const auto valueRow = area.removeFromBottom (14), captionRow = area.removeFromBottom (13);
    const float d = juce::jmin (area.getWidth(), area.getHeight()) - 4;
    const auto disc = area.withSizeKeepingCentre (d, d);
    const float v = param.getValue();

    juce::Path clip;
    clip.addEllipse (disc);
    g.setColour (theme::well);
    g.fillPath (clip);
    {
        const juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (clip);
        const float y = disc.getBottom() - v * disc.getHeight();
        g.setColour (theme::wave.withAlpha (0.28f));
        g.fillRect (disc.withTop (y));
        g.setColour (theme::wave);
        g.fillRect (disc.getX(), y - 1, disc.getWidth(), 2.0f);
    }
    g.setColour (hasKeyboardFocus (false) ? theme::action : isMouseOver() ? theme::dim : theme::line);
    g.drawEllipse (disc, 1.5f);

    g.setColour (theme::dim);
    g.setFont (theme::label (11));
    g.drawText (caption, captionRow, juce::Justification::centred, false);
    g.setColour (theme::text);
    g.setFont (theme::value (10.5f));
    g.drawText (param.getText (v, 0), valueRow, juce::Justification::centred, false);
}

void Floater::set (float n) { param.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n)); }

void Floater::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isCommandDown()) { param.beginChangeGesture(); set (param.getDefaultValue()); param.endChangeGesture(); return; }
    if (! e.mods.isLeftButtonDown()) return;
    dragging = true;
    dragValue = param.getValue();
    lastY = e.y;
    param.beginChangeGesture();
}
void Floater::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    dragValue = juce::jlimit (0.0f, 1.0f, dragValue + float (lastY - e.y) * (e.mods.isShiftDown() ? 0.0005f : 0.005f));
    lastY = e.y;
    set (dragValue);
}
void Floater::mouseUp (const juce::MouseEvent&) { if (dragging) { dragging = false; param.endChangeGesture(); } }
void Floater::mouseDoubleClick (const juce::MouseEvent&) { editText(); }
void Floater::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float step = param.isDiscrete() ? 1.0f / float (juce::jmax (1, param.getNumSteps() - 1)) : e.mods.isShiftDown() ? 0.002f : 0.02f;
    param.beginChangeGesture();
    set (param.getValue() + (w.deltaY > 0 ? step : -step));
    param.endChangeGesture();
}
bool Floater::keyPressed (const juce::KeyPress& k)
{
    const float step = param.isDiscrete() ? 1.0f / float (juce::jmax (1, param.getNumSteps() - 1)) : k.getModifiers().isShiftDown() ? 0.002f : 0.02f;
    float to = param.getValue();
    if (k.getKeyCode() == juce::KeyPress::upKey) to += step;
    else if (k.getKeyCode() == juce::KeyPress::downKey) to -= step;
    else if (k.getKeyCode() == juce::KeyPress::returnKey) { editText(); return true; }
    else return false;
    param.beginChangeGesture(); set (to); param.endChangeGesture();
    return true;
}

void Floater::editText()
{
    editor = std::make_unique<juce::TextEditor>();
    addAndMakeVisible (*editor);
    editor->setBounds (getLocalBounds().removeFromBottom (18));
    editor->setFont (theme::value (11));
    editor->setText (param.getText (param.getValue(), 0), false);
    editor->selectAll();
    editor->grabKeyboardFocus();
    const auto close = [this] { juce::MessageManager::callAsync ([s = SafePointer<Floater> (this)] { if (s) s->editor.reset(); }); };
    editor->onReturnKey = [this, close]
    {
        float n;
        if (param.info.parse (editor->getText().toStdString(), n)) { param.beginChangeGesture(); set (n); param.endChangeGesture(); }
        close();
    };
    editor->onEscapeKey = close;
    editor->onFocusLost = close;
}

std::unique_ptr<juce::AccessibilityHandler> Floater::createAccessibilityHandler()
{
    struct Value final : juce::AccessibilityValueInterface
    {
        explicit Value (Parameter& p) : param (p) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return param.getValue(); }
        juce::String getCurrentValueAsString() const override { return param.getText (param.getValue(), 0); }
        void setValue (double v) override { param.setValueNotifyingHost (float (v)); }
        void setValueAsString (const juce::String& s) override { float n; if (param.info.parse (s.toStdString(), n)) param.setValueNotifyingHost (n); }
        AccessibleValueRange getRange() const override { return { { 0, 1 }, 0.01 }; }
        Parameter& param;
    };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions(),
                                                         juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (param) });
}
}
