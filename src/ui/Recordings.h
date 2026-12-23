#pragma once
#include "state/InstrumentFile.h"
#include "core/Recording.h"
#include "core/Spectral.h"
#include "core/TableImport.h"
#include "ui/Controls.h"

namespace houle
{
// The recording of an oscillator with its marks, or the map of the zones of an instrument.
// Marks are dragged; away from them, dragging moves and zooms the view.
class RecordingView final : public juce::Component, public juce::SettableTooltipClient, public DropTarget, private Live
{
public:
    RecordingView (Ui&, int osc);
    ~RecordingView() override { ui.closePopupOf (this); }
    void paint (juce::Graphics&) override;
    void resized() override { peaks.clear(); }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = None; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    int dropParam() const override;                // the mark that is nearest to the mouse

    // --- What the menus do
    void showMenu (juce::Component& at);
    enum class Change { Trim, Normalise, Reverse, FadeEdges };
    void change (Change);
    void loopItself();                             // looks for the cleanest loop between start and end
    void slice (int parts);                        // 0: where the attacks are, otherwise as many equal parts
    void findRoot();
    void toWavetable (table::Import);
    float threshold = 0.25f;                       // of the automatic slices
    bool snap = true;                              // marks go to where the sound crosses zero

private:
    void tick() override;
    enum Mark { None, Start, End, LoopStart, LoopEnd, Loop, SliceMark, Threshold, Low, High, View };
    int type() const;
    float value (int param) const;                 // the setting, not modulated
    std::shared_ptr<const Sample> sample() const { return seenSample; }
    float toX (double place) const { return 6 + float ((place - from) / (to - from)) * float (getWidth() - 12); }
    double toPlace (float x) const { return from + double ((x - 6) / float (std::max (1, getWidth() - 12))) * (to - from); }
    Mark markAt (juce::Point<float>, int* slice = nullptr) const;
    int paramOf (Mark) const;
    void put (int param, float real);
    void setSlices (std::vector<float>);
    void drawRecording (juce::Graphics&);
    void drawSpectrum (juce::Graphics&);
    void lookAtSpectrum();
    float toY (float hz) const { return float (getHeight()) * (1 - std::log (hz / lowest) / std::log (highest / lowest)); }
    float toHertz (float y) const { return lowest * std::pow (highest / lowest, 1 - y / float (std::max (1, getHeight()))); }
    static constexpr float lowest = 20, highest = 20000;
    juce::Image spectrum;                          // of the part in view
    double spectrumFrom = -1, spectrumTo = -1;
    int spectrumTurn = 0;
    std::vector<float> grains;
    void drawZones (juce::Graphics&);
    juce::Rectangle<float> zoneArea (const Zone&) const;
    void apply (std::shared_ptr<const Sample>, bool keepMarks);
    int osc;
    std::shared_ptr<const Sample> seenSample;
    std::shared_ptr<const Instrument> seenInstrument;
    juce::String about;                            // the instrument in a few words
    std::vector<float> slices, shownMarks;
    struct Peak { float low, high; };
    std::vector<Peak> peaks;                       // a column each, for the part in view
    double from = 0, to = 1;                       // the part in view
    float place = -1;
    int zone = -1, playedKey = -1, seenType = -1;
    Mark hover = None, held = None;
    int heldSlice = -1;
    double grabbed = 0, viewFrom = 0, viewTo = 1;
    float loopA = 0, loopB = 1;
    bool automatic = false;                        // the slices come from the threshold, whose line is shown
    int working = 0;
    std::shared_ptr<const recording::Attacks> attacks; // of attacksOf, for the threshold
    std::shared_ptr<const Sample> attacksOf, attacksAsked;
    void sliceAtThreshold();
    juce::String describe();
    std::unique_ptr<Gesture> gesture;
};

// What an oscillator shows when it plays recordings: the view, and the settings that go with it.
class RecordingPart final : public juce::Component, private Live
{
public:
    RecordingPart (Ui&, int osc);
    void resized() override;
    void paint (juce::Graphics&) override;
    RecordingView view;
    void load (const juce::File&);                 // a recording, or an .sfz
    void showFiles (juce::Component& at);
    void step (int by);
    void setCompact (bool c) { compact = c; arrange(); }  // the display alone
    juce::String title() const;                    // of what is loaded
    bool busy() const { return loading.isNotEmpty(); }
    void lookElsewhere();                          // recordings that are missing: asks for a folder
    void lookIn (const juce::File& folder);
    bool looksForThem() const { return locate.isVisible(); }
private:
    void tick() override;
    void arrange();
    juce::Array<juce::File> files() const;
    int osc, type = -1, slicing = -1, request = 0;
    bool own = false, lost = false, compact = false;
    int strip = 0;                                 // which settings are below the view: marks, grains or spectrum, random
    juce::OwnedArray<Floater> marks, sliced, envelope, cloud, chance, bands;
    Choice mode, how, window;
    Switch leave, toEnd, ownEnv, follows, keeps;
    Push strips[3];
    Push locate;
    juce::String loading;
    std::shared_ptr<const Sample> heard;            // at the last look
    std::shared_ptr<const Instrument> lastInstrument;
    juce::File asked, also, failed;                 // failed: an .sfz whose recordings are all missing
    std::unique_ptr<juce::FileChooser> chooser;
    void showStrip (int);
};
}
