#pragma once
#include "core/Envelope.h"
#include "engine/Events.h"
#include "params/Params.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace houle
{
// The whole instrument, without any interface nor host. process() never allocates nor locks.
class Engine
{
public:
    static constexpr int maxVoices = 32;
    Engine();
    ~Engine();
    void prepare (double sampleRate);
    void reset() noexcept;
    // Any thread. The audio thread picks the value up at its next block.
    void setParam (int index, float norm) noexcept { target[size_t (index)].store (norm, std::memory_order_relaxed); }
    float getParam (int index) const noexcept { return target[size_t (index)].load (std::memory_order_relaxed); }
    void process (float* left, float* right, int samples, const MidiEvent* events, int numEvents, const Transport&) noexcept;
    int activeVoices() const noexcept { return shownVoices.load (std::memory_order_relaxed); }

private:
    struct Voice;
    void midi (const MidiEvent&) noexcept;
    void render (float* l, float* r, int n) noexcept;
    void tick() noexcept;

    std::array<std::atomic<float>, P::Count> target;
    std::array<float, P::Count> real {}, seen {};
    std::vector<Voice> voices;
    double rate = 48000;
    uint64_t time = 0, order = 0;
    float volume = 0, volumeStep = 0;
    bool pedal = false;
    std::atomic<int> shownVoices { 0 };
};
}
