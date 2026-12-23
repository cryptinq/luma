#include "ui/Controls.h"

namespace luma
{
void drawPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (r.toFloat(), 10);
    if (title.isEmpty()) return;
    g.setColour (theme::text);
    g.setFont (theme::label (12.5f, true));
    g.drawText (title, r.removeFromTop (28).withTrimmedLeft (12), juce::Justification::centredLeft);
}
juce::Colour parameterColour (int i)
{
    if (i >= P::macroBase && i < P::matrixBase) return sourceColour (Source::Macro1);
    if (i >= P::envBase && i < P::lfoBase) return sourceColour (Source::Env1 + (i - P::envBase) / P::EnvParams);
    if (i >= P::lfoBase && i < P::oscBase) return sourceColour (Source::Lfo1 + (i - P::lfoBase) / P::LfoParams);
    if (i >= P::oscBase && i < P::subBase) return moduleColour ((i - P::oscBase) / P::OscParams);
    if (i >= P::subBase && i < P::noiseBase) return moduleColour (P::SourceSub);
    if (i >= P::noiseBase && i < P::filterBase) return moduleColour (P::SourceNoise);
    if (i >= P::filterBase && i < P::filterBase + P::numFilters * P::FltParams) return moduleColour (P::numSources + (i - P::filterBase) / P::FltParams);
    if (P::stripOf (i) >= 0) return moduleColour (P::stripOf (i));
    if (i >= P::filterPan (0) && i < P::mixStripBase) return moduleColour (P::numSources + i - P::filterPan (0));
    if (i >= P::zoneBase && i < P::Count) return moduleColour ((i - P::zoneBase) / P::ZoneParams);
    return theme::accent;
}

int switchOf (int i)
{
    for (int s = 0; s < P::numSources; ++s)
        if (i >= (s < P::numOscs ? P::osc (s, 0) : s == P::SourceSub ? P::subBase : P::noiseBase) && i < (s < P::numOscs ? P::osc (s + 1, 0) : s == P::SourceSub ? P::noiseBase : P::filterBase)) return P::sourceOn (s);
    if (i >= P::filterBase && i < P::filter (P::numFilters, 0)) return P::filter ((i - P::filterBase) / P::FltParams, P::FltOn);
    if (P::isFx (i)) return P::fx ((i - P::fxBase) / P::FxSlotParams, P::FxOn);
    return -1;
}

// --- Floater
Floater::Floater (Ui& u, int index, juce::String c, juce::String help) : Live (u), param (u.p.parameter (index)), caption (std::move (c))
{
    setWantsKeyboardFocus (true);
    setTitle (param.getName (64));
    setTooltip (help.isEmpty() ? param.getName (64) : param.getName (64) + ": " + help);
}
Floater::~Floater() = default;

void Floater::tick()
{
    if (! ui.visible (*this)) return;
    const float v = param.getValue(), n = ui.now (param.index);
    const int o = switchOf (param.index);
    const bool on = o < 0 || ui.p.parameter (o).getValue() > 0.5f;
    if (on == heard && v == shown && version == ui.p.version() && std::fabs (n - live) < 0.002f) return;
    heard = on; shown = v; live = n; version = ui.p.version();
    repaint();
}

