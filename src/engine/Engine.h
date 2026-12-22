#pragma once
#include "core/Envelope.h"
#include "core/Halfband.h"
#include "core/Oscillator.h"
#include "core/Slot.h"
#include "engine/Events.h"
#include "engine/Patch.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace houle
{
double syncedSeconds (double seconds, double bpm) noexcept; // nearest subdivision of the beat

// The whole instrument, without any interface nor host. process() never allocates nor locks.
class Engine
{
public:
    static constexpr int maxPolyphony = 32, maxVoices = 48; // the extra ones let stolen notes fade out

    Engine();
    ~Engine();

    // --- Message thread (or any thread but the audio one, one at a time)
    void setPatch (const Patch&);          // publishes the modulations, curves and tables
    void collect();                        // releases what the audio thread no longer uses
    // --- With the audio stopped
    void prepare (double sampleRate);
    void reset() noexcept;
    void setOffline (bool b) noexcept { offline.store (b); }
    // --- Any thread. The audio thread picks the value up at its next block.
    void setParam (int index, float norm) noexcept;
    float getParam (int index) const noexcept { return target[size_t (index)].load (std::memory_order_relaxed); }
    // What the interface shows: values as modulated for the last voice, and the sources.
    float shownValue (int index) const noexcept { return shownValues[size_t (index)].load (std::memory_order_relaxed); }
    float shownSource (int source) const noexcept { return shownSources[size_t (source)].load (std::memory_order_relaxed); }
    float shownLfoPosition (int l) const noexcept { return shownLfo[size_t (l)].load (std::memory_order_relaxed); }
    float shownEnvPosition (int e) const noexcept { return shownEnv[size_t (e)].load (std::memory_order_relaxed); } // stage + progress
    float shownPeak (int channel) noexcept { return peak[channel].exchange (0, std::memory_order_relaxed); }
    int activeVoices() const noexcept { return shownVoices.load (std::memory_order_relaxed); }

    // --- Audio thread
    void process (float* left, float* right, int samples, const MidiEvent* events, int numEvents, const Transport&) noexcept;

private:
    struct Voice;
    struct Motion;
    void midi (const MidiEvent&) noexcept;
    void noteOn (int channel, int key, int velocity) noexcept;
    void noteOff (int channel, int key, int velocity) noexcept;
    void startVoice (Voice&, int channel, int key, float velocity, bool steal) noexcept;
    void releaseVoice (Voice&, float velocity) noexcept;
    void pickUpChanges (bool snap) noexcept;
    void beginStep (int samples) noexcept;
    void stepVoice (Voice&, int samples) noexcept;
    void smoothParams (int samples) noexcept;
    void applyRoutes (const std::vector<ModPlan::Entry>&, const float* sources, float* values, float each) noexcept;
    void render (float* l, float* r, int n) noexcept;
    void applyQuality() noexcept;
    LfoSettings lfoSettings (int index, const float* values) const noexcept;
    Envelope::Settings envSettings (int index, const float* values) const noexcept;
    void advanceLfo (Lfo&, int index, const float* values, int samples) noexcept;
    void show() noexcept;
    float notePitch (int key) const noexcept { return float (key); }

    std::array<std::atomic<float>, P::Count> target;
    static constexpr size_t words = (P::Count + 63) / 64;
    std::array<std::atomic<uint64_t>, words> dirty;

    std::array<float, P::Count> norm {}, mid {}, goal {}; // smoothed value (two poles: no kink at the start), value to reach
    std::array<float, P::Count> base {}, real {};  // unmodulated; with the global modulations
    std::array<int, P::Count> moving {};
    std::array<bool, P::Count> isMoving {};
    int numMoving = 0;

    Slot<ModPlan> planSlot;
    std::array<Slot<Wavetable>, P::numOscs> tableSlots;
    const ModPlan* plan = nullptr;
    float tableFade[P::numOscs] {}; // 1 -> 0 before a table is replaced, then back

    std::vector<Voice> voices;
    std::unique_ptr<Motion> freeMotion;            // LFOs shared by all the voices
    Voice* last = nullptr;                         // the last voice played drives the global destinations
    std::array<float, Source::Count> globalSources {};
    std::array<uint32_t, kMaxUnison> lastPhases[P::numOscs] {};
    Random random;

    double rate = 48000;
    int oversampling = 2;
    std::atomic<bool> offline { false };
    uint64_t time = 0, order = 0;
    int stepLength = kTick, stepLeft = 0;
    int64_t idle = 0;
    float volume = 0, volumeStep = 0;
    bool pedal = false;
    float bend = 0;
    uint8_t held[128] {};
    std::array<uint8_t, 128> stack {}; int stackSize = 0; // keys held, for mono playing
    bool alternate = false;
    Transport transport;

    HalfbandCoefs<12> fine { 0.044 };
    HalfbandCoefs<6> coarse { 0.25 };
    Halfband<12> down2[2];
    Halfband<6> down4[2];
    float mix[2][kMaxSegment] {};
    std::atomic<int> shownVoices { 0 };
    std::array<std::atomic<float>, P::Count> shownValues {};
    std::array<std::atomic<float>, Source::Count> shownSources {};
    std::array<std::atomic<float>, kNumLfos> shownLfo {};
    std::array<std::atomic<float>, P::numEnvs> shownEnv {};
    std::atomic<float> peak[2] {};
};
}
