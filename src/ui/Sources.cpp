#include "core/PostWarp.h"
#include "ui/Sources.h"
#include "core/Warp.h"
#include "state/SampleFile.h"
#include "state/ModuleFile.h"
#include "state/State.h"

namespace houle
{
using juce::Justification;

// --- Modules
static module::Copy& clipboard() { static module::Copy c; return c; } // shared by the instances. Message thread only.

void loadModulePreset (Ui& ui, int m, const juce::File& f, juce::Component& at)
{
    const juce::Component::SafePointer<juce::Component> c (&at);
    // It may hold an instrument of a few hundred megabytes.
    ui.p.replaced (m); // the last one that is asked for wins
    ui.forThisSound (m, [&ui, m, c, f]() -> std::function<void()>
    {
        struct Read { module::Copy part; juce::StringArray missing; juce::Result result = juce::Result::ok(); };
        auto r = std::make_shared<Read>();
        r->result = state::loadModule (f, r->part, r->missing);
        return [&ui, m, c, r]
        {
            if (m >= module::Fx1 && ui.p.patch().fx.slots[size_t (m - module::Fx1)].type < 0) return; // adding the effect was undone
            if (r->result.wasOk() && module::takes (ui.p, m, r->part)) { module::paste (ui.p, m, r->part, false); if (r->missing.isEmpty()) return; }
            if (c) tell (ui, r->result.failed() ? r->result.getErrorMessage() : r->missing.isEmpty() ? juce::String ("This preset is for another kind of module") : "It plays without " + r->missing.joinIntoString (", "), *c);
        };
    }, [&ui, c] { if (c) tell (ui, "There is not enough memory for this preset", *c); });
}

void moduleMenu (Ui& ui, int m, juce::Component& at)
{
    juce::PopupMenu menu;
    auto* p = &ui.p;
    const int slot = m - module::Fx1;
    menu.addSectionHeader (slot < 0 ? juce::String (module::name (m)) : juce::String (fxTypes()[size_t (std::max (0, ui.patch().fx.slots[size_t (slot)].type))].name));
    menu.addItem ("Initialise", [p, m] { module::initialise (*p, m); });
    menu.addSeparator();
    menu.addItem ("Copy", [p, m] { clipboard() = module::copy (*p, m); });
    const bool fits = module::takes (*p, m, clipboard());
    menu.addItem ("Paste", fits, false, [p, m] { module::paste (*p, m, clipboard(), false); });
    menu.addItem ("Paste with modulations", fits, false, [p, m] { module::paste (*p, m, clipboard(), true); });
    if (slot >= 0)
    {
        menu.addSeparator();
        menu.addItem ("Duplicate", [p, slot] { module::duplicateEffect (*p, slot); });
        menu.addItem ("Remove", [p, slot] { module::removeEffect (*p, slot); });
    }
    if (m <= module::OscC)
    {
        menu.addSeparator();
        for (int o = 0; o <= module::OscC; ++o) if (o != m) menu.addItem ("Swap with " + juce::String (module::name (o)), [p, m, o] { module::swapOscs (*p, m, o); });
    }
    menu.addSeparator();
    addPresets (ui, menu, state::moduleFolder (m, slot < 0 ? -1 : ui.patch().fx.slots[size_t (slot)].type), at, [&ui, m, c = juce::Component::SafePointer<juce::Component> (&at)] (juce::File f)
    {
        if (c) loadModulePreset (ui, m, f, *c);
    }, [p, m] (juce::File f) { return state::saveModule (f, p->sound(), m); });
    menu.addSeparator();
    addLock (ui, menu, module::lockOfModule (m));
    ui.showMenu (menu, at);
}

ModuleButton::ModuleButton (Ui& u, int m) : Button (module::name (m)), ui (u), module (m)
{
    setTitle (juce::String (module::name (m)) + " menu");
    setTooltip (m <= module::OscC ? "Initialise, copy, swap. Drag it onto another oscillator to copy this one there, with Alt to take the modulations along" : "Initialise, copy, paste");
}
void ModuleButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    g.setColour (hasKeyboardFocus (false) || down ? theme::action : over ? theme::text : theme::dim);
    const auto c = getLocalBounds().toFloat().getCentre();
    if (ui.p.locks[size_t (module::lockOfModule (module))]) // a padlock
    {
        g.setColour (theme::action);
        g.fillRoundedRectangle (c.x - 5, c.y - 1, 10, 7, 1.5f);
        g.drawRoundedRectangle (c.x - 3, c.y - 6, 6, 8, 3, 1.5f);
        return;
    }
    for (int i = -1; i <= 1; ++i) g.fillRect (c.x - 5, c.y + float (i) * 4 - 0.75f, 10.0f, 1.5f);
}
int ModuleButton::under (const juce::MouseEvent& e) const
{
    for (auto* c = ui.root.getComponentAt (ui.root.getLocalPoint (e.eventComponent, e.getPosition())); c != nullptr; c = c->getParentComponent())
        if (auto* t = dynamic_cast<ModuleTarget*> (c)) return t->module() != module && module::alike (t->module(), module) ? t->module() : -1;
    return -1;
}
void ModuleButton::mouseDrag (const juce::MouseEvent& e)
{
    if (! moving && (module > module::OscC || e.getDistanceFromDragStart() < 6)) return;
    moving = true;
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    if (const int t = under (e); t != ui.moduleTarget) { ui.moduleTarget = t; ui.root.repaint(); }
}
void ModuleButton::mouseUp (const juce::MouseEvent& e)
{
    Button::mouseUp (e); // sees `moving`, and opens no menu
    if (! std::exchange (moving, false)) return;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    ui.moduleTarget = -1;
    ui.root.repaint();
    if (const int t = under (e); t >= 0) module::paste (ui.p, t, module::copy (ui.p, module), e.mods.isAltDown());
}
void drawModuleTarget (juce::Graphics& g, const Ui& ui, int m, juce::Rectangle<int> r)
{
    if (ui.moduleTarget != m) return;
    g.setColour (theme::action);
    g.drawRoundedRectangle (r.toFloat().reduced (1), 4, 2);
}

