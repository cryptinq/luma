#pragma once
#include "ui/Controls.h"

namespace houle
{
// The square of an LFO with two outputs: across is X, up is Y. A path is drawn and edited there; the course
// of the others is only shown.
class SquareView final : public juce::Component, public juce::SettableTooltipClient, private Live
{
public:
    SquareView (Ui&, int lfo);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void showMenu (juce::Component& at);
    int kind = LfoKind::Path;
    bool freehand = false;               // the next stroke replaces the path
private:
    void tick() override;
    juce::Rectangle<float> square() const;
    juce::Point<float> toScreen (PathPoint) const;
    PathPoint fromScreen (juce::Point<float>) const;
    int pointAt (juce::Point<float>) const;
    void apply (const Path&);
    int lfo, grabbed = -1, hover = -1, chosen = -1, drawn = -1;
    Path path;
    std::vector<PathPoint> stroke;
    float x = -1, y = -1;
    juce::Point<float> trail[48];        // where it was lately
    int trails = 0;
    std::unique_ptr<Gesture> gesture;
};
const std::vector<std::pair<const char*, Path>>& factoryPaths();

// The four filters at the corners of the drawn filter: elements to drag, one state at a time.
class DrawnFilterEditor final : public juce::Component, private Live
{
public:
    DrawnFilterEditor (Ui&, std::function<std::shared_ptr<const DrawnFilter>()> get, std::function<void (std::shared_ptr<const DrawnFilter>)> set, int x, int y);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
private:
    void tick() override;
    void choose (int corner);
    void kindMenu (int element, juce::Component& at);
    void edit (const std::function<void (std::vector<DrawnElement>&)>&);
    juce::Rectangle<float> graph() const { return { 8, 34, float (getWidth()) - 146, float (getHeight()) - 42 }; }
    juce::Rectangle<float> pad() const { return { float (getWidth()) - 130, 34, 122, 122 }; }
    juce::Point<float> handle (const DrawnElement&) const;
    int elementAt (juce::Point<float>) const;
    const std::vector<DrawnElement>& state() const { return filter->states[size_t (corner)]; }
    std::function<std::shared_ptr<const DrawnFilter>()> get;
    std::function<void (std::shared_ptr<const DrawnFilter>)> set;
    std::shared_ptr<const DrawnFilter> filter;
    int corner = 0, chosen = -1, x, y;   // x, y: the parameters of the pad
    bool onPad = false;
    float px = -1, py = -1;
    juce::OwnedArray<Push> corners;
    Push add, kinds, states, presets;
    std::unique_ptr<Gesture> gesture;
};
}
