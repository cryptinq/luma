#include "ui/Ui.h"
#include "state/ModuleFile.h"
#include "core/Stop.h"

namespace luma
{
Live::Live (Ui& u) : ui (u) { u.live.push_back (this); }
Live::~Live() { ui.live.erase (std::remove (ui.live.begin(), ui.live.end(), this), ui.live.end()); }

Gesture::Gesture (Ui& ui, std::initializer_list<int> list) : p (ui.p), params (list)
{
    p.beginEdit();
    for (int i : params) p.parameter (i).beginChangeGesture();
}
Gesture::~Gesture()
{
    for (int i : params) p.parameter (i).endChangeGesture();
    p.endEdit();
}

void Ui::showPopup (std::unique_ptr<juce::Component> c, juce::Rectangle<int> around, const juce::Component* owner)
{
    closePopup();
    popupOwner = owner;
    popupContent = std::move (c);
    popup = std::make_unique<juce::CallOutBox> (*popupContent, around, &root);
    popup->setVisible (true);
    popup->enterModalState (false);
}
void Ui::closePopup() { popup.reset(); popupContent.reset(); }

void Ui::typeValue (int param, juce::Component& over, juce::Rectangle<int> place)
{
    field = std::make_unique<juce::TextEditor>();
    root.addAndMakeVisible (*field);
    field->setBounds (root.getLocalArea (&over, place));
    field->setFont (theme::value (11));
    field->setTitle (p.parameter (param).getName (64));
    field->setText (p.parameter (param).getText (p.parameter (param).getValue(), 0), false);
    field->selectAll();
    field->grabKeyboardFocus();
    const auto close = [this, f = field.get(), w = std::weak_ptr<int> (alive)] { juce::MessageManager::callAsync ([this, f, w] { if (w.lock() && field.get() == f) field.reset(); }); };
    field->onReturnKey = [this, param, close]
    {
        float n;
        if (p.parameter (param).parse (field->getText(), n)) p.setParam (param, n);
        close();
    };
    field->onEscapeKey = close;
    field->onFocusLost = close;
}

const Patch& Ui::patch()
{
    if (const int v = p.version(); v != seen) { seen = v; copy = p.patch(); }
    return copy;
}
std::vector<int> Ui::routesTo (int param)
{
    std::vector<int> r;
    const auto& routes = patch().routes;
    for (int i = 0; i < int (routes.size()); ++i) if (routes[size_t (i)].used() && routes[size_t (i)].dest == param) r.push_back (i);
    return r;
}
int Ui::countFrom (int source)
{
    int n = 0;
    for (auto& r : patch().routes) n += r.used() && (r.source == source || r.aux == source);
    return n;
}
bool Ui::isModulated (int param)
{
    for (auto& r : patch().routes) if (r.used() && r.on && r.dest == param) return true;
    return false;
}
float Ui::now (int param)
{
    auto& q = p.parameter (param);
    return p.engine.shownDriven (param) || (isModulated (param) && p.engine.activeVoices() > 0) ? q.info().toNorm (p.engine.shownValue (param)) : q.getValue();
}

bool Ui::visible (const juce::Component& c) const
{
    for (auto* x = &c; x != nullptr && x != &root; x = x->getParentComponent()) if (! x->isVisible()) return false;
    return true;
}
void Ui::tick()
{
    std::vector<std::function<void()>> now;
    { const std::lock_guard l (finished.lock); now.swap (finished.list); }
    for (auto& f : now) if (f) f();
    std::erase_if (jobs, [] (auto& j) { if (! j->done) return false; j->thread.join(); return true; });
    for (size_t i = 0; i < live.size(); ++i) live[i]->tick();
    if (const auto l = p.locked(); l != locks) { locks = l; root.repaint(); }
}
Ui::~Ui()
{
    stopping = true;
    for (auto& j : jobs) j->thread.join();
}
void Ui::inBackground (std::function<std::function<void()>()> work, std::function<void()> failed)
{
    jobs.push_back (std::make_unique<Job>());
    auto& job = *jobs.back();
    const auto run = [this, &job, work = std::move (work), failed]
    {
        stopFlag = &stopping;
        std::function<void()> f;
        try { f = work(); } catch (...) { f = failed; }
        { const std::lock_guard l (finished.lock); finished.list.push_back (std::move (f)); }
        job.done = true;
    };
    try { job.thread = std::thread (run); } catch (...) { jobs.pop_back(); failed(); }
}
void Ui::forThisSound (int module, std::function<std::function<void()>()> work, std::function<void()> failed, std::function<void()> gone)
{
    inBackground ([this, work = std::move (work), gone = std::move (gone), module, at = p.soundNumber (module)]() -> std::function<void()>
    {
        return [this, f = work(), gone, module, at] { if (p.soundNumber (module) != at) { if (gone) gone(); } else if (f) f(); };
    }, std::move (failed));
}

void Ui::showMenu (juce::PopupMenu& m, juce::Component& at)
{
    m.setLookAndFeel (&at.getLookAndFeel());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (at).withDeletionCheck (at).withParentComponent (&root));
}