juce::Rectangle<float> Floater::disc() const
{
    auto area = getLocalBounds().toFloat();
    if (fader) return area.withTrimmedBottom (26).withSizeKeepingCentre (24, area.getHeight() - 26 - 14);
    if (flat()) return area.withTrimmedTop (13).reduced (0.5f);
    if (beside())
    {
        const float d = std::min (area.getHeight() - 8, 32.0f);
        return { 7, area.getCentreY() - d / 2, d, d };
    }
    area.removeFromBottom (caption.isEmpty() || compact() ? 13.0f : 26.0f);
    const float d = juce::jmin (area.getWidth() - 10, area.getHeight() - 8, 48.0f);
    return area.withSizeKeepingCentre (d, d);
}
juce::Rectangle<int> Floater::captionArea() const
{
    auto r = getLocalBounds();
    if (caption.isEmpty()) return {};
    if (flat()) return r.removeFromTop (13);
    if (beside()) return r.withTrimmedLeft (int (disc().getRight()) + 9).withSizeKeepingCentre (r.getWidth() - int (disc().getRight()) - 9, 28).removeFromTop (14);
    return compact() ? r.removeFromBottom (13) : r.removeFromBottom (26).removeFromTop (13);
}
juce::Rectangle<int> Floater::valueArea() const
{
    if (flat()) return disc().toNearestInt();
    if (beside()) return captionArea().translated (0, 14);
    return getLocalBounds().removeFromBottom (13);
}
// The bands share what is left between the disc and the edge.
float Floater::ring (int count) const
{
    const float room = fader || flat() ? 6.0f : juce::jlimit (3.0f, 6.0f, disc().getY() - 0.3f);
    return std::min (3.0f, room / float (std::max (1, count)));
}

float Floater::step (bool fine) const
{
    return param.isDiscrete() ? 1.0f / float (juce::jmax (1, param.getNumSteps() - 1)) : fine ? 0.002f : 0.02f;
}

