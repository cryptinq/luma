#pragma once
#include "core/Score.h"
#include "engine/Events.h"
#include "params/Params.h"
#include <array>
#include <atomic>

namespace houle
{
// Between the keyboard and the voices: transposition, scale, clips and arpeggiator. Everything it
// plays is placed on the song, or on a clock of its own when the song is stopped, to the sample.
// Audio thread only, unless said otherwise; never allocates.
class Player
{
public:
    // What the voices are told, in order.
    struct Note { bool on; uint8_t channel, key; float velocity; float slide = 0; uint8_t from = 0; bool arp = false; }; // slide: seconds the pitch takes to come from `from`
    struct Drive { int target; float value; };           // a parameter held by the clip that plays
    struct Taken { double position; uint8_t key, velocity; bool on; uint8_t slot; }; // heard while recording, position and key in this clip

    void prepare (double sampleRate) noexcept { rate = sampleRate; reset(); }
    void use (const float* params, const Score* s) noexcept; // the values are read when needed
    void reset() noexcept;                               // everything is forgotten
    void restart() noexcept;                             // another sound: nothing is heard any more, but the keys held are still there

    void begin (const Transport&, bool mayLaunch = true) noexcept; // a block, or a jump in the song
    void settle() noexcept;                              // the settings have moved
    int until (int most) noexcept;                       // samples to the next thing to do, 0: now
    void play() noexcept;                                // does what is due now
    void advance (int samples) noexcept { now += samples * perSample; }

    void press (int channel, int key, float velocity) noexcept;
    void release (int channel, int key, float velocity) noexcept;
    void pedal (bool down) noexcept;                     // for the keys that the arpeggiator holds; the others are the voices' own
    void silence() noexcept;                             // all notes off

    // What was decided since the last clear().
    const Note* notes() const noexcept { return out.data(); }
    int numNotes() const noexcept { return numOut; }
    const Note* sent() const noexcept { return away.data(); } // for the MIDI output
    int numSent() const noexcept { return numAway; }
    void clear() noexcept { numOut = numAway = 0; }
    int heardAs (int channel, int key) const noexcept { const auto& x = paths[size_t (channel * 128 + key)]; return x.went == Voices ? x.key : key; } // the key its voice plays
    double position() const noexcept { return now; }     // in quarter notes, as played
    double written (double played) const noexcept { return swing.written (played); }

    float expression (int i) const noexcept { return expressions[size_t (i)]; } // 0: the arpeggiator, then those of the clip
    int drives (std::array<Drive, kMaxLanes>&) noexcept; // where the lanes are now
    bool clipPlays() const noexcept { return clipOn; }

    // --- Any thread
    void launchClip (int slot) noexcept { asked.store (slot + 2, std::memory_order_relaxed); } // -1: stop
    enum : int { NotRecording, Overdub, Extend };
    void record (int mode) noexcept { recording.store (mode, std::memory_order_relaxed); }
    int recordingMode() const noexcept { return recording.load (std::memory_order_relaxed); }
    int take (Taken*, int most) noexcept;                // one thread at a time
    int shownClip() const noexcept { return shownSlot.load (std::memory_order_relaxed); }          // -1: none
    float shownPosition() const noexcept { return shownAt.load (std::memory_order_relaxed); }
    int shownArp() const noexcept { return shownArpSlot.load (std::memory_order_relaxed); }        // the slot in use
    int shownStep() const noexcept { return shownArpStep.load (std::memory_order_relaxed); }       // of its pattern, -1: none
    bool shownFlash() noexcept { return flash.exchange (false, std::memory_order_relaxed); }       // a note of the clip began

private:
    enum Went : uint8_t { Nowhere, Voices, Arpeggio, Trigger, Followed };
    struct Path { uint8_t went = Nowhere, key = 0, slot = 0; };
    struct Held { uint8_t channel, key; float velocity; uint32_t order; int downs; };
    struct Sounding { double end; double start; uint8_t channel, key, went, by; };   // `by` the clip or the arpeggiator, end as written
    enum : uint8_t { ByClip, ByArp };

    double rate = 48000, now = 0, perSample = 120.0 / (60 * 48000), bpm = 120;       // quarter notes, as played
    double done = 0;                                     // all that is due until there was played: what comes next begins after it
    double barOff = 0;                                   // from the bars that would begin at 0
    bool playing = false;
    int numerator = 4, denominator = 4;
    const float* v = nullptr;
    const Score* score = nullptr;
    Swing swing;

    std::array<Note, 1024> out {}, away {};
    int numOut = 0, numAway = 0;
    std::array<uint64_t, 32> awayDown {};                // notes the MIDI output has begun
    int awayMode = 0;
    std::array<Path, 16 * 128> paths {};
    std::array<Sounding, 256> sounding {};
    int numSounding = 0;

