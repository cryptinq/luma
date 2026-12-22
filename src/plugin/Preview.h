#pragma once
#include "engine/Events.h"
#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace houle
{
// Short phrases that play a sound while presets are being looked through.
struct Phrase
{
    struct Note { double at, length; int key, velocity; }; // in quarter notes, in the order of `at`
    const char* name;
    double beats;                        // then it starts again
    std::vector<Note> notes;
};
const std::vector<Phrase>& phrases();
int phraseFor (const std::string& category);   // the one that suits it

class Preview
{
public:
    // --- Any thread
    void play (int clip) noexcept { wanted = clip; ++starts; } // from its beginning
    void stop() noexcept { wanted = -1; ++starts; }
    bool playing() const noexcept { return wanted.load() >= 0; }
    // --- Audio thread. Adds its notes to the events of the block, which stay in order. Returns how many there are.
    int add (MidiEvent* events, int count, int room, int samples, double rate, double bpm) noexcept;
private:
    void put (MidiEvent* events, int& count, int room, MidiEvent) noexcept;
    std::atomic<int> wanted { -1 };
    std::atomic<uint32_t> starts { 0 };
    uint32_t seen = 0;
    int clip = -1;
    double beat = 0;
    size_t next = 0;
    struct Held { int key = -1; double left = 0; };
    std::array<Held, 16> held {};
};
}
