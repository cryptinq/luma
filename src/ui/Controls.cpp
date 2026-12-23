#include "ui/Controls.h"

namespace houle
{
void drawPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (r.toFloat(), 4);
    if (title.isEmpty()) return;
    g.setColour (theme::dim);
    g.setFont (theme::label (12, true));
    g.drawText (title, r.removeFromTop (24).withTrimmedLeft (10), juce::Justification::centredLeft);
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
    if (v == shown && version == ui.p.version() && std::fabs (n - live) < 0.002f) return;
    shown = v; live = n; version = ui.p.version();
    repaint();
}

juce::Rectangle<float> Floater::disc() const
{
    auto area = getLocalBounds().toFloat();
    if (flat()) return area.withTrimmedTop (12).reduced (0.5f);
    area.removeFromBottom (caption.isEmpty() || compact() ? 12.0f : 24.0f);
    const float d = juce::jmin (area.getWidth(), area.getHeight()) - 8;
    return area.withSizeKeepingCentre (d, d);
}

float Floater::step (bool fine) const
{
    return param.isDiscrete() ? 1.0f / float (juce::jmax (1, param.getNumSteps() - 1)) : fine ? 0.002f : 0.02f;
}

// Angle, from the top, at which the rim crosses a level.
static float rimAngle (float level) { return std::acos (juce::jlimit (-1.0f, 1.0f, 2 * level - 1)); }