// --- Warps
WarpSlot::WarpSlot (Ui& u, int o, int s)
    : Live (u), osc (o), slot (s), name ("Off", [this] { showModes(); }, "Warp " + juce::String (s + 1) + ": deforms the wave"),
      curve ("CURVE", [this] { editCurve(); }, "Draw the curve of this warp"),
      amount (u, P::osc (o, P::warp (s, P::WarpAmount)), "WARP " + juce::String (s + 1)), var (u, P::osc (o, P::warp (s, P::WarpVar)), "VAR")
{
    for (juce::Component* c : { (juce::Component*) &name, (juce::Component*) &curve, (juce::Component*) &amount, (juce::Component*) &var }) addAndMakeVisible (c);
    tick();
}
void WarpSlot::tick()
{
    const auto& q = ui.p.parameter (P::osc (osc, P::warp (slot, P::WarpKind)));
    const int m = int (q.info().toReal (q.getValue()) + 0.5f);
    const auto& t = ui.p.parameter (P::osc (osc, P::OscType));
    const int now = int (t.info().toReal (t.getValue()) + 0.5f);
    if (m == mode && now == type) return;
    mode = m; type = now;
    const auto& i = warpInfo (m);
    const bool heard = m != WarpMode::Off && suits (m);
    name.setButtonText (heard || m == WarpMode::Off ? juce::String (i.name) : juce::String (i.name) + " (off)");
    amount.setEnabled (heard); amount.repaint();
    var.setCaption (i.var);
    var.setVisible (*i.var != 0);
    curve.setVisible (WarpMode::isRemap (m));
}
// Some only make sense on a cycle, others on a spectrum.
bool WarpSlot::suits (int m) const { return type == P::TypeWavetable ? ! WarpMode::isSpectral (m) : type == P::TypeSpectral ? WarpMode::isSpectral (m) : PostWarp::fits (m); }
void WarpSlot::choose (int m)
{
    ui.p.beginEdit();
    const auto& q = ui.p.parameter (P::osc (osc, P::warp (slot, P::WarpKind)));
    ui.p.setParam (P::osc (osc, P::warp (slot, P::WarpKind)), q.info().toNorm (float (m)));
    // Where the mode does nothing yet, unless the amount already means the same thing.
    if (mode < 0 || juce::String (warpInfo (m).group) != warpInfo (mode).group || warpInfo (m).amount != warpInfo (mode).amount)
        ui.p.setParam (P::osc (osc, P::warp (slot, P::WarpAmount)), warpInfo (m).amount);
    ui.p.endEdit();
}
void WarpSlot::showModes()
{
    juce::PopupMenu menu, sub;
    juce::StringArray groups;
    for (int m = 1; m < WarpMode::Count; ++m) groups.addIfNotAlreadyThere (warpInfo (m).group);
    menu.addItem ("Off", true, mode == 0, [this] { choose (0); });
    for (auto& group : groups)
    {
        sub.clear();
        for (int m = 1; m < WarpMode::Count; ++m)
            if (suits (m) && group == warpInfo (m).group && (WarpMode::source (m) != osc || group == "PD")) // only PD makes sense on oneself
                sub.addItem (warpInfo (m).name, true, m == mode, [this, m] { choose (m); });
        if (sub.getNumItems() > 0) menu.addSubMenu (group, sub, true, nullptr, mode > 0 && group == warpInfo (mode).group);
    }
    ui.showMenu (menu, name);
}
void WarpSlot::editCurve()
{
    const auto i = size_t (osc * 2 + slot);
    auto e = std::make_unique<ShapeEditor> (ui, [this, i] { return ui.patch().remaps[i]; }, [this, i] (const Shape& s) { ui.p.edit ([&] (Patch& p) { p.remaps[i] = s; }); });
    e->setSize (220, 180);
    ui.showPopup (std::move (e), ui.root.getLocalArea (this, curve.getBounds()));
}
void WarpSlot::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (20).reduced (1, 0));
    r.removeFromTop (2);
    amount.setBounds (r.removeFromLeft (r.getWidth() / 2));
    var.setBounds (r);
    curve.setBounds (r.withSizeKeepingCentre (std::min (r.getWidth() - 4, 48), 20));
}