// --- Dragging a modulator
namespace
{
struct Ghost final : juce::Component
{
    explicit Ghost (int s) : source (s) { setInterceptsMouseClicks (false, false); setSize (110, 24); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (sourceColour (source));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);
        g.setColour (theme::background);
        g.setFont (theme::label (12, true));
        g.drawText (sourceInfo (source).name, getLocalBounds(), juce::Justification::centred);
    }
    int source;
};
}
void Ui::dragStart (int source)
{
    dragging = source; hovered = -1;
    ghost = std::make_unique<Ghost> (source);
    root.addAndMakeVisible (*ghost);
    root.repaint();
}
void Ui::dragMove (juce::Point<int> at)
{
    if (! dragging) return;
    ghost->setCentrePosition (at.translated (0, -20));
    int now = -1;
    for (auto* c = root.getComponentAt (at); c != nullptr; c = c->getParentComponent())
        if (auto* t = dynamic_cast<DropTarget*> (c)) { now = t->dropParam(); break; }
    if (now >= 0 && ! p.parameter (now).info().modulatable) now = -1;
    if (now != hovered) { hovered = now; root.repaint(); }
}
void Ui::dragEnd (juce::Point<int> at)
{
    if (! dragging) return;
    dragMove (at);
    const int source = std::exchange (dragging, 0), dest = std::exchange (hovered, -1);
    ghost.reset();
    if (dest >= 0) p.addRoute (source, dest);
    root.repaint();
}

// All of the same lightness, so that none shouts louder than another.
juce::Colour sourceColour (int s)
{
    using namespace Source;
    static const juce::uint32 env[] = { 0xffffa552, 0xffff8a7a, 0xffe6c14e, 0xffec9a6c };
    static const juce::uint32 lfos[] = { 0xff5cb4ff, 0xff4fd0a8, 0xffb79bff, 0xffff93c9, 0xff8fd05e, 0xff7fa6ff, 0xff45cfd6, 0xffd79af5, 0xffb9c95a, 0xffff9aa5 };
    if (s >= Env1 && s <= Env4) return juce::Colour (env[s - Env1]);
    if (s >= Lfo1 && s <= LfoY10) return juce::Colour (lfos[(s - Lfo1) % kNumLfos]);
    if (s >= Macro1 && s <= Macro8) return juce::Colour (0xfff589a3);
    if (sourceInfo (s).audio) return juce::Colour (0xff7fd3b8);
    return juce::Colour (0xffc3c6d2);
}
juce::Colour moduleColour (int strip)
{
    static const juce::uint32 c[] = { 0xff2bc8dc, 0xfff98db4, 0xffc9bd4d, 0xff7cc576, 0xffb9bdca, 0xff93a1ff, 0xffc49bff };
    return juce::isPositiveAndBelow (strip, int (std::size (c))) ? juce::Colour (c[strip]) : theme::accent;
}

