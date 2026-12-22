#pragma once
#include "ui/Panels.h"

namespace houle
{
// One effect: its switch, its choices, its display and its knobs. What has no use for the present
// choices is hidden.
class EffectPanel final : public juce::Component, public ModuleTarget, private Live
{
public:
    static constexpr int height = 124;
    EffectPanel (Ui&, int slot, int type);
    ~EffectPanel() override;
    int module() const override { return module::Fx1 + slot; }
    void paint (juce::Graphics&) override;
    void resized() override;
    const int slot, type;

private:
    void tick() override;
    void editCurve (int which);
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
private:
    struct Row;
    struct List;
    void tick() override;
    void rebuild();
    void addMenu();
    std::array<std::pair<int, int>, kFxSlots> built {}; // slot and type of each panel
    int count = -1;
    void rackMenu();
    Push add, rack;
    std::unique_ptr<List> list;
    juce::Component stack;
    juce::Viewport listView, view;
    juce::OwnedArray<EffectPanel> panels;
};
}