// --- Sub
static void grid (juce::Rectangle<int> r, juce::OwnedArray<Floater>& knobs)
{
    const int rows = (knobs.size() + 1) / 2, h = r.getHeight() / rows, w = r.getWidth() / 2;
    for (int i = 0; i < knobs.size(); ++i) knobs[i]->setBounds (r.getX() + i % 2 * w, r.getY() + i / 2 * h, w, h - 2);
}

SubPanel::SubPanel (Ui& u) : Live (u), on (u, P::sub (P::SubOn), "SUB", "a plain oscillator under the others"), menu (u, module::Sub), shape (u, P::sub (P::SubShape))
{
    for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &menu, (juce::Component*) &shape }) addAndMakeVisible (c);
    const auto add = [&] (int p, const char* c, const char* h = "") { addAndMakeVisible (knobs.add (new Floater (u, P::sub (p), c, h))); };
    add (P::SubOctave, "OCT"); add (P::SubCoarse, "COARSE"); add (P::SubPhase, "PHASE", "where a note starts in the cycle"); add (P::SubPan, "PAN"); add (P::SubLevel, "LEVEL");
}
void SubPanel::tick() {}
void SubPanel::paint (juce::Graphics& g) { drawPanel (g, getLocalBounds()); drawModuleTarget (g, ui, module(), getLocalBounds()); }
void SubPanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    on.setBounds (top.removeFromLeft (42)); menu.setBounds (top.removeFromRight (22));
    r.removeFromTop (4);
    shape.setBounds (r.removeFromTop (20));
    r.removeFromTop (2);
    grid (r, knobs);
}

// --- Noise
static juce::File noiseFolder() { return state::userFolder().getChildFile ("Noises"); }
static const char* const audioFiles = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";

