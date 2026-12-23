#include "ui/Editor.h"
#include "state/SampleFile.h"
#include "state/State.h"

namespace luma
{
static const char* const pageNames[] = { "Osc", "Mix", "FX", "Arp", "Clip", "Matrix", "Global" };

struct Content::Meter final : juce::Component, Live
{
    explicit Meter (Ui& u) : Live (u) { setTitle ("Output level"); }
    void tick() override
    {
        const int v = ui.p.engine.activeVoices();
        float now[2] { ui.p.engine.shownPeak (0), ui.p.engine.shownPeak (1) };
        bool changed = v != voices;
        for (int c = 0; c < 2; ++c)
        {
            const float n = std::max (now[c], level[c] * 0.93f);
            changed |= std::fabs (n - level[c]) > 1e-4f;
            level[c] = n < 1e-5f ? 0 : n;
        }
        voices = v;
        if (changed) repaint();
    }
    void paint (juce::Graphics& g) override
    {
        for (int c = 0; c < 2; ++c)
        {
            theme::meter (g, { 0, 6 + float (c) * 7, float (getWidth()), 4 }, level[c]);
        }
        g.setColour (theme::dim);
        g.setFont (theme::value (10.5f));
        g.drawText (juce::String (voices) + (voices == 1 ? " voice" : " voices"), 0, 19, getWidth(), 14, juce::Justification::centredLeft);
    }
    float level[2] {};
    int voices = -1;
};

// What was just played, as a WAV file: dragged to a track of the host or to a folder.
struct Content::TakeHandle final : juce::Button, Live
{
    explicit TakeHandle (Ui& u) : Button ("Last take"), Live (u)
    {
        setTitle ("What was just played, as a WAV file"); setWantsKeyboardFocus (true);
        setTooltip ("Drag it to a track or a folder: what was just played, a minute at most. Click to save it");
        onClick = [this] { if (! dragged) save(); };
    }
    void tick() override { if (const int n = int (ui.p.takes.length() * 10); n != tenths) { tenths = n; setEnabled (n > 0); repaint(); } }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (over && tenths > 0 ? theme::line : theme::control); g.fillRoundedRectangle (r, theme::corner);
        if (hasKeyboardFocus (false)) theme::focus (g, r);
        g.setColour (tenths > 0 ? theme::text : theme::dim); g.setFont (theme::label (11));
        g.drawText (tenths > 0 ? "WAV " + juce::String (tenths / 10.0, 1) + " s" : juce::String ("WAV"), getLocalBounds().withTrimmedLeft (20), juce::Justification::centredLeft);
        g.setColour (theme::dim); theme::icon (g, theme::Icon::Grip, r.withWidth (22));
    }
    juce::Result write (const juce::File& f)
    {
        std::vector<float> l, r;
        const double rate = ui.p.takes.get (l, r);
        if (rate <= 0) return juce::Result::fail ("Nothing was played yet");
        return state::writeWav (f, l, r, rate);
    }
    void mouseDown (const juce::MouseEvent& e) override { dragged = false; Button::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged || tenths <= 0 || e.getDistanceFromDragStart() < 6) return;
        dragged = true;
        // A name of its own each time: the project of the host keeps reading the file it was given.
        const auto name = juce::File::createLegalFileName (juce::String::fromUTF8 (ui.patch().name.c_str())).trimCharactersAtEnd (". ");
        const auto f = state::userFolder().getChildFile ("Takes").getNonexistentChildFile ((name.isEmpty() ? juce::String (LUMA_NAME) : name) + juce::Time::getCurrentTime().formatted (" %Y-%m-%d %H.%M.%S"), ".wav");
        if (const auto r = write (f); r.failed()) { tell (ui, r.getErrorMessage(), *this); return; }
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void save()
    {
        chooser = std::make_unique<juce::FileChooser> ("Save what was just played", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("take.wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [c = SafePointer<TakeHandle> (this)] (const juce::FileChooser& f)
        {
            if (c == nullptr || f.getResult() == juce::File()) return;
            if (const auto r = c->write (f.getResult().withFileExtension ("wav")); r.failed()) tell (c->ui, r.getErrorMessage(), *c);
        });
    }
    int tenths = -1;
    bool dragged = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

Content::Content (Processor& p) : ui (p, *this)
{
    setWantsKeyboardFocus (true); setTitle ("Luma");
    undo = std::make_unique<Push> ("Undo", [&p] { p.undo(); }, "Undo");
    redo = std::make_unique<Push> ("Redo", [&p] { p.redo(); }, "Redo");
    undo->icon = theme::Icon::Undo; redo->icon = theme::Icon::Redo;
    init = std::make_unique<Push> ("Init", [&p] { p.initialise(); }, "Start again from an empty sound");
    meter = std::make_unique<Meter> (ui);
    take = std::make_unique<TakeHandle> (ui); addAndMakeVisible (*take);
    volume = std::make_unique<Floater> (ui, P::MasterVolume, "Volume");
    macros = std::make_unique<MacroPanel> (ui); mods = std::make_unique<ModPanel> (ui); voices = std::make_unique<VoicePanel> (ui);
    pages.add (new OscPage (ui)); pages.add (new MixPage (ui)); pages.add (new FxPage (ui)); pages.add (new ArpPage (ui)); pages.add (new ClipPage (ui)); pages.add (new MatrixPage (ui)); pages.add (new GlobalPage (ui));
    for (int i = 0; i < pages.size(); ++i)
    {
        addChildComponent (pages[i]);
        addAndMakeVisible (tabs.add (new Push (pageNames[i], [this, i] { showPage (pageNames[i]); })));
        tabs.getLast()->flat = true;
    }
    for (juce::Component* c : { (juce::Component*) undo.get(), (juce::Component*) redo.get(), (juce::Component*) init.get(), (juce::Component*) meter.get(), (juce::Component*) volume.get(), (juce::Component*) macros.get(), (juce::Component*) mods.get(), (juce::Component*) voices.get() })
        addAndMakeVisible (c);
    ui.showInMatrix = [this] (int line) { showPage ("Matrix"); static_cast<MatrixPage*> (pages[5])->show (line); };
    ui.showPage = [this] (const juce::String& name) { showPage (name); };
    ui.showRack = [this] (int rack) { showPage ("FX"); static_cast<FxPage*> (pages[2])->showRack (rack); };
    ui.editTable = [this] (int osc) { editTable (osc); };
    ui.importTyped = [this] (int osc, const juce::Array<juce::File>& f) { editTable (osc); tableEditor->importTyped (f); };
    tableEditor = std::make_unique<TableEditor> (ui, [this] { editTable (-1); });
    addChildComponent (*tableEditor);
    browser = std::make_unique<Browser> (ui, [this] { browse (false); });
    bar = std::make_unique<PresetBar> (ui, *browser, [this] { browse (! browser->isVisible()); });
    addChildComponent (*browser); addAndMakeVisible (*bar);
    showPage ("Osc");
    setSize (width, height);
}
Content::~Content() { ui.closePopup(); }

bool Content::showPage (const juce::String& name)
{
    int which = -1;
    for (int i = 0; i < pages.size(); ++i) if (name.equalsIgnoreCase (pageNames[i])) which = i;
    if (which < 0) return false;
    if (tableEditor->isVisible()) editTable (-1);
    browser->setVisible (false);
    page = which;
    showTabs();
    return true;
}
void Content::showTabs()
{
    const bool over = tableEditor->isVisible() || browser->isVisible();
    for (int i = 0; i < pages.size(); ++i) { pages[i]->setVisible (i == page && ! over); tabs[i]->selected = i == page && ! browser->isVisible(); tabs[i]->repaint(); }
}
void Content::editTable (int osc)
{
    browser->setVisible (false);
    // What is under it neither shows nor costs anything.
    tableEditor->setVisible (osc >= 0);
    for (juce::Component* c : { (juce::Component*) macros.get(), (juce::Component*) mods.get() }) c->setVisible (osc < 0);
    showTabs();
    if (osc >= 0) { tableEditor->open (osc); if (tableEditor->isShowing()) tableEditor->grabKeyboardFocus(); }
}
void Content::browse (bool on)
{
    if (tableEditor->isVisible()) editTable (-1);
    browser->setVisible (on);
    showTabs();
    if (on) { browser->open(); if (browser->isShowing()) browser->grabKeyboardFocus(); }
}
bool Content::keyPressed (const juce::KeyPress& k)
{
    const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
    if (k == juce::KeyPress ('z', cmd, 0)) return ui.p.undo(), true;
    if (k == juce::KeyPress ('z', cmd | shift, 0) || k == juce::KeyPress ('y', cmd, 0)) return ui.p.redo(), true;
    return false;
}
void Content::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);
    // What belongs together shares a capsule.
    g.setColour (theme::panel);
    for (auto& r : capsules) g.fillRoundedRectangle (r.toFloat(), 9);
    g.setColour (theme::text);
    g.setFont (theme::label (19, true));
    g.drawText (LUMA_NAME, 16, 0, 70, 48, juce::Justification::centredLeft);
}
void Content::resized()
{
    capsules.clear();
    int x = 78;
    const auto capsule = [&] (int w) { const juce::Rectangle<int> r (x, 8, w, 32); capsules.push_back (r); x += w + 8; return r.reduced (4); };
    auto r = capsule (7 * 58 + 8);
    for (auto* t : tabs) t->setBounds (r.removeFromLeft (58).reduced (1, 0));
    bar->setBounds (capsule (342));
    r = capsule (124);
    undo->setBounds (r.removeFromLeft (32)); r.removeFromLeft (2); redo->setBounds (r.removeFromLeft (32)); r.removeFromLeft (4); init->setBounds (r);
    take->setBounds (capsule (92));
    volume->setBounds (width - 98, 5, 90, 38);
    meter->setBounds (x + 4, 6, volume->getX() - x - 12, 36);
    const int in = width - 16, gap = 6, top = 48;
    for (auto* p : pages) p->setBounds (8, top, in, 490);
    browser->setBounds (8, top, in, 490);
    const int low = top + 490 + gap;
    macros->setBounds (8, low, 252, 226);
    mods->setBounds (8 + 252 + gap, low, in - 252 - gap, 226);
    tableEditor->setBounds (8, top, in, 490 + gap + 226);
    voices->setBounds (8, low + 226 + gap, in, height - 8 - (low + 226 + gap));
}

