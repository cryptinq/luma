#pragma once
#include "ui/Floater.h"

namespace houle
{
// Everything is laid out on a fixed canvas, then scaled as a whole from 75 to 200 %.
class Content final : public juce::Component
{
public:
    static constexpr int width = 1200, height = 760;
    explicit Content (Processor&);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    juce::OwnedArray<Floater> knobs;
};

class Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }
    Content content;
private:
    Processor& processor;
    juce::SharedResourcePointer<theme::Look> look;
    juce::TooltipWindow tips { this, 600 };
};
}
