#pragma once
#include "plugin/MtsEsp.h"
#include "plugin/Takes.h"
#include "engine/Engine.h"
#include "params/Registry.h"
#include "plugin/Locks.h"
#include "plugin/Preview.h"
#include <map>
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <functional>

namespace houle
{
class Processor;
class Parameter final : public juce::AudioProcessorParameterWithID
{
public:
    Parameter (Processor&, Engine&, int index);
    void change (float norm); // by the user: what undo goes back on. Between beginEdit() and endEdit().
    const ParamInfo& info() const noexcept { return engine.info (index); } // that of an effect changes with its module
    const int index;
    juce::String getName (int most) const override;
    bool used() const;                                     // false for a parameter of an effect that is not there
    float getValue() const override { return engine.getParam (index); }
    void setValue (float v) override { engine.setParam (index, info().snap (juce::jlimit (0.0f, 1.0f, v))); }
    float getDefaultValue() const override { return info().defaultNorm(); }
    int getNumSteps() const override { return info().discrete() ? info().steps() : AudioProcessorParameter::getNumSteps(); }
    bool isDiscrete() const override { return info().discrete(); }
    bool isBoolean() const override { return info().curve == Curve::Toggle; }
    juce::String getText (float v, int) const override;    // in the unit that suits the other settings
    bool parse (const juce::String&, float& norm) const;
    float getValueForText (const juce::String& t) const override { float n = 0; parse (t, n); return n; }

private:
    Processor& owner;
    Engine& engine;
};

// A complete sound: what a preset holds.
struct Sound { std::vector<float> values; Patch patch; };

class Processor final : public juce::AudioProcessor, private juce::MidiKeyboardState::Listener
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
    void setSound (const Sound&);                          // comes from the host: forgets the steps of undo
    void load (const Sound&);                              // comes from the user: one step of undo
    void loadPreset (Sound);                               // the same, but locked modules and the quality settings stay
    std::array<std::atomic<bool>, module::NumLocks> locks {};
    void setLock (int which, bool on) { locks[size_t (which)] = on; updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); } // the project has changed
    module::Locks locked() const { module::Locks l; for (size_t i = 0; i < l.size(); ++i) l[i] = locks[i].load(); return l; }
    // Moves when another whole sound comes: preset, project, undo of one. That of a module moves too when the module is
    // replaced (initialised, pasted, swapped, removed) or when something else is asked for it. What is loading for the old one then has no place any more.
    int soundNumber (int module = -1) const { const auto it = replacedModules.find (module); return sounds.load() + (it == replacedModules.end() ? 0 : it->second); }
    void replaced (int module) { ++replacedModules[module]; } // message thread
    int version() const noexcept { return changes.load(); } // moves whenever the patch does
    // Changes made between the two are one step of undo. Calls may be nested. A step holds only what
    // the user has changed: automation and MIDI controllers are left alone.
    void beginEdit();
    void endEdit();
    void edit (const std::function<void (Patch&)>&);       // one step on its own, or a part of the current one
    void setParam (int index, float norm);                 // one step on its own, or a part of the current one
    bool undo();
    bool redo();
    bool canUndo() { forgetIfAsked(); return ! undoList.empty(); }
    bool canRedo() { forgetIfAsked(); return ! redoList.empty(); }
    void touch (int param);
    std::shared_ptr<const Effect> effect (int slot) const; // for its meters

    // Modulations. The amount is the parameter of the line.
    int addRoute (int source, int dest, float amount = 0.25f); // the line, or -1 when all 64 are taken
    int addRoute (const Route&, float amount);                  // as it is, on a free line; the amount from 0 to 1
    void removeRoute (int line);                               // and what drives its amount
    void moveRoute (int from, int to);                     // the other lines slide
    enum class RouteOrder { Source, Dest, Amount };
    void sortRoutes (RouteOrder);
    void bakeMacro (int macro);                            // writes its present effect into its targets, then removes it
    void initialise();

    // --- MIDI controllers that move a parameter. They belong to the project, not to the sound.
    void learn (int param) { learned = -1; learningParam = param; } // -1: stop
    int learning() const { return learningParam.load(); }
    void assign (int controller, int param);               // -1: none
    int controllerOf (int param) const;
    std::array<std::atomic<int>, 128> controllers;         // parameter, or -1

    Preview preview;                                       // plays while presets are looked through
    juce::MidiKeyboardState keyboard;                      // the keyboard on screen. Message thread only: it locks.
    MtsEsp mts;                                            // before the engine, which asks it
    Engine engine;
    Takes takes;                                           // what was just played
    std::atomic<int> editorWidth { 0 };

private:
    void rearrange (const std::vector<int>& order);        // order[new line] = old line
    std::atomic<int> learningParam { -1 }, learned { -1 };
    std::array<std::atomic<bool>, 128> turned {};
    struct Housekeeper;
    std::vector<Parameter*> params;
    std::vector<MidiEvent> events;
    juce::MidiBuffer outgoing; bool outgoingOurs = false;
    mutable juce::CriticalSection lock;                    // never taken by the audio thread
    Patch current;
    std::atomic<int> changes { 0 }, sounds { 0 };
    std::map<int, int> replacedModules;
    int depth = 0;
    bool whole = false;
    struct Step
    {
        struct Value { int param; float from, to; };
        std::vector<Value> values;
        std::shared_ptr<const Patch> from, to;             // empty when the patch did not change
        bool follows = false;                              // it starts where the step before ended
        bool whole = false;                                // another sound: it goes out before this one is heard
    };
    void go (const Step&, bool back);
    static void pack (Step&, const Step* previous);
    void tellHost (const FxPatch& old, const FxPatch& now);
    void forgetIfAsked();
    std::vector<Step::Value> touched;
    Patch before;
    std::vector<Step> undoList, redoList;
    std::atomic<bool> forget { false };

    // Keys played on screen go to the audio thread, and the other way round, without a lock.
    void handleNoteOn (juce::MidiKeyboardState*, int channel, int key, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState*, int channel, int key, float velocity) override;
    void pushKey (MidiEvent);
    juce::AbstractFifo keyFifo { 256 };
    std::array<MidiEvent, 256> keyEvents {};
    std::array<std::atomic<bool>, 128> keyDown {};
    std::array<bool, 128> keyShown {};
    bool mirroring = false;
    std::unique_ptr<Housekeeper> housekeeper;
};

// While it lives, a new arrangement of the effects waits for its settings.
struct EffectsHeld
{
    explicit EffectsHeld (Processor& x) : p (x) { p.engine.holdEffects (true); }
    ~EffectsHeld() { p.engine.holdEffects (false); }
    Processor& p;
};
}