// From half past seven to half past four.
static float angleOf (float n) { return juce::MathConstants<float>::pi * 1.5f * (juce::jlimit (0.0f, 1.0f, n) - 0.5f); }
static void arc (juce::Graphics& g, juce::Point<float> c, float radius, float from, float to, float width)
{
    juce::Path p;
    p.addCentredArc (c.x, c.y, radius, radius, 0, from, to, true);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void Floater::paintField (juce::Graphics& g)
{
    const auto d = disc();
    const auto own = colour();
    const float v = param.getValue(), strength = isEnabled() && (! ui.dragging || param.info().modulatable) ? 1.0f : 0.35f;
    g.setColour (theme::dim.withMultipliedAlpha (std::max (strength, theme::faded))); g.setFont (theme::label (10.5f));
    g.drawText (caption, captionArea(), juce::Justification::centred, false);
    juce::Path shape; shape.addRoundedRectangle (d, 5);
    g.setColour (isMouseOver (true) ? theme::line : theme::control); g.fillPath (shape);
    {
        const juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (shape);
        g.setColour (own.withAlpha (0.3f * strength)); g.fillRect (d.withWidth (d.getWidth() * v));
        if (ui.isModulated (param.index) || ui.p.engine.shownDriven (param.index)) { g.setColour (theme::text); g.fillRect (d.getX() + d.getWidth() * ui.now (param.index) - 0.75f, d.getY(), 1.5f, d.getHeight()); }
        const auto lines = ui.routesTo (param.index);
        const float each = d.getWidth() / float (std::max<size_t> (1, lines.size()));
        for (size_t k = 0; k < lines.size(); ++k)
        {
            const float amount = ui.p.parameter (P::matrix (lines[k])).info().toReal (ui.p.parameter (P::matrix (lines[k])).getValue());
            const auto& r = ui.patch().routes[size_t (lines[k])];
            g.setColour (sourceColour (r.source).withAlpha (r.on ? 1.0f : 0.3f));
            g.fillRect (d.getX() + float (k) * each, d.getBottom() - (overRim ? 4.0f : 3.0f), std::max (3.0f, (each - 1) * std::min (1.0f, std::fabs (amount))), 4.0f);
        }
    }
    const bool here = ui.dragging && ui.hovered == param.index, offered = ui.dragging && param.info().modulatable;
    if (offered || hasKeyboardFocus (false) || ui.p.learning() == param.index)
    {
        g.setColour (offered ? sourceColour (ui.dragging) : ui.p.learning() == param.index ? theme::action : theme::accent);
        g.strokePath (shape, juce::PathStrokeType (here ? 2.5f : 1.2f));
    }
    g.setColour (theme::text.withMultipliedAlpha (std::max (strength, theme::faded))); g.setFont (theme::value (10.5f));
    auto text = line >= 0 && gesture ? ui.p.parameter (P::matrix (line)).getText (ui.p.parameter (P::matrix (line)).getValue(), 0) : param.getText (v, 0);
    if (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) > d.getWidth() - 2) text = text.upToFirstOccurrenceOf (" ", false, false); // the unit goes first
    g.drawText (text, valueArea(), juce::Justification::centred, false);
}
void Floater::paintFader (juce::Graphics& g, float strength)
{
    const auto d = disc();
    const auto own = colour();
    const float v = param.getValue(), x = d.getCentreX();
    const auto y = [&] (float n) { return d.getBottom() - juce::jlimit (0.0f, 1.0f, n) * d.getHeight(); };
    const auto bar = [&] (float cx, float from, float to, float w) { g.fillRoundedRectangle (cx - w / 2, std::min (from, to), w, std::fabs (from - to), w / 2); };
    g.setColour (theme::line); bar (x, d.getY(), d.getBottom(), 3);
    g.setColour (own.withMultipliedAlpha (strength)); bar (x, y (0), y (v), 3);
    const auto lines = ui.routesTo (param.index);
    const float between = ring (int (lines.size()));
    for (size_t k = 0; k < lines.size(); ++k)
    {
        const auto& r = ui.patch().routes[size_t (lines[k])];
        const float amount = ui.p.parameter (P::matrix (lines[k])).info().toReal (ui.p.parameter (P::matrix (lines[k])).getValue());
        const float a = y (r.bipolar ? v - amount / 2 : v), b = y (r.bipolar ? v + amount / 2 : v + amount);
        g.setColour (sourceColour (r.source).withAlpha (r.on ? 1.0f : 0.3f));
        bar (d.getRight() + between * (float (k) + 0.65f), a, std::fabs (a - b) < 3 ? a - 3 : b, between * (overRim ? 0.9f : 0.7f));
    }
    if (! lines.empty() || ui.p.engine.shownDriven (param.index)) { g.setColour (theme::text); g.fillRoundedRectangle (x - 6, y (ui.now (param.index)) - 1, 12, 2, 1); }
    const auto cap = juce::Rectangle<float> (24, 11).withCentre ({ x, y (v) });
    g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (cap.translated (0, 1.5f), 5.5f);
    g.setColour (juce::Colour (0xfff6f4ee).withMultipliedBrightness (isMouseOver (true) ? 1.0f : 0.9f).withMultipliedAlpha (std::max (0.5f, strength))); g.fillRoundedRectangle (cap, 5.5f);
    if (ui.dragging && param.info().modulatable) { g.setColour (sourceColour (ui.dragging).withAlpha (ui.hovered == param.index ? 1.0f : 0.5f)); g.drawRoundedRectangle (d.expanded (2, 6), theme::corner, ui.hovered == param.index ? 2.4f : 1.2f); }
}
void Floater::paint (juce::Graphics& g)
{
    if (flat()) { paintField (g); return; }
    const float strength = isEnabled() && ! (ui.dragging && ! param.info().modulatable) ? 1.0f : 0.35f;
    if (fader) paintFader (g, strength); else paintKnob (g, strength);
    if (ui.p.learning() == param.index) { g.setColour (theme::action); fader ? g.drawRoundedRectangle (disc().expanded (2, 6), theme::corner, 2) : g.drawEllipse (disc().expanded (3), 2); }
    if (hasKeyboardFocus (false)) theme::focus (g, getLocalBounds().toFloat());

    const bool showValue = ! compact() || isMouseOver (true) || gesture || hasKeyboardFocus (false);
    const auto side = beside() ? juce::Justification::centredLeft : juce::Justification::centred;
    const auto write = [&] (const juce::String& t, juce::Rectangle<int> r) { g.drawFittedText (t, beside() ? r : r.expanded (4, 0), side, 1, 0.7f); };
    if (caption.isNotEmpty() && (! compact() || ! showValue))
    {
        g.setColour (theme::dim.withMultipliedAlpha (std::max (strength, theme::faded))); g.setFont (theme::label (10.5f));
        write (caption, captionArea());
    }
    if (! showValue) return;
    g.setColour (strength < 1 ? theme::dim.withMultipliedAlpha (theme::faded) : beside() ? colour() : theme::text); g.setFont (theme::value (10.5f));
    write (line >= 0 && gesture ? ui.p.parameter (P::matrix (line)).getText (ui.p.parameter (P::matrix (line)).getValue(), 0) : param.getText (param.getValue(), 0), valueArea());
}
void Floater::paintKnob (juce::Graphics& g, float strength)
{
    const bool over = isMouseOver (true);
    const auto d = disc(), cap = d.reduced (4);
    const auto c = d.getCentre();
    const auto own = colour();
    const float v = param.getValue(), radius = d.getWidth() / 2 - 1.2f;

    // The cap, and its line.
    g.setColour (juce::Colours::black.withAlpha (0.45f * strength)); g.fillEllipse (cap.translated (0, 1.4f));
    g.setColour ((over && isEnabled() ? theme::line : theme::control).withMultipliedAlpha (std::max (0.6f, strength))); g.fillEllipse (cap);
    const float at = angleOf (v), size = cap.getWidth() / 2;
    g.setColour (theme::text.withMultipliedAlpha (strength));
    g.drawLine ({ c.getPointOnCircumference (size * 0.42f, at), c.getPointOnCircumference (size - 1.8f, at) }, 1.8f);
    // The track, lit from zero: in the middle when the value has a sign.
    g.setColour (theme::line); arc (g, c, radius, angleOf (0), angleOf (1), 1.8f);
    const float zero = angleOf (param.info().min < 0 && param.info().max > 0 ? param.info().toNorm (0) : 0);
    if (std::fabs (at - zero) > 0.01f) { g.setColour (own.withMultipliedAlpha (strength)); arc (g, c, radius, std::min (at, zero), std::max (at, zero), 2.4f); }

    const auto lines = ui.routesTo (param.index);
    const float between = ring (int (lines.size()));
    for (size_t k = 0; k < lines.size(); ++k)
    {
        const auto& r = ui.patch().routes[size_t (lines[k])];
        const float amount = ui.p.parameter (P::matrix (lines[k])).info().toReal (ui.p.parameter (P::matrix (lines[k])).getValue());
        const float from = angleOf (r.bipolar ? v - amount / 2 : v), to = angleOf (r.bipolar ? v + amount / 2 : v + amount);
        g.setColour (sourceColour (r.source).withAlpha (r.on ? 1.0f : 0.3f));
        arc (g, c, d.getWidth() / 2 + between * (float (k) + 0.65f), std::min (from, to), std::max (std::max (from, to), std::min (from, to) + 0.1f), between * (overRim ? 0.9f : 0.7f));
    }
    if (! lines.empty() || ui.p.engine.shownDriven (param.index)) // where it is now
    {
        g.setColour (theme::text.withMultipliedAlpha (strength));
        g.fillEllipse (juce::Rectangle<float> (4.6f, 4.6f).withCentre (c.getPointOnCircumference (radius, angleOf (ui.now (param.index)))));
    }
    if (ui.dragging && param.info().modulatable)
    {
        const bool here = ui.hovered == param.index;
        g.setColour (sourceColour (ui.dragging).withAlpha (here ? 0.3f : 0.12f)); g.fillEllipse (d.expanded (4));
        g.setColour (sourceColour (ui.dragging).withAlpha (here ? 1.0f : 0.6f)); g.drawEllipse (d.expanded (3), here ? 2.4f : 1.2f);
    }
}