void Floater::paintField (juce::Graphics& g)
{
    const auto d = disc();
    const float v = param.getValue(), strength = isEnabled() && (! ui.dragging || param.info().modulatable) ? 1.0f : 0.35f;
    g.setColour (theme::dim.withMultipliedAlpha (std::max (strength, theme::faded))); g.setFont (theme::label (10.5f));
    g.drawText (caption, getLocalBounds().removeFromTop (12), juce::Justification::centred, false);
    juce::Path shape; shape.addRoundedRectangle (d, 3);
    g.setColour (theme::well); g.fillPath (shape);
    {
        const juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (shape);
        g.setColour (theme::wave.withAlpha (0.28f * strength)); g.fillRect (d.withWidth (d.getWidth() * v));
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
    g.setColour (offered ? sourceColour (ui.dragging) : hasKeyboardFocus (false) || ui.p.learning() == param.index ? theme::action : isMouseOver (true) ? theme::dim : theme::line);
    g.strokePath (shape, juce::PathStrokeType (here ? 2.5f : 1.0f));
    g.setColour (theme::text.withMultipliedAlpha (std::max (strength, theme::faded))); g.setFont (theme::value (10));
    auto text = line >= 0 && gesture ? ui.p.parameter (P::matrix (line)).getText (ui.p.parameter (P::matrix (line)).getValue(), 0) : param.getText (v, 0);
    if (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) > d.getWidth() - 2) text = text.upToFirstOccurrenceOf (" ", false, false); // the unit goes first
    g.drawText (text, d.toNearestInt(), juce::Justification::centred, false);
}
void Floater::paint (juce::Graphics& g)
{
    if (flat()) { paintField (g); return; }
    auto area = getLocalBounds().toFloat();
    const auto valueRow = area.removeFromBottom (12), captionRow = compact() ? valueRow : area.removeFromBottom (caption.isEmpty() ? 0.0f : 12.0f);
    const bool showValue = ! compact() || isMouseOver (true) || gesture || hasKeyboardFocus (false);
    const auto d = disc();
    const float v = param.getValue();
    const bool dim = ui.dragging && ! param.info().modulatable;
    const float strength = isEnabled() && ! dim ? 1.0f : 0.35f;

    juce::Path clip;
    clip.addEllipse (d);
    g.setColour (theme::well);
    g.fillPath (clip);
    {
        const juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (clip);
        // From the middle when the value has a sign.
        const float zero = param.info().min < 0 && param.info().max > 0 ? param.info().toNorm (0) : 0;
        const auto y = [&] (float n) { return d.getBottom() - n * d.getHeight(); };
        g.setColour (theme::wave.withAlpha (0.28f * strength));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (d.getX(), y (std::max (v, zero)), d.getRight(), y (std::min (v, zero))));
        g.setColour (theme::wave.withMultipliedAlpha (strength));
        g.fillRect (d.getX(), juce::jlimit (d.getY(), d.getBottom() - 2, y (v) - 1), d.getWidth(), 2.0f);
        if (ui.isModulated (param.index) || ui.p.engine.shownDriven (param.index))
        {
            g.setColour (theme::text);
            g.fillRect (d.getX(), y (ui.now (param.index)) - 0.75f, d.getWidth(), 1.5f);
        }
    }
    g.setColour (hasKeyboardFocus (false) ? theme::action : isMouseOver (true) ? theme::dim : theme::line);
    g.drawEllipse (d, 1.2f);

    int k = 0;
    for (int l : ui.routesTo (param.index))
    {
        const auto& r = ui.patch().routes[size_t (l)];
        const float amount = ui.p.parameter (P::matrix (l)).info().toReal (ui.p.parameter (P::matrix (l)).getValue());
        const float from = r.bipolar ? v - amount / 2 : v, to = r.bipolar ? v + amount / 2 : v + amount;
        const float a = rimAngle (from), b = rimAngle (to), radius = d.getWidth() / 2 + 2.2f + float (k / 2) * 2.8f, side = k % 2 ? -1.0f : 1.0f;
        juce::Path band;
        band.addCentredArc (d.getCentreX(), d.getCentreY(), radius, radius, 0, side * a, side * (std::fabs (b - a) < 0.08f ? a + 0.08f : b), true);
        g.setColour (sourceColour (r.source).withAlpha (r.on ? 1.0f : 0.3f));
        g.strokePath (band, juce::PathStrokeType (overRim ? 3.4f : 2.4f));
        ++k;
    }
    if (ui.dragging && param.info().modulatable)
    {
        const bool here = ui.hovered == param.index;
        g.setColour (sourceColour (ui.dragging).withAlpha (here ? 1.0f : 0.45f));
        g.drawEllipse (d.expanded (3), here ? 3.0f : 1.4f);
        if (here) { g.setColour (sourceColour (ui.dragging).withAlpha (0.25f)); g.fillEllipse (d); }
    }
    if (ui.p.learning() == param.index) { g.setColour (theme::action); g.drawEllipse (d.expanded (3), 2); }

    g.setColour (theme::dim.withMultipliedAlpha (std::max (strength, theme::faded)));
    g.setFont (theme::label (10.5f));
    if (! compact() || ! showValue) g.drawText (caption, captionRow, juce::Justification::centred, false);
    if (! showValue) return;
    g.setColour (theme::text.withMultipliedAlpha (std::max (strength, theme::faded)));
    g.setFont (theme::value (10));
    g.drawText (line >= 0 && gesture ? ui.p.parameter (P::matrix (line)).getText (ui.p.parameter (P::matrix (line)).getValue(), 0) : param.getText (v, 0),
                valueRow.expanded (6, 0), juce::Justification::centred, false);
}

