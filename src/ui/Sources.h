#pragma once
#include "plugin/Modules.h"
#include "ui/Curves.h"

namespace houle
{
// Initialise, copy, paste, swap: the same menu for every module.
void moduleMenu (Ui&, int module, juce::Component& at);
void loadModulePreset (Ui&, int module, const juce::File&, juce::Component& at);

// Opens that menu. Dragged onto another module of the same kind, it copies this one there.
class ModuleButton final : public juce::Button
{
public:
    ModuleButton (Ui&, int module);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void clicked() override { if (! moving) moduleMenu (ui, module, *this); }
private:
    int under (const juce::MouseEvent&) const;
    Ui& ui;
    int module;
    bool moving = false;
};
struct ModuleTarget { virtual ~ModuleTarget() = default; virtual int module() const = 0; };
void drawModuleTarget (juce::Graphics&, const Ui&, int module, juce::Rectangle<int>); // while something is dragged onto it

// One of the two warps of an oscillator: its mode, its amount, and what the mode needs besides.
class WarpSlot final : public juce::Component, private Live
{
public:
    WarpSlot (Ui&, int osc, int slot);
    void resized() override;
    void choose (int mode);
private:
    void tick() override;
    void showModes();
    void editCurve();
    int osc, slot, mode = -1;
    int type = -1;                       // of the oscillator
    bool suits (int mode) const;
    Push name, curve;
    Floater amount, var;
};

class SubPanel final : public juce::Component, public ModuleTarget, private Live
{
public:
    explicit SubPanel (Ui&);
    void paint (juce::Graphics&) override;
    void resized() override;
    int module() const override { return module::Sub; }
private:
    void tick() override;
    Switch on;
    ModuleButton menu;
    Choice shape;
    juce::OwnedArray<Floater> knobs;
};

class NoisePanel final : public juce::Component, public ModuleTarget, public juce::FileDragAndDropTarget, private Live
{
public:
    explicit NoisePanel (Ui&);
    void useNoise (int);
    void paint (juce::Graphics&) override;
    void resized() override;
    int module() const override { return module::Noise; }
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void load (const juce::File&);                       // read in the background
private:
    void tick() override;
    void showNoises();
    Switch on, loop, track;
    ModuleButton menu;
    Push name;
    juce::OwnedArray<Floater> knobs;
    std::shared_ptr<const Sample> shown;
    std::unique_ptr<juce::FileChooser> chooser;
    int loading = 0;                                     // the last file asked for wins
};
}