int Floater::lineAt (juce::Point<float> p)
{
    const auto d = disc();
    const auto lines = ui.routesTo (param.index);
    if (lines.empty()) return -1;
    if (flat())
    {
        if (p.y < d.getBottom() - 5 || ! getLocalBounds().toFloat().contains (p)) return -1;
        return lines[size_t (juce::jlimit (0, int (lines.size()) - 1, int ((p.x - d.getX()) / d.getWidth() * float (lines.size()))))];
    }
    const float r = fader ? p.x - d.getRight() : p.getDistanceFrom (d.getCentre()) - d.getWidth() / 2;
    if (r < -1.0f || r > 9 || (beside() && p.x > float (captionArea().getX()) - 1)) return -1;
    return lines[size_t (juce::jlimit (0, int (lines.size()) - 1, int (std::max (0.0f, r) / ring (int (lines.size())))))];
}

void Floater::set (float n) { param.change (param.info().snap (juce::jlimit (0.0f, 1.0f, n))); }

void Floater::mouseMove (const juce::MouseEvent& e)
{
    const bool over = lineAt (e.position) >= 0;
    if (over != overRim) { overRim = over; repaint(); }
}
void Floater::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    gesture.reset();
    if (e.mods.isPopupMenu()) { parameterMenu (ui, param.index, *this); return; }
    if (e.mods.isCommandDown()) { ui.p.setParam (param.index, param.getDefaultValue()); return; }
    toggled = false;
    lastY = e.y;
    line = lineAt (e.position);
    auto& q = line >= 0 ? ui.p.parameter (P::matrix (line)) : param;
    dragValue = q.getValue();
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { q.index });
    if (line < 0) e.source.enableUnboundedMouseMovement (true, true);
}
void Floater::mouseDrag (const juce::MouseEvent& e)
{
    if (! gesture) return;
    if (line >= 0 && e.mods.isAltDown())
    {
        // Alt: unipolar or bipolar, once per gesture.
        if (! std::exchange (toggled, true)) ui.p.edit ([l = line] (Patch& s) { s.routes[size_t (l)].bipolar ^= true; });
        return;
    }
    dragValue = juce::jlimit (0.0f, 1.0f, dragValue + float (lastY - e.y) * (e.mods.isShiftDown() ? 0.0005f : 0.005f));
    lastY = e.y;
    if (line >= 0) { ui.p.parameter (P::matrix (line)).change (dragValue); repaint(); }
    else set (dragValue);
}
void Floater::mouseUp (const juce::MouseEvent&)
{
    if (! gesture) return;
    gesture.reset();
    line = -1;
    repaint();
}
void Floater::mouseDoubleClick (const juce::MouseEvent& e) { if (isEnabled() && ! e.mods.isPopupMenu() && ! e.mods.isCommandDown()) editText(); }
void Floater::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (const float d = ui.wheel (w); isEnabled() && d != 0) ui.p.setParam (param.index, param.getValue() + (d > 0 ? 1 : -1) * step (e.mods.isShiftDown()));
}
bool Floater::keyPressed (const juce::KeyPress& k)
{
    const float s = step (k.getModifiers().isShiftDown());
    if (k.getKeyCode() == juce::KeyPress::upKey) ui.p.setParam (param.index, param.getValue() + s);
    else if (k.getKeyCode() == juce::KeyPress::downKey) ui.p.setParam (param.index, param.getValue() - s);
    else if (k.getKeyCode() == juce::KeyPress::returnKey) editText();
    else if (k.getKeyCode() == juce::KeyPress::deleteKey) ui.p.setParam (param.index, param.getDefaultValue());
    else if (k.getKeyCode() == juce::KeyPress::F10Key && k.getModifiers().isShiftDown()) parameterMenu (ui, param.index, *this);
    else return false;
    return true;
}

