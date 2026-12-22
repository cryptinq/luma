#pragma once
#include "engine/Engine.h"
#include "params/Registry.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

namespace houle
{
class Parameter final : public juce::AudioProcessorParameterWithID
{
public:
    Parameter (Engine&, int index);
    const ParamInfo& info;
    float getValue() const override { return engine.getParam (index); }
    void setValue (float v) override { engine.setParam (index, info.snap (juce::jlimit (0.0f, 1.0f, v))); }
    float getDefaultValue() const override { return info.defaultNorm(); }
    int getNumSteps() const override { return info.discrete() ? info.steps() : AudioProcessorParameter::getNumSteps(); }
    bool isDiscrete() const override { return info.discrete(); }
    bool isBoolean() const override { return info.curve == Curve::Toggle; }
    juce::String getText (float v, int) const override { return juce::String::fromUTF8 (info.text (v).c_str()); }
    float getValueForText (const juce::String& t) const override { float n = 0; info.parse (t.toStdString(), n); return n; }

private:
    Engine& engine;
    const int index;
};

class Processor final : public juce::AudioProcessor
{
public:
    Processor();
    ~Processor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return HOULE_NAME; }
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Init"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    Parameter& parameter (int index) const { return *params[size_t (index)]; }
    Engine engine;
    std::atomic<int> editorWidth { 0 };

private:
    std::vector<Parameter*> params;
    std::vector<MidiEvent> events;
};
}