NoisePanel::NoisePanel (Ui& u)
    : Live (u), on (u, P::noise (P::NoiseOn), "NOISE", "a noise or a recording"), loop (u, P::noise (P::NoiseLoop), "LOOP", "starts again at the end, instead of playing once"),
      track (u, P::noise (P::NoiseKeyTrack), "KEY", "the pitch follows the keyboard"), menu (u, module::Noise), name ("", [this] { showNoises(); }, "Which noise. An audio file can also be dropped here")
{
    for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &loop, (juce::Component*) &track, (juce::Component*) &menu, (juce::Component*) &name }) addAndMakeVisible (c);
    const auto add = [&] (int p, const char* c, const char* h = "") { addAndMakeVisible (knobs.add (new Floater (u, P::noise (p), c, h))); };
    add (P::NoiseStart, "START", "where a note starts in the recording"); add (P::NoiseStartRandom, "RANDOM", "how much the start varies"); add (P::NoiseCoarse, "COARSE"); add (P::NoiseFine, "FINE");
    add (P::NoisePan, "PAN"); add (P::NoiseLevel, "LEVEL");
}
void NoisePanel::tick()
{
    if (const auto& n = ui.patch().noise; n != shown) { shown = n; name.setButtonText (n ? juce::String::fromUTF8 (n->name().c_str()) : "-"); }
}
void NoisePanel::showNoises()
{
    juce::PopupMenu m;
    const auto& names = Sample::noiseNames();
    for (int i = 0; i < int (names.size()); ++i)
    {
        if (i > 0 && i % 10 == 0) m.addColumnBreak();
        m.addItem (names[size_t (i)], true, shown && shown->name() == names[size_t (i)], [this, i] { useNoise (i); });
    }
    auto files = noiseFolder().findChildFiles (juce::File::findFiles, true, audioFiles);
    files.sort();
    if (! files.isEmpty()) m.addSeparator();
    for (auto& f : files) m.addItem (f.getRelativePathFrom (noiseFolder()).upToLastOccurrenceOf (".", false, false), [this, f] { load (f); });
    m.addSeparator();
    m.addItem ("Load a file...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a noise", noiseFolder(), audioFiles);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) load (c.getResult()); });
    });
    ui.showMenu (m, name);
}
void NoisePanel::useNoise (int i)
{
    ui.p.replaced (module::Noise); ++loading; shown = nullptr; // also when it was there already: the name is written again
    ui.p.edit ([&] (Patch& p) { p.noise = Sample::noise (i); });
}
void NoisePanel::load (const juce::File& f)
{
    name.setButtonText ("Loading...");
    ui.p.replaced (module::Noise); ++loading;
    const std::function<void()> over = [mine = loading, self = juce::Component::SafePointer<NoisePanel> (this)] { if (self && mine == self->loading) self->shown = nullptr; };
    ui.forThisSound (module::Noise, [f, id = loading, self = juce::Component::SafePointer<NoisePanel> (this)]() -> std::function<void()>
    {
        juce::String error;
        auto s = state::loadSample (f, error);
        return [s, error, id, self]
        {
            if (self == nullptr || id != self->loading) return;
            self->shown = nullptr; // shows the name again, whatever happened
            if (s) { self->ui.p.edit ([&] (Patch& p) { p.noise = s; }); return; }
            juce::PopupMenu m;
            m.addSectionHeader (error);
            self->ui.showMenu (m, self->name);
        };
    }, over, over);
}
bool NoisePanel::isInterestedInFileDrag (const juce::StringArray& f) { return f.size() == 1 && juce::File (f[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"); }
void NoisePanel::filesDropped (const juce::StringArray& f, int, int) { load (juce::File (f[0])); }
void NoisePanel::paint (juce::Graphics& g) { drawPanel (g, getLocalBounds()); drawModuleTarget (g, ui, module(), getLocalBounds()); }
void NoisePanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    on.setBounds (top.removeFromLeft (50)); menu.setBounds (top.removeFromRight (22));
    r.removeFromTop (4);
    name.setBounds (r.removeFromTop (20));
    r.removeFromTop (3);
    auto switches = r.removeFromTop (18);
    loop.setBounds (switches.removeFromLeft (switches.getWidth() / 2).withTrimmedRight (2)); track.setBounds (switches.withTrimmedLeft (2));
    r.removeFromTop (2);
    grid (r, knobs);
}
}
