#pragma once
#include "ui/Panels.h"

namespace houle
{
// One effect: its switch, its choices, its display and its knobs. What has no use for the present
// choices is hidden.
class EffectPanel final : public juce::Component, public ModuleTarget, public juce::FileDragAndDropTarget, private Live
{
public:
    static constexpr int height = 124;
    EffectPanel (Ui&, int slot, int type);
    ~EffectPanel() override;
    int module() const override { return module::Fx1 + slot; }
    void paint (juce::Graphics&) override;
    void resized() override;
    const int slot, type;
    void useRoom (int);
    void loadImpulse (const juce::File&);    // read in the background

private:
    void tick() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override; // an impulse response
    void filesDropped (const juce::StringArray&, int, int) override;
    void editCurve (int which);
    void impulseMenu();
    void setImpulse (std::shared_ptr<const Sample>);
    int real (int k) const;
    bool useful (int k) const;
    Switch on;
    ModuleButton menu;
    Push remove;
    std::unique_ptr<juce::Component> view;
    struct Control { int k; std::unique_ptr<juce::Component> part; };
    std::vector<Control> controls;       // in the order of the parameters
    std::unique_ptr<Push> filterType;
    juce::OwnedArray<Push> curves;
    Floater mix;
    std::vector<bool> shown;
    std::shared_ptr<const Sample> response;
    std::unique_ptr<juce::FileChooser> chooser;
    int loading = 0;                         // the last file asked for wins
};

// A rack: on the left the modules in the order of the sound, to be dragged; on the right all their settings.
class FxPage final : public juce::Component, private Live
{
public:
    explicit FxPage (Ui&);
    ~FxPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void show (int slot);                // brings its panel into view
    void showRack (int);
private:
    struct Row;
    struct List;
    void tick() override;
    void rebuild();
    void addMenu (const module::Place&, juce::Component& at);
    void rackMenu();
    // What the list shows, from top to bottom: modules, and the head of each lane of a splitter.
    struct Entry { int slot, type; module::Place place; int index; bool lane; bool operator== (const Entry&) const = default; };
    std::vector<Entry> entries() const;
    std::vector<Entry> built;
    bool never = true;
    int shownRack = 0;
    juce::OwnedArray<Push> racks;
    Push add, rack;
    std::unique_ptr<List> list;
    juce::Component stack;
    juce::Viewport listView, view;
    juce::OwnedArray<EffectPanel> panels;
};
}
