#pragma once
#include "engine/Engine.h"
#include "params/Registry.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <functional>

namespace houle
{
class Parameter final : public juce::AudioProcessorParameterWithID
{
public:
    Parameter (Engine&, int index);
    const ParamInfo& info;
    const int index;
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
};

// A complete sound: what a preset holds, and what one step of undo restores.
struct Sound { std::vector<float> values; Patch patch; };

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
    void setNonRealtime (bool) noexcept override;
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

    // --- The sound being edited. Any thread but the audio thread.
    Patch patch() const;
    Sound sound() const;
    void setSound (const Sound&);
    int version() const noexcept { return changes.load(); } // moves whenever the patch does
    // Changes made between the two are one step of undo. Calls may be nested.
    void beginEdit();
    void endEdit();
    void edit (const std::function<void (Patch&)>&);       // one step on its own, or a part of the current one
    void setParam (int index, float norm);                 // one step on its own, or a part of the current one
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoList.empty(); }
    bool canRedo() const { return ! redoList.empty(); }

    // Modulations. The amount is the parameter of the line.
    int addRoute (int source, int dest, float amount = 0.25f); // the line, or -1 when all 64 are taken
    void removeRoute (int line);
    void initialise();

    juce::MidiKeyboardState keyboard;                      // the keyboard on screen
    Engine engine;
    std::atomic<int> editorWidth { 0 };

private:
    struct Housekeeper;
    std::vector<Parameter*> params;
    std::vector<MidiEvent> events;
    mutable juce::CriticalSection lock;                    // never taken by the audio thread
    Patch current;
    std::atomic<int> changes { 0 };
    int depth = 0;
    Sound before;
    std::vector<Sound> undoList, redoList;
    std::unique_ptr<Housekeeper> housekeeper;
};
}