void Floater::editText() { ui.typeValue (param.index, *this, beside() ? valueArea().withSizeKeepingCentre (valueArea().getWidth(), 18).translated (-4, 0) : getLocalBounds().removeFromBottom (18)); }

namespace
{
struct ParamValue final : juce::AccessibilityValueInterface
{
    ParamValue (Ui& u, int i) : ui (u), param (u.p.parameter (i)) {}
    bool isReadOnly() const override { return false; }
    double getCurrentValue() const override { return param.getValue(); }
    juce::String getCurrentValueAsString() const override { return param.getText (param.getValue(), 0); }
    void setValue (double v) override { ui.p.setParam (param.index, float (v)); }
    void setValueAsString (const juce::String& s) override { float n; if (param.parse (s, n)) ui.p.setParam (param.index, n); }
    AccessibleValueRange getRange() const override { return { { 0, 1 }, 0.01 }; }
    Ui& ui;
    Parameter& param;
};
}
std::unique_ptr<juce::AccessibilityHandler> Floater::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions(),
                                                         juce::AccessibilityHandler::Interfaces { std::make_unique<ParamValue> (ui, param.index) });
}

// --- Switch
Switch::Switch (Ui& u, int i, juce::String c, juce::String help) : Button (c), Live (u), param (u.p.parameter (i))
{
    setButtonText (c);
    setTitle (param.getName (64));
    setTooltip (help.isEmpty() ? param.getName (64) : param.getName (64) + ": " + help);
    setClickingTogglesState (false);
    setToggleable (true);
    setToggleState (param.getValue() > 0.5f, juce::dontSendNotification);
    colour = parameterColour (i);
}
void Switch::tick() { if (const bool on = param.getValue() > 0.5f; on != getToggleState()) setToggleState (on, juce::dontSendNotification); }
void Switch::clicked() { ui.p.setParam (param.index, param.getValue() > 0.5f ? 0.0f : 1.0f); tick(); }
void Switch::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) parameterMenu (ui, param.index, *this);
    else if (e.mods.isCommandDown()) ui.p.setParam (param.index, param.getDefaultValue());
    else Button::mouseDown (e);
}
void Switch::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto r = getLocalBounds().toFloat();
    const bool on = getToggleState();
    const auto own = colour;
    if (pill)
    {
        const juce::Rectangle<float> p (getButtonText().isEmpty() ? r.getCentreX() - 12 : 2.0f, r.getCentreY() - 6.5f, 24, 13);
        g.setColour (on ? own : over ? theme::line.brighter (0.15f) : theme::line); g.fillRoundedRectangle (p, 6.5f);
        g.setColour (on ? theme::background : theme::dim); g.fillEllipse (on ? p.getRight() - 11 : p.getX() + 2, p.getY() + 2, 9, 9);
        g.setColour (on ? theme::text : theme::dim); g.setFont (theme::label (12, true));
        g.drawText (getButtonText(), getLocalBounds().withTrimmedLeft (32), juce::Justification::centredLeft, false);
    }
    else
    {
        g.setColour (on ? theme::tint (own) : over ? theme::line : theme::control); g.fillRoundedRectangle (r, theme::corner);
        g.setColour (on ? own : theme::dim); g.setFont (theme::label (juce::jmin (11.0f, r.getHeight() - 4), on));
        g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    }
    if (hasKeyboardFocus (false)) theme::focus (g, r);
}