    std::array<Held, 32> held {};
    std::array<uint8_t, 32> sorted {}, played {};        // the same ones, by pitch and in the order they came
    int numHeld = 0;
    uint32_t orders = 0;
    bool pedalDown = false, wasLatched = false, arpWasOn = false;

    bool started = false, wasSwung = true;               // a step was played since the first note
    double origin = 0, lastStep = 0;                     // written positions
    int64_t index = 0, first = 0;                        // of the next step; of the first one since the note
    int slot = 0, slotParam = 0, slotNext = -1; double slotAt = 0;
    int lastKey = -1;

    bool clipOn = false;
    int clipSlot = 0, clipShift = 0, clipKey = -1; float clipVelocity = 1; // key that launched it, channel included
    bool clipWithSong = false;
    double anchor = 0, anchorAt = 0, clipRate = 1;       // the clip was at anchorAt (since its launch) at `anchor`, as written
    double partStart = 0, partFrom = 0, partLength = 0;  // the stretch of the clip being read, since its launch
    int64_t part = 0; int noteIndex = 0, readAs = 0;     // readAs: recording, or not
    int wasRestart = 0;
    bool pickUp = false;                                 // the keys held begin again with the new sound
    struct Launch { int slot = -1, shift = 0, key = -1; float velocity = 1; double at = 0; } next;
    std::atomic<int> asked { 0 };
    std::array<float, 1 + kNumExpressions> expressions {};

    std::atomic<int> recording { NotRecording };
    std::array<Taken, 1024> taken {};
    std::atomic<uint32_t> takenIn { 0 }, takenOut { 0 };
    std::atomic<int> shownSlot { -1 }, shownArpSlot { 0 }, shownArpStep { -1 };
    std::atomic<float> shownAt { 0 };
    std::atomic<bool> flash { false };

    float p (int i) const noexcept { return v[i]; }
    int whole (int i) const noexcept { return int (std::lround (v[i])); }
    double close() const noexcept { return 2e-3 * perSample; } // two positions this near are the same sample
    double written() const noexcept { return swing.written (now); }
    int samplesTo (double position, bool swung = true) const noexcept;
    bool due (double position, bool swung = true) const noexcept { return samplesTo (position, swung) <= 0; }
    double at (double played) const noexcept { return arpSwung() ? swing.written (played) : played; } // as the arpeggiator counts
    bool songMode() const noexcept { return whole (P::arp (slot, P::ArpRestart)) == P::RestartSong; }
    void place (double to) noexcept { now = to; done = to - perSample + close(); } // what falls between two samples belongs to the second
    double onLine (double x, int launch) const noexcept; // the nearest one
    double nextLine (int launch) const noexcept;         // of the grid of launches, from now
    double barLength() const noexcept { return 4.0 * numerator / denominator; }

    void jump (double to) noexcept;
    void emit (bool on, int channel, int key, float velocity, float slide = 0, int from = 0, bool arp = false) noexcept;
    void send (bool on, int channel, int key, float velocity) noexcept;
    void sendOffs() noexcept;
    int outKey (int key) const noexcept;
    uint8_t asWritten (int heard) const noexcept { return uint8_t (clamp (heard - whole (P::clip (clipSlot, P::ClipShift)) - clipShift, 0, 127)); } // in the clip that plays, which adds its own transposition
    bool arpTakes (int key, float velocity) const noexcept;

    void hold (int channel, int key, float velocity) noexcept;
    void letGo (int channel, int key) noexcept;
    void sortHeld() noexcept;
    void dropLatched() noexcept;
    bool latched() const noexcept { return pedalDown || p (P::ArpLatch) > 0.5f; }
    bool arpSwung() const noexcept { return p (P::arp (slot, P::ArpSync)) > 0.5f; }
    double arpNow() const noexcept { return arpSwung() ? written() : now; }
    double stepLength() const noexcept;
    double nextStep (int64_t& number) const noexcept;
    void step (int64_t number, double at, double length) noexcept;
    void restartArp() noexcept;
    void regrid() noexcept;                              // the way steps are counted has changed
    void ending (int i) noexcept;                        // the note is over
    void endAll (int by) noexcept;
    void add (const Sounding&) noexcept;

    void launch (int slot, int shift, float velocity, int key) noexcept;
    void startClip (const Launch&) noexcept;
    void stopClip() noexcept;
    const Clip& clip() const noexcept { return *score->clips[size_t (clipSlot)]; }
    double clipNow() const noexcept { return anchorAt + (written() - anchor) * clipRate; }
    double clipWhen (double elapsed) const noexcept { return anchor + (elapsed - anchorAt) / clipRate; }
    void locate (double elapsed) noexcept;               // what begins there or later is next
    double clipDone() const noexcept { return anchorAt + (swing.written (done) - anchor) * clipRate; }
    bool nextPart() noexcept;                            // false: the clip is over
    void readPart (int64_t number, double start) noexcept;
    int slice (int64_t number, int count) const noexcept;
};
}
