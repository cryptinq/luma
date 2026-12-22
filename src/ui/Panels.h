#pragma once
#include "ui/Curves.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace houle
{
// A wavetable: the present image, or the whole table as the relief of a sea floor.
class WaveView final : public juce::Component, public juce::SettableTooltipClient, public DropTarget, private Live
{
public:
    WaveView (Ui&, int osc);
    void paint (juce::Graphics&) override;
    void resized() override { relief = {}; }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    int dropParam() const override { return P::osc (osc, P::OscPosition); }
    bool threeD = true;
    void refresh() { relief = {}; repaint(); }
private:
    void tick() override;
    void drawRelief (const Wavetable&);
    juce::Point<float> place (float x, float y, float z) const;
    int osc;
    std::shared_ptr<const Wavetable> table;
    juce::Image relief;
    float shown = -1, start = 0;
    bool on = true;
    std::unique_ptr<Gesture> gesture;
};

class OscPanel final : public juce::Component, private Live
{
public:
    OscPanel (Ui&, int osc, std::function<void()> select);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void setExpanded (bool);
private:
    void tick() override;
    int osc;
    bool expanded = false;
    std::function<void()> select;
    Switch on, smooth, track;
    Push table, view;
    WaveView wave;
    juce::OwnedArray<Floater> knobs;
    Choice law, stack, memory;
    juce::String tableName;
};

class OscPage final : public juce::Component
{
public:
    explicit OscPage (Ui&);
    void resized() override;
private:
    void choose (int);
    juce::OwnedArray<OscPanel> oscs;
    int chosen = 0;
};

// The band at the bottom: macros, modulators, keyboard.
class MacroPanel final : public juce::Component, private Live
{
public:
    explicit MacroPanel (Ui&);
    ~MacroPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void tick() override;
    struct Name;
    juce::OwnedArray<Floater> knobs;
    juce::OwnedArray<Name> names;
};

class ModPanel final : public juce::Component, private Live
{
public:
    explicit ModPanel (Ui&);
    ~ModPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void choose (int source);
private:
    void tick() override;
    struct EnvPane;
    struct LfoPane;
    juce::OwnedArray<ModTab> tabs, others;
    std::unique_ptr<juce::Component> pane;
    int chosen = Source::Env1, visibleLfos = 6;
};

class VoicePanel final : public juce::Component
{
public:
    explicit VoicePanel (Ui&);
    ~VoicePanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    Ui& ui;
    Switch mono, legato, always, scaled;
    Floater time, curve, voices;
    juce::MidiKeyboardComponent keys;
};

class MatrixPage final : public juce::Component
{
public:
    explicit MatrixPage (Ui&);
    ~MatrixPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void show (int line);
private:
    struct Row;
    Ui& ui;
    juce::Component list;
    juce::Viewport view;
    juce::OwnedArray<Row> rows;
    juce::OwnedArray<Push> headers;
};

class GlobalPage final : public juce::Component
{
public:
    explicit GlobalPage (Ui&);
    ~GlobalPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    Ui& ui;
    Choice quality, offline, steal;
    Switch same;
    juce::OwnedArray<Floater> knobs;
    ShapeEditor velocity, note;
    juce::OwnedArray<Push> zooms;
    juce::ToggleButton calm { "Reduce animations" };
};
}