Editor::Editor (Processor& p) : AudioProcessorEditor (p), processor (p), content (p)
{
    // Read first: the limits below resize the editor once, before its real size is known.
    const int w = p.editorWidth > 0 ? p.editorWidth.load() : content.ui.prefs.width > 0 ? content.ui.prefs.width : Content::width;
    setLookAndFeel (&*look);
    addAndMakeVisible (content);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (double (Content::width) / Content::height);
    setResizeLimits (Content::width * 3 / 4, Content::height * 3 / 4, Content::width * 2, Content::height * 2);
    setSize (w, w * Content::height / Content::width);
    applyPreferences();
    startTimerHz (60);
}
Editor::~Editor() { setLookAndFeel (nullptr); }
void Editor::applyPreferences()
{
    // Another instance, in this host or in another one, may have changed them.
    if (const auto p = state::preferences(); ! (p == content.ui.prefs)) { content.ui.prefs = p; content.ui.reducedMotion = p.calm; }
    if (content.ui.prefs.tips != (tips != nullptr)) { if (tips) tips.reset(); else tips = std::make_unique<juce::TooltipWindow> (&content, 700); }
}
void Editor::timerCallback() { if (++age % 30 == 0) applyPreferences(); if (! content.ui.reducedMotion || ++count % 15 == 0) frame(); }
void Editor::resized()
{
    content.setTransform (juce::AffineTransform::scale (float (getWidth()) / Content::width));
    processor.editorWidth = getWidth();
}
}