void addLock (Ui& ui, juce::PopupMenu& m, int lock)
{
    const bool on = ui.p.locks[size_t (lock)];
    m.addItem ("Lock " + juce::String (lock == module::Effects ? "all the effects" : module::lockName (lock)) + " when presets change", true, on, [&ui, lock, on] { ui.p.setLock (lock, ! on); });
}
void tell (Ui& ui, const juce::String& message, juce::Component& at)
{
    juce::PopupMenu m;
    m.addSectionHeader (message);
    ui.showMenu (m, at);
}
void Ui::setPrefs (const state::Preferences& n, juce::Component& at)
{
    prefs = n; reducedMotion = n.calm;
    if (! state::setPreferences (n)) tell (*this, "The preferences could not be saved to " + state::preferencesFile().getFullPathName(), at);
}
void addPresets (Ui& ui, juce::PopupMenu& m, const juce::File& folder, juce::Component& at, std::function<void (juce::File)> load, std::function<juce::Result (juce::File)> save)
{
    juce::PopupMenu list;
    for (auto& f : state::filesOf (folder)) list.addItem (f.getFileNameWithoutExtension(), [load, f] { load (f); });
    m.addSubMenu ("Load preset", list, list.getNumItems() > 0);
    m.addItem ("Save preset...", [&ui, folder, save, c = juce::Component::SafePointer<juce::Component> (&at)]
    {
        ui.question = std::make_unique<juce::AlertWindow> ("Save this part of the sound", "It will be in the menu of every part of the same kind.", juce::MessageBoxIconType::NoIcon, &ui.root);
        auto& w = *ui.question;
        w.addTextEditor ("name", "", "Name");
        w.addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w.addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w.enterModalState (true, juce::ModalCallbackFunction::create ([&ui, folder, save, c, alive = std::weak_ptr<int> (ui.alive)] (int answer)
        {
            if (alive.expired()) return;
            const auto n = juce::File::createLegalFileName (ui.question->getTextEditorContents ("name").trim()).trimCharactersAtEnd (". ");
            ui.question->setVisible (false);
            if (answer == 0 || n.isEmpty() || c == nullptr) return;
            const auto f = folder.getChildFile (n + "." LUMA_PRESET_EXTENSION);
            if (f.exists()) { tell (ui, "\"" + n + "\" is already there: choose another name", *c); return; }
            if (const auto r = save (f); r.failed()) tell (ui, r.getErrorMessage(), *c);
        }), false);
    });
}
void parameterMenu (Ui& ui, int param, juce::Component& at)
{
    juce::PopupMenu m;
    auto& q = ui.p.parameter (param);
    m.addSectionHeader (q.getName (64));
    m.addItem ("Enter a value...", [&ui, param, c = juce::Component::SafePointer<juce::Component> (&at)] { if (c) ui.typeValue (param, *c, c->getLocalBounds().withSizeKeepingCentre (std::max (70, c->getWidth()), 20)); });
    m.addItem ("Reset to default", [&ui, param] { ui.p.setParam (param, ui.p.parameter (param).getDefaultValue()); });
    if (const auto lines = ui.routesTo (param); ! lines.empty())
    {
        m.addSeparator();
        for (int line : lines)
        {
            const auto& r = ui.patch().routes[size_t (line)];
            juce::PopupMenu sub;
            sub.addItem (r.on ? "Disable" : "Enable", [&ui, line] { ui.p.edit ([line] (Patch& s) { s.routes[size_t (line)].on ^= true; }); });
            sub.addItem (r.bipolar ? "Make unipolar" : "Make bipolar", [&ui, line] { ui.p.edit ([line] (Patch& s) { s.routes[size_t (line)].bipolar ^= true; }); });
            sub.addItem ("Remove", [&ui, line] { ui.p.removeRoute (line); });
            sub.addItem ("Show in matrix", [&ui, line] { if (ui.showInMatrix) ui.showInMatrix (line); });
            m.addSubMenu (juce::String (sourceInfo (r.source).name) + "  " + ui.p.parameter (P::matrix (line)).getText (ui.p.parameter (P::matrix (line)).getValue(), 0), sub);
        }
        m.addItem ("Remove all modulations", [&ui, param]
        {
            ui.p.beginEdit();
            for (int line : ui.routesTo (param)) ui.p.removeRoute (line);
            ui.p.endEdit();
        });
    }
    if (q.info().modulatable)
    {
        juce::PopupMenu add;
        for (int s = 1; s < Source::Count; ++s) if (sourceInfo (s).available) add.addItem (sourceInfo (s).name, [&ui, s, param] { ui.p.addRoute (s, param); });
        m.addSubMenu ("Modulate with", add);
    }
    m.addSeparator();
    if (const int l = module::lockOf (param); l >= 0) addLock (ui, m, l);
    const int cc = ui.p.controllerOf (param);
    if (ui.p.learning() == param) m.addItem ("Cancel MIDI learn", [&ui] { ui.p.learn (-1); });
    else m.addItem (cc >= 0 ? "MIDI learn (now CC " + juce::String (cc) + ")" : juce::String ("MIDI learn"), [&ui, param] { ui.p.learn (param); });
    if (cc >= 0) m.addItem ("Forget the MIDI controller", [&ui, cc] { ui.p.assign (cc, -1); });
    ui.showMenu (m, at);
}
}
