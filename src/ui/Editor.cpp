#include "ui/Editor.h"

namespace houle
{
static const char* const pageNames[] = { "OSC", "MIX", "FX", "ARP", "CLIP", "MATRIX", "GLOBAL" };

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
            const juce::Rectangle<float> b (0, 6 + float (c) * 8, float (getWidth()), 6);
            g.setColour (theme::well);
            g.fillRoundedRectangle (b, 2);
            const float x = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level[c], -60.0f) + 60) / 66);
            g.setColour (level[c] > 1 ? theme::action : theme::wave);
            g.fillRoundedRectangle (b.withWidth (b.getWidth() * x), 2);
        }
        g.setColour (theme::dim);
        g.setFont (theme::value (10.5f));
        g.drawText (juce::String (voices) + (voices == 1 ? " voice" : " voices"), 0, 24, getWidth(), 14, juce::Justification::centredLeft);
    }
    float level[2] {};
    int voices = -1;
};

Content::Content (Processor& p) : ui (p, *this)
{
    setWantsKeyboardFocus (true);
    undo = std::make_unique<Push> ("UNDO", [&p] { p.undo(); }, "Undo");
    redo = std::make_unique<Push> ("REDO", [&p] { p.redo(); }, "Redo");
    init = std::make_unique<Push> ("INIT", [&p] { p.initialise(); }, "Start again from an empty sound");
    meter = std::make_unique<Meter> (ui);
    volume = std::make_unique<Floater> (ui, P::MasterVolume, "");
    macros = std::make_unique<MacroPanel> (ui); mods = std::make_unique<ModPanel> (ui); voices = std::make_unique<VoicePanel> (ui);
    pages.add (new OscPage (ui)); pages.add (new MixPage (ui)); pages.add (new FxPage (ui)); pages.add (new ArpPage (ui)); pages.add (new ClipPage (ui)); pages.add (new MatrixPage (ui)); pages.add (new GlobalPage (ui));
    for (int i = 0; i < pages.size(); ++i)
    {
        addChildComponent (pages[i]);
        addAndMakeVisible (tabs.add (new Push (pageNames[i], [this, i] { showPage (pageNames[i]); })));
        tabs.getLast()->colour = theme::wave;
    }
    for (juce::Component* c : { (juce::Component*) undo.get(), (juce::Component*) redo.get(), (juce::Component*) init.get(), (juce::Component*) meter.get(), (juce::Component*) volume.get(), (juce::Component*) macros.get(), (juce::Component*) mods.get(), (juce::Component*) voices.get() })
        addAndMakeVisible (c);
    ui.showInMatrix = [this] (int line) { showPage ("MATRIX"); static_cast<MatrixPage*> (pages[5])->show (line); };
    ui.showPage = [this] (const juce::String& name) { showPage (name); };
    ui.showRack = [this] (int rack) { showPage ("FX"); static_cast<FxPage*> (pages[2])->showRack (rack); };
    ui.editTable = [this] (int osc) { editTable (osc); };
    ui.importTyped = [this] (int osc, const juce::Array<juce::File>& f) { editTable (osc); tableEditor->importTyped (f); };
    tableEditor = std::make_unique<TableEditor> (ui, [this] { editTable (-1); });
    addChildComponent (*tableEditor);
    browser = std::make_unique<Browser> (ui, [this] { browse (false); });
    bar = std::make_unique<PresetBar> (ui, *browser, [this] { browse (! browser->isVisible()); });
    addChildComponent (*browser); addAndMakeVisible (*bar);
    showPage ("OSC");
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
    g.setColour (theme::panel);
    g.fillRect (0, 0, width, 48);
    g.setColour (theme::text);
    g.setFont (theme::label (22, true));
    g.drawText (juce::String (HOULE_NAME).toLowerCase(), 14, 0, 90, 48, juce::Justification::centredLeft);
}
void Content::resized()
{
    int x = 98;
    for (auto* t : tabs) { t->setBounds (x, 11, 52, 26); x += 54; }
    undo->setBounds (790, 12, 50, 24); redo->setBounds (844, 12, 50, 24); init->setBounds (904, 12, 44, 24);
    meter->setBounds (970, 4, 150, 42);
    volume->setBounds (1128, 0, 64, 48);
    for (auto* p : pages) p->setBounds (8, 56, width - 16, 416);
    tableEditor->setBounds (8, 56, width - 16, 636);
    browser->setBounds (8, 56, width - 16, 416);
    bar->setBounds (484, 11, 298, 26);
    macros->setBounds (8, 480, 248, 212);
    mods->setBounds (264, 480, width - 272, 212);
    voices->setBounds (8, 698, width - 16, 58);
}

Editor::Editor (Processor& p) : AudioProcessorEditor (p), processor (p), content (p)
{
    // Read first: the limits below resize the editor once, before its real size is known.
    const int w = p.editorWidth > 0 ? p.editorWidth.load() : Content::width;
    setLookAndFeel (&*look);
    addAndMakeVisible (content);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (double (Content::width) / Content::height);
    setResizeLimits (Content::width * 3 / 4, Content::height * 3 / 4, Content::width * 2, Content::height * 2);
    setSize (w, w * Content::height / Content::width);
    startTimerHz (60);
}
Editor::~Editor() { setLookAndFeel (nullptr); }
void Editor::timerCallback() { if (! content.ui.reducedMotion || ++count % 15 == 0) frame(); }
void Editor::resized()
{
    content.setTransform (juce::AffineTransform::scale (float (getWidth()) / Content::width));
    processor.editorWidth = getWidth();
}
}