// --- Choice
Choice::Choice (Ui& u, int i, juce::String c, juce::String help) : Button (u.p.parameter (i).getName (64)), Live (u), param (u.p.parameter (i)), caption (std::move (c))
{
    setTitle (param.getName (64));
    setTooltip (help.isEmpty() ? param.getName (64) : param.getName (64) + ": " + help);
}
void Choice::tick() { if (param.getValue() != shown) { shown = param.getValue(); repaint(); } }
void Choice::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) parameterMenu (ui, param.index, *this);
    else if (e.mods.isCommandDown()) ui.p.setParam (param.index, param.getDefaultValue());
    else Button::mouseDown (e);
}
void Choice::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (const float d = ui.wheel (w); d != 0) ui.p.setParam (param.index, param.getValue() + (d > 0 ? -1.0f : 1.0f) / float (param.getNumSteps() - 1));
}
bool Choice::keyPressed (const juce::KeyPress& k)
{
    // Typing goes straight to the item: "1/8" and return.
    if (! k.getModifiers().isCommandDown() && juce::CharacterFunctions::isLetterOrDigit (k.getTextCharacter()))
    {
        ui.typeValue (param.index, *this, getLocalBounds().removeFromBottom (20));
        return true;
    }
    const int step = k.isKeyCode (juce::KeyPress::downKey) ? 1 : k.isKeyCode (juce::KeyPress::upKey) ? -1 : 0;
    if (step == 0 || k.getModifiers().isAnyModifierKeyDown()) return Button::keyPressed (k);
    const int n = param.getNumSteps(), now = int (std::lround (param.getValue() * float (n - 1))), next = juce::jlimit (0, n - 1, now + step);
    if (next != now) ui.p.setParam (param.index, float (next) / float (n - 1));
    return true;
}
void Choice::clicked()
{
    juce::PopupMenu m;
    const int now = int (param.info().toReal (param.getValue()) - param.info().min + 0.5f), n = param.getNumSteps();
    for (int i = 0; i < n; ++i)
    {
        const float norm = float (i) / float (n - 1);
        juce::PopupMenu::Item item (param.getText (norm, 0));
        item.setTicked (i == now).setAction ([this, norm] { ui.p.setParam (param.index, norm); });
        if (n > 20 && i > 0 && i % 16 == 0) item.shouldBreakAfter = false;
        m.addItem (item);
    }
    ui.showMenu (m, *this);
}
void Choice::paintButton (juce::Graphics& g, bool over, bool)
{
    auto r = getLocalBounds();
    if (caption.isNotEmpty())
    {
        g.setColour (theme::dim);
        g.setFont (theme::label (10.5f));
        g.drawText (caption, r.removeFromTop (14).withTrimmedLeft (1), juce::Justification::centredLeft, false);
    }
    const auto f = r.toFloat();
    g.setColour (over ? theme::line : theme::control); g.fillRoundedRectangle (f, theme::corner);
    if (ui.dragging && param.info().modulatable) { g.setColour (sourceColour (ui.dragging)); g.drawRoundedRectangle (f.reduced (1), theme::corner, ui.hovered == param.index ? 2.5f : 1.2f); }
    else if (hasKeyboardFocus (false)) theme::focus (g, f);
    g.setColour (theme::dim); theme::icon (g, theme::Icon::Down, f.withLeft (f.getRight() - 18));
    g.setColour (theme::text); g.setFont (theme::label (11.5f));
    g.drawText (prefix + param.getText (param.getValue(), 0), r.withTrimmedLeft (8).withTrimmedRight (18), juce::Justification::centredLeft, true);
}

