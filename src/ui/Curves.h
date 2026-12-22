#pragma once
#include "ui/Controls.h"
#include <set>

namespace houle
{
// Draws and edits a curve: LFO shapes, matrix curves, velocity and note curves.
class ShapeEditor final : public juce::Component, public juce::SettableTooltipClient, private Live
{
public:
    enum Tool { Select, Step, Ramp, Triangle, Sine };
    ShapeEditor (Ui&, std::function<Shape()> get, std::function<void (const Shape&)> set);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void showMenu (juce::Component& at);

    juce::Colour colour = theme::wave;
    std::function<float()> position;     // where the reading is, < 0 for none
    bool canLoop = false;
    int gridX = 8, gridY = 4;
    bool snap = true;
    Tool tool = Select;

private:
    void tick() override;
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (7, 7); }
    juce::Point<float> toScreen (float x, float y) const;
    juce::Point<float> fromScreen (juce::Point<float>) const; // clamped to 0..1, not snapped
    int pointAt (juce::Point<float>) const;
    int handleAt (juce::Point<float>) const;                  // the segment whose handle is there
    void draw (juce::Point<float>);                           // with a tool
    void apply (const Shape&);

    std::function<Shape()> get;
    std::function<void (const Shape&)> set;
    Shape shape, start;
    std::set<int> chosen;
    enum { None, Points, Bend, Lasso, Paint } action = None;
    int grabbed = -1, hover = -1;
    juce::Point<float> from;
    juce::Rectangle<float> lasso;
    float shown = -1;
    std::unique_ptr<Gesture> gesture;
};

const std::vector<std::pair<juce::String, Shape>>& factoryShapes();

// The envelope as it will be played, with a handle at the end of each stage.
class EnvEditor final : public juce::Component, private Live
{
public:
    EnvEditor (Ui&, int env);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override { manual = 0; repaint(); }
    void setEnv (int e) { env = e; manual = 0; repaint(); }
private:
    void tick() override;
    struct Layout { float a, h, d, s, r, span, hold; }; // seconds; hold: width given to the sustain
    Layout layout() const;
    float real (int p) const;
    juce::Point<float> at (float seconds, float level) const;
    std::vector<std::pair<int, juce::Point<float>>> handles() const; // parameter (or curve), position
    int env;
    float manual = 0;                    // seconds shown, 0: automatic
    std::array<float, P::EnvParams> shown {};
    float dot = -1;
    int grabbed = -1, hover = -1;
    float startValue = 0, startSustain = 0, frozen = 0;
    std::unique_ptr<Gesture> gesture;
};
}
