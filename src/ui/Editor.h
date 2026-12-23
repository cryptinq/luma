#pragma once
#include "ui/Mixer.h"
#include "ui/Sequence.h"
#include "ui/Browser.h"
#include "ui/Effects.h"
#include "ui/TableEditor.h"

namespace luma
{
// Everything is laid out on a fixed canvas, then scaled as a whole from 75 to 200 %.
class Content final : public juce::Component
{
public:
    static constexpr int width = 1280, height = 840;
    explicit Content (Processor&);
    ~Content() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool showPage (const juce::String& name); // "osc", "mix", "fx", "arp", "clip", "matrix", "global"
    void editTable (int osc);            // over the page; -1 closes it
    void browse (bool);                  // the presets, over the page
    Browser& presets() { return *browser; }
    void showModulator (int source) { mods->choose (source); }
    Ui ui;
private:
    struct Meter;
    struct TakeHandle;
    std::unique_ptr<Push> undo, redo, init;
    std::unique_ptr<Meter> meter;
    std::unique_ptr<Floater> volume;
    std::unique_ptr<TakeHandle> take;
    void showTabs();
    int page = 0;
    std::vector<juce::Rectangle<int>> capsules; // of the header
    juce::OwnedArray<Push> tabs;
    juce::OwnedArray<juce::Component> pages;
    std::unique_ptr<MacroPanel> macros;
    std::unique_ptr<ModPanel> mods;
    std::unique_ptr<VoicePanel> voices;
    std::unique_ptr<TableEditor> tableEditor;
    std::unique_ptr<Browser> browser;
    std::unique_ptr<PresetBar> bar;
};

class Editor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }
    void frame() { content.ui.tick(); }
private:
    void timerCallback() override;
    Processor& processor;
    juce::SharedResourcePointer<theme::Look> look;
public:
    Content content;
private:
    std::unique_ptr<juce::TooltipWindow> tips;
    void applyPreferences();
    int count = 0, age = 0;
};
}
