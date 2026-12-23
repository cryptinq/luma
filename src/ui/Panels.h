#pragma once
#include "core/Filter.h"
#include "core/Warp.h"
#include "state/TableFile.h"
#include "ui/Recordings.h"
#include "ui/Sources.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace luma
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
    bool warped() const { return warp.mode[0] != 0 || warp.mode[1] != 0; }
    void cycle (float position, bool smooth, std::vector<float>& out) const; // one turn of the wave, warps applied
    std::shared_ptr<const Wavetable> table;
    WarpSettings warp;                   // as it sounds now
    std::array<Shape, 2> curves;
    std::array<std::shared_ptr<const RemapSet>, 2> remaps;
    juce::Image relief;
    float shown = -1, start = 0;
    int reliefAge = 0;                   // frames since the relief was drawn
    bool reliefOld = false;
    bool on = true;
    std::unique_ptr<Gesture> gesture;
};

class OscPanel final : public juce::Component, public ModuleTarget, public juce::FileDragAndDropTarget, private Live
{
public:
    OscPanel (Ui&, int osc, std::function<void()> select);
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void loadTable (const juce::Array<juce::File>&, table::Import how = table::Import::Count); // Count: as it is
    void stepTable (int by);             // the one before or after, in the folder
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void setExpanded (bool);
    int module() const override { return osc; }
private:
    void tick() override;
    bool reliefAsked = true;             // the preference, as it was last seen
    void showTuning();
    void showParts();                    // those of the type of oscillator
    int type = 0;
    void showTables();
    void useBasicShapes();
    void offer (const juce::Array<juce::File>&); // loads a wavetable at once, asks how to cut anything else
    int loading = 0;
    juce::File asked;                    // the last one asked for
    int askedOurs = -1;                  // or its index among those that come with Luma; neither: the basic shapes
    void loadOurs (int index);
    void fetch (std::function<state::LoadedTable()>);
    std::shared_ptr<const Wavetable> askedIn; // the table in use since then: another one makes it void
    std::unique_ptr<juce::FileChooser> chooser;
    int osc, tuningMode = -1;
    bool expanded = false;
    std::function<void()> select;
    Switch on, smooth, track;
    Push table, view, swap, previous, next, edit;
    ModuleButton menu;
    WaveView wave;
    RecordingPart recording;
    Choice kind;
    WarpSlot warp1, warp2;
    juce::OwnedArray<Floater> knobs;
    Choice law, stack, memory, tuning;
    juce::String tableName;
    bool fetching = false; // a table is on its way
    int fetchingFor = 0;   // the sound it is for
};

struct FilterParams { int on, type, cutoff, resonance, drive, clean, var, mix, level, spread, y; }; // where they are in the registry
FilterParams paramsOf (int filter);
bool goesThrough (Ui&, int source, int filter);
void sendThrough (Ui&, int source, bool first, bool second);
void filterTypeMenu (Ui&, juce::Component& at, int now, std::function<void (int)> chosen); // by families

// The response of a filter as it is now. Dragging: cutoff across, resonance up.
class FilterView final : public juce::Component, public juce::SettableTooltipClient, public DropTarget, private Live
{
public:
    // filter: one of the two of the voices. get, set: the filter the user drew.
    using Drawn = std::shared_ptr<const DrawnFilter>;
    FilterView (Ui&, FilterParams, std::function<Drawn()> get, std::function<void (Drawn)> set, int filter = -1);
    ~FilterView() override { ui.closePopupOf (this); }
    void resized() override { edit.setBounds (getWidth() - 44, 4, 40, 17); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { gesture.reset(); }
    int dropParam() const override { return at.cutoff; }
private:
    void tick() override;
    static constexpr int points = 90;
    FilterParams at;
    int filter;
    FilterSettings shown;
    std::function<Drawn()> get;
    std::function<void (Drawn)> set;
    Drawn drawn;
    Push edit;
    bool on = false;
    std::array<float, points> db {}, right {};
    float startX = 0, startY = 0;
    std::unique_ptr<Gesture> gesture;
};

class FilterPanel final : public juce::Component, public ModuleTarget, private Live
{
public:
    FilterPanel (Ui&, int filter);
    int module() const override { return module::Filter1 + filter; }
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void tick() override;
    void chooseType (int);
    void showTypes();
    int filter, type = -1;
    Switch on, clean;
    ModuleButton menu;
    Push name, previous, next;
    FilterView view;
    juce::OwnedArray<Floater> knobs;
    juce::OwnedArray<Push> sources;      // which sources go through this filter
};

// The way of the sound, drawn: oscillators, filters, amplifier. The parts can be clicked.
class PathView final : public juce::Component, public juce::SettableTooltipClient, private Live
{
public:
    explicit PathView (Ui&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    void tick() override;
    juce::Rectangle<float> box (int part) const; // 0 to 4: sources, 5 and 6: filters, 7: amplifier
    juce::Point<float> left (int part) const, right (int part) const;
    bool on (int param) const;
    int choice (int param) const;
    void besides (juce::Graphics&, bool* reached, int strip, int from, juce::Colour) const;
    void send (juce::Graphics&, bool* reached, int strip, int from, juce::Colour, float bend = 0) const;
    std::vector<float> seen;
};

class OscPage final : public juce::Component
{
public:
    explicit OscPage (Ui&);
    void resized() override;
private:
    void choose (int);
    juce::OwnedArray<OscPanel> oscs;
    SubPanel sub;
    NoisePanel noise;
    FilterPanel filter1, filter2;
    PathView path;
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

// Two parameters that are the ends of a range: of the keyboard, or of velocities.
class RangeBar final : public juce::Component, public juce::SettableTooltipClient, private Live
{
public:
    RangeBar (Ui&, int low, int high, const juce::String& title);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;    // left and right: the low end, with Shift the high one
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
private:
    void tick() override;
    void put (float);
    int params[2], held = -1;
    float shown[2] { -1, -1 };
    std::unique_ptr<Gesture> gesture;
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
    Floater time, curve, voices, transpose, swing;
    Choice root, scale, unit;
    Switch in, out;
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

class GlobalPage final : public juce::Component, private Live
{
public:
    explicit GlobalPage (Ui&);
    ~GlobalPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void tick() override;
    int shownSteps = 0;
    Choice quality, offline, steal;
    Switch same;
    juce::OwnedArray<Floater> knobs;
    ShapeEditor velocity, note;
    juce::OwnedArray<Push> zooms, steps; // steps: how many the variation by voice has
    juce::OwnedArray<Floater> variation;
    juce::OwnedArray<RangeBar> zones;    // keys then velocities, for each oscillator and the arpeggiator
    void showPreferences();
    void showTunings();
    Push prefs, file;
    Floater a4;
    Switch mts, noteOn, mpe;
    Floater mpeBend;
    juce::Rectangle<int> tuningBox;
    std::unique_ptr<juce::FileChooser> chooser;
};
}