// --- Push
Push::Push (juce::String t, std::function<void()> a, juce::String help) : Button (t)
{
    setButtonText (t);
    setTitle (help.isEmpty() ? t : help);
    setTooltip (help);
    onClick = std::move (a);
    for (auto [sign, i] : { std::pair { "<", theme::Icon::Left }, { ">", theme::Icon::Right }, { "x", theme::Icon::Close }, { "<>", theme::Icon::Swap }, { "...", theme::Icon::More } }) if (t == sign) icon = i;
}
void Push::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat();
    const bool lit = selected || down;
    if (! flat || lit || over) { g.setColour (lit ? theme::tint (colour) : over && isEnabled() ? theme::line : theme::control); g.fillRoundedRectangle (r, theme::corner); }
    if (hasKeyboardFocus (false)) theme::focus (g, r);
    g.setColour (! isEnabled() ? theme::dim : lit ? colour : flat && ! over ? theme::dim : theme::text);
    if (icon != theme::Icon::None) { theme::icon (g, icon, r); return; }
    g.setFont (theme::label (juce::jmin (11.5f, r.getHeight() - 5), selected));
    g.drawText (getButtonText(), getLocalBounds().reduced (4, 0), juce::Justification::centred, true);
}

// --- ModTab
ModTab::ModTab (Ui& u, int s, juce::String c, std::function<void()> f) : Live (u), source (s), caption (std::move (c)), select (std::move (f))
{
    setWantsKeyboardFocus (true);
    setTitle (sourceInfo (s).name);
    setTooltip (juce::String (sourceInfo (s).name) + ": drag it onto a control to modulate that control");
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}
void ModTab::tick()
{
    if (! ui.visible (*this)) return;
    const int n = ui.countFrom (source);
    const float l = n > 0 || (source >= Source::Env1 && source <= Source::Env4) ? ui.p.engine.shownSource (source) : 0;
    if (n == count && std::fabs (l - level) < 0.01f) return;
    count = n; level = l;
    repaint();
}
void ModTab::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const auto c = sourceColour (source);
    const bool over = isMouseOver();
    g.setColour (selected ? theme::tint (c) : over ? theme::line : theme::control);
    g.fillRoundedRectangle (r, theme::corner);
    // Its dot is the handle. Once it drives something, it says how many times, and a bar follows its level.
    auto t = getLocalBounds().withTrimmedLeft (17).withTrimmedRight (1);
    if (count > 0)
    {
        const auto badge = juce::Rectangle<float> (count > 9 ? 17.0f : 13.0f, 13).withPosition (r.getX() + 4, r.getCentreY() - 6.5f);
        g.setColour (c); g.fillRoundedRectangle (badge, 6.5f);
        const float w = r.getWidth() - 12;
        g.setColour (c.withAlpha (0.25f)); g.fillRoundedRectangle (r.getX() + 6, r.getBottom() - 2.5f, w, 1.5f, 0.75f);
        g.setColour (c); g.fillRoundedRectangle (r.getX() + 6, r.getBottom() - 2.5f, w * juce::jlimit (0.0f, 1.0f, level), 1.5f, 0.75f);
        g.setColour (theme::background); g.setFont (theme::label (9.5f, true));
        g.drawText (juce::String (count), badge, juce::Justification::centred, false);
        t.setLeft (int (badge.getRight()) + 3);
    }
    else { g.setColour (c); g.fillEllipse (juce::Rectangle<float> (7, 7).withCentre ({ r.getX() + 9.5f, r.getCentreY() })); }
    if (hasKeyboardFocus (false)) theme::focus (g, r);
    g.setColour (selected ? c : count > 0 || over ? theme::text : theme::dim);
    g.setFont (theme::label (11, selected));
    const bool room = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), caption) <= float (t.getWidth());
    g.drawText (room ? caption : caption.substring (0, 1) + caption.fromLastOccurrenceOf (" ", false, false), t, juce::Justification::centredLeft, false); // E1, L1
}
void ModTab::mouseDown (const juce::MouseEvent& e) 
{
    copying = false;
    if (! e.mods.isPopupMenu()) { if (select) select(); }
    else if (menu) menu();
}
void ModTab::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    const auto at = ui.root.getLocalPoint (this, e.getPosition());
    if (! ui.dragging && e.getDistanceFromDragStart() > 4) { copying = copied && e.mods.isAltDown(); ui.dragStart (source); }
    ui.dragMove (at);
}
void ModTab::mouseUp (const juce::MouseEvent& e)
{
    const auto at = ui.root.getLocalPoint (this, e.getPosition());
    if (! ui.dragging) return;
    if (copying) { ui.dragEnd ({ -1, -1 }); copied (at); }
    else ui.dragEnd (at);
}
bool ModTab::keyPressed (const juce::KeyPress& k)
{
    if (k != juce::KeyPress::returnKey && k != juce::KeyPress::spaceKey) return false;
    if (select) select();
    return true;
}
std::unique_ptr<juce::AccessibilityHandler> ModTab::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::radioButton,
        juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this] { if (select) select(); }));
}
}
