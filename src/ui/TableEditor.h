#pragma once
#include "state/TableFile.h"
#include "ui/Controls.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace houle
{
// The wavetable of an oscillator, image by image: drawn, by harmonics, by formula. It covers the page;
// the keyboard stays below, so that every change is heard.
class TableEditor final : public juce::Component, public juce::FileDragAndDropTarget, private Live
{
public:
    enum Tool { Flat, RampUp, RampDown, Free, Sine, HalfSine, CurveUp, CurveDown, Noise, Smooth, Join, numTools }; // the first ten are those of table::Pen

    TableEditor (Ui&, std::function<void()> close);
    ~TableEditor() override;
    void open (int osc);
    int oscillator() const { return osc; }

    // What the buttons and menus do. Each is one step of undo.
    void change (const std::function<void (table::Frames&)>&);
    void process (table::Process, bool all);
    void harmonics (table::Harmonics, int from = 1);
    void choose (int frame, bool extend = false);
    table::Range chosen() const { return { std::min (selected, anchor), std::max (selected, anchor) }; }
    void copyImages();
    void pasteImages();
    bool applyFormula (const juce::String&); // false when it cannot be read: the message says where
    void import (const juce::Array<juce::File>&, table::Import);
    void capture (bool whole);
    const juce::String& message() const { return said; }
    double typedSize() const;                // of an image, when the formula field holds a number or a note

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    int gridX = 16, gridY = 8;
    Tool tool = Free;

private:
    struct Canvas;
    struct Bars;
    struct Strip;
    void tick() override;
    void take (std::shared_ptr<const Wavetable>);
    void begin();                            // a gesture of the mouse
    void drawn (int from, int to);           // samples just changed in `work`
    void publish (bool now);
    void end();
    void say (const juce::String&, int at = -1);
    void askImport (const juce::Array<juce::File>&);
    void showImages(); void showProcesses (bool all); void showMorph(); void showSort(); void showImport(); void showExport(); void showFormulas(); void showHarmonics (int harmonic, juce::Component& at);
    juce::String name() const;

    std::function<void()> close;
    int osc = 0, selected = 0, anchor = 0;
    std::shared_ptr<const Wavetable> shown;
    table::Frames work;                      // the image being drawn, while the mouse is down
    bool drawing = false, waiting = false;
    juce::uint32 published = 0;
    int loading = 0;
    juce::String said;
    juce::OwnedArray<Push> tools, grids;
    juce::OwnedArray<Push> buttons;
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<Bars> amplitudes, phases;
    std::unique_ptr<Strip> strip;
    juce::Viewport stripView;
    juce::TextEditor formula;
    std::unique_ptr<juce::FileChooser> chooser;
};

// The formulas offered, and those the user has kept.
struct NamedFormula { juce::String name, text; };
const std::vector<NamedFormula>& factoryFormulas();
}