int Floater::lineAt (juce::Point<float> p)
{
    const auto d = disc();
    if (flat())
    {
        const auto lines = ui.routesTo (param.index);
        if (lines.empty() || p.y < d.getBottom() - 5 || ! getLocalBounds().toFloat().contains (p)) return -1;
        return lines[size_t (juce::jlimit (0, int (lines.size()) - 1, int ((p.x - d.getX()) / d.getWidth() * float (lines.size()))))];
    }
    const auto c = p - d.getCentre();
    const float r = c.getDistanceFromOrigin() - d.getWidth() / 2;
    if (r < -1.5f || r > 9) return -1;
    const auto lines = ui.routesTo (param.index);
    if (lines.empty()) return -1;
    const int ring = std::max (0, int ((r - 0.8f) / 2.8f)), k = ring * 2 + (c.x < 0 ? 1 : 0);
    return lines[size_t (std::min (k, int (lines.size()) - 1))];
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

void Floater::editText() { ui.typeValue (param.index, *this, getLocalBounds().removeFromBottom (18)); }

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
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    g.setColour (on ? theme::action : theme::well);
    g.fillRoundedRectangle (r, 3);
    g.setColour (hasKeyboardFocus (false) ? theme::text : over ? theme::dim : on ? theme::action : theme::line);
    g.drawRoundedRectangle (r, 3, 1);
    g.setColour (on ? theme::background : theme::dim);
    g.setFont (theme::label (juce::jmin (11.0f, r.getHeight() - 4), on));
    g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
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
        g.drawText (caption, r.removeFromTop (12), juce::Justification::centredLeft, false);
    }
    const auto f = r.toFloat().reduced (0.5f);
    g.setColour (theme::well);
    g.fillRoundedRectangle (f, 3);
    const bool target = ui.dragging && param.info().modulatable;
    g.setColour (target ? sourceColour (ui.dragging) : hasKeyboardFocus (false) ? theme::action : over ? theme::dim : theme::line);
    g.drawRoundedRectangle (f, 3, target && ui.hovered == param.index ? 2.5f : 1);
    juce::Path arrow;
    arrow.addTriangle (f.getRight() - 12, f.getCentreY() - 2, f.getRight() - 5, f.getCentreY() - 2, f.getRight() - 8.5f, f.getCentreY() + 3);
    g.setColour (theme::dim);
    g.fillPath (arrow);
    g.setColour (theme::text);
    g.setFont (theme::label (11));
    g.drawText (prefix + param.getText (param.getValue(), 0), r.withTrimmedLeft (6).withTrimmedRight (14), juce::Justification::centredLeft, true);
}

// --- Push
Push::Push (juce::String t, std::function<void()> a, juce::String help) : Button (t)
{
    setButtonText (t);
    setTitle (help.isEmpty() ? t : help);
    setTooltip (help);
    onClick = std::move (a);
}
void Push::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float a = isEnabled() ? 1.0f : 0.35f;
    if (! flat || selected || down)
    {
        g.setColour (selected || down ? colour : theme::well);
        g.fillRoundedRectangle (r, 3);
    }
    if (! flat || over || hasKeyboardFocus (false))
    {
        g.setColour ((hasKeyboardFocus (false) ? theme::action : over ? theme::dim : theme::line).withMultipliedAlpha (a));
        g.drawRoundedRectangle (r, 3, 1);
    }
    g.setColour (isEnabled() ? selected || down ? theme::background : theme::text : theme::dim.withMultipliedAlpha (theme::faded));
    g.setFont (theme::label (juce::jmin (12.0f, r.getHeight() - 5), selected));
    g.drawText (getButtonText(), getLocalBounds().reduced (3, 0), juce::Justification::centred, true);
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
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto c = sourceColour (source);
    g.setColour (selected ? theme::panel.brighter (0.12f) : theme::panel);
    g.fillRoundedRectangle (r, 3);
    g.setColour (c.withAlpha (selected ? 1.0f : 0.55f));
    g.fillRoundedRectangle (r.withWidth (3), 1.5f);
    if (count > 0)
    {
        g.setColour (c.withAlpha (0.8f));
        g.fillRect (r.getX() + 3, r.getBottom() - 2, (r.getWidth() - 3) * juce::jlimit (0.0f, 1.0f, level), 2.0f);
    }
    if (selected || isMouseOver() || hasKeyboardFocus (false)) { g.setColour (hasKeyboardFocus (false) ? theme::action : c); g.drawRoundedRectangle (r, 3, 1); }
    auto t = getLocalBounds().withTrimmedLeft (8).withTrimmedRight (3);
    if (count > 0)
    {
        g.setColour (c);
        g.setFont (theme::value (10));
        g.drawText (juce::String (count), t.removeFromRight (count > 9 ? 13 : 8), juce::Justification::centredRight, false);
    }
    g.setColour (selected ? theme::text : theme::dim);
    g.setFont (theme::label (10.5f, selected));
    g.drawText (caption, t, juce::Justification::centredLeft, false);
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
