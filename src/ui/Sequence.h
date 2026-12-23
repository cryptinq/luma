#pragma once
#include "ui/Panels.h"
#include "ui/Sources.h"

namespace houle
{
// The steps of a drawn arpeggio: which note of the chord, then a lane for each of their settings.
class StepEditor final : public juce::Component, public juce::SettableTooltipClient, private Live
{
public:
    static constexpr int laneRow = 17, tieRow = 15; // the notes get the rest
    StepEditor (Ui&, int slot);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    void resize (int steps);
    int size() const { return int (pattern->steps.size()); }
private:
    enum Row : int { Note, Octave, Velocity, Length, Chance, Slide, Expression, Tie, rows };
    void tick() override;
    juce::Rectangle<int> area (int row) const;
    void put (juce::Point<int>);
    void change (int step, const std::function<void (ArpStep&)>&);
    int slot, row = -1, note = 0, chosen = 0, playing = -1;
    bool tie = false;
    std::shared_ptr<const ArpPattern> pattern;
    std::unique_ptr<Gesture> gesture;
};

class ArpPage final : public juce::Component, private Live
{
public:
    explicit ArpPage (Ui&);
    ~ArpPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    struct Settings;
    void tick() override;
    int slot = -1, playing = -1;
    juce::OwnedArray<Push> slots;
    Switch on, latch, restarts;
    Choice octave, launch;
    Push bank;
    std::unique_ptr<Settings> settings;
};

// The notes of a clip, and under them one of its lanes.
class PianoRoll final : public juce::Component, public juce::SettableTooltipClient, public juce::FileDragAndDropTarget, private Live
{
public:
    PianoRoll (Ui&, int slot);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    void setGrid (float quarters) { grid = quarters; repaint(); } // 0: free
    void showLane (int target);          // Velocity, an expression or a parameter
    enum : int { VelocityLane = -100 };
    juce::String laneName (int target) const;
    void fit();                          // the whole clip, and its notes
    void cut (bool keep); void paste(); void selectAll(); void duplicate(); void quantise(); void remove();
    void import (const juce::File&);
    void exportTo (const juce::File&);
    std::vector<ClipNote> recorded;      // not in the clip yet
    const Clip& clip() const { return *now; }
    int selected() const;
    std::function<void()> laneChanged;
    int lane = VelocityLane;
private:
    enum Doing : int { Nothing, Moving, Stretching, Choosing, Marking, Drawing };
    void tick() override;
    void edit (const std::function<void (Clip&)>&, bool keepsChoice = false);
    juce::Rectangle<int> notesArea() const, laneArea() const, rulerArea() const;
    float beatAt (float x) const { return left + (x - float (notesArea().getX())) / zoom; }
    float xOf (float beat) const { return float (notesArea().getX()) + (beat - left) * zoom; }
    int keyAt (float y) const { return top - int (std::floor ((y - float (notesArea().getY())) / rowHeight)); }
    float yOf (int key) const { return float (notesArea().getY()) + float (top - key) * rowHeight; }
    float snap (float beat, bool free) const { return free || grid <= 0 ? std::max (0.0f, beat) : std::max (0.0f, std::round (beat / grid) * grid); }
    int noteAt (juce::Point<float>, bool& edge) const;
    juce::Rectangle<float> boxOf (const ClipNote&) const;
    void drawLane (const juce::MouseEvent&);
    void clampView();
    const Lane* laneOf (const Clip&) const;
    static constexpr float rowHeight = 10;
    int slot;
    float grid = 0.25f, left = 0, zoom = 60, playhead = -1;
    int top = 84;
    std::shared_ptr<const Clip> now;
    std::vector<char> chosen;            // for each note
    Doing doing = Nothing;
    int handle = -1, held = -1, point = -1;
    juce::Point<float> from;
    juce::Rectangle<float> box;
    Clip before;                         // when the gesture began
    std::vector<char> chosenBefore;
    std::unique_ptr<Gesture> gesture;
};

class ClipPage final : public juce::Component, private Live
{
public:
    explicit ClipPage (Ui&);
    ~ClipPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    PianoRoll& roll();
    void record (bool);
    void keep();                         // what was just played goes in the clip
    void read();                         // what was played since the last time
private:
    struct Slot;
    struct Settings;
    struct Midi;
    void tick() override;
    void laneMenu();
    int slot = -1, recording = 0, recordedFor = 0; // the last: Processor::soundNumber()
    juce::OwnedArray<Slot> slots;
    Choice octave, out;
    Push bank, rec, how, keepIt, drop;
    std::unique_ptr<Midi> file;
    std::unique_ptr<Push> lane;
    std::unique_ptr<Settings> settings;
    struct Down { int key; float at; float velocity; };
    std::vector<Down> down;
    bool extends = false;
};
}
