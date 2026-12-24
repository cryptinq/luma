#pragma once
#include "core/Granular.h"
#include "core/Spectral.h"
#include <thread>
#include "core/Envelope.h"
#include "core/Filter.h"
#include "core/Halfband.h"
#include "core/Oscillator.h"
#include "core/Recording.h"
#include "core/Sample.h"
#include "core/Slot.h"
#include "core/Tuning.h"
#include "engine/Events.h"
#include "engine/Patch.h"
#include "engine/Player.h"
#include "engine/Rack.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace luma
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
    void complete();                       // makes at once what collect() has made in the background: before an export, for instance
    void holdEffects (bool on) noexcept { racks.hold (on); } // see EffectsHeld
    // A whole other sound: what is published between the two waits, the present sound goes out in a few
    // milliseconds, then everything is taken at once. Notes played meanwhile start after it. Nested.
    void hold (bool on) noexcept;
    // Before the first block; null: none. It must outlive the engine.
    void setRetuner (Retuner* r) noexcept { retuner = r; }
    void collect();                        // releases what the audio thread no longer uses
    // --- With the audio stopped
    void prepare (double sampleRate);
    void reset() noexcept;
    void setOffline (bool b) noexcept { offline.store (b); }
    // --- Any thread. The audio thread picks the value up at its next block.
    void setParam (int index, float norm) noexcept;
    float getParam (int index) const noexcept { return target[size_t (index)].load (std::memory_order_relaxed); }
    // What the interface shows: values as modulated for the last voice, and the sources.
    float shownValue (int index) const noexcept { const float v = shownValues[size_t (index)].load (std::memory_order_relaxed); return P::isFx (index) ? info (index).toReal (v) : v; } // the real value
    bool shownDriven (int index) const noexcept { return drivenShown[size_t (index)].load (std::memory_order_relaxed); } // a clip holds it
    float shownSource (int source) const noexcept { return shownSources[size_t (source)].load (std::memory_order_relaxed); }
    float shownLfoOut (int l, int y) const noexcept { return shownOuts[size_t (l)][size_t (y)].load (std::memory_order_relaxed); } // x, then y
    float shownLfoPosition (int l) const noexcept { return shownLfo[size_t (l)].load (std::memory_order_relaxed); }
    float shownEnvPosition (int e) const noexcept { return shownEnv[size_t (e)].load (std::memory_order_relaxed); } // stage + progress
    bool heard() const noexcept { return loud.load (std::memory_order_relaxed); } // the last block was not silent
    // Level of each strip of the mixer since the last question: the sources, the filters, then the four mixes.
    void setMetering (bool on) noexcept { metering.store (on, std::memory_order_relaxed); }
    float shownStrip (int s) noexcept { return stripPeaks[size_t (s)].exchange (0, std::memory_order_relaxed); }
    float shownPlace (int osc) const noexcept { return shownPlaces[size_t (osc)].load (std::memory_order_relaxed); } // in the recording it reads, -1: none
    // Where the grains of the last note read: how many of `places` were filled. Follows the sound from a little behind.
    int announcedMpe() noexcept { return announced.exchange (-1, std::memory_order_relaxed); } // what a controller has just said: 1 with zones, 0 without, -1 nothing new
    int shownGrains (int osc, float* places, int most) const noexcept;
    int shownZone (int osc) const noexcept { return shownZones[size_t (osc)].load (std::memory_order_relaxed); }       // the last one played, -1: none
    float shownPeak (int channel) noexcept { return peak[channel].exchange (0, std::memory_order_relaxed); }
    float shownCutoff (int f) const noexcept { return shownCutoffs[size_t (f)].load (std::memory_order_relaxed); } // key tracking included, 0: no voice
    float bpm() const noexcept { return shownBpm.load (std::memory_order_relaxed); }
    int activeVoices() const noexcept { return shownVoices.load (std::memory_order_relaxed); }

    // What a parameter is now: that of an effect depends on the module of its slot. Any thread.
    const ParamInfo& info (int index) const noexcept;
    const Racks& effects() const noexcept { return racks; }
    Player& player() noexcept { return keys; }  // see what it says of threads

    // --- Audio thread
    void process (float* left, float* right, int samples, const MidiEvent* events, int numEvents, const Transport&) noexcept;
    const MidiEvent* midiOut() const noexcept { return outEvents.data(); } // of the last block
    int numMidiOut() const noexcept { return numOut; }

private:
    struct Voice;
    struct Motion;
    struct Shared;
    struct Key { uint8_t channel, key; bool operator== (const Key&) const = default; };
    void midi (const MidiEvent&) noexcept;
    void noteOn (const Player::Note&) noexcept;
    void noteOff (int channel, int key, float velocity, bool arp = false) noexcept;
    void play (const Player::Note&, bool tied) noexcept; // tied: another key is held
    void drain (int offset) noexcept;              // what the player has decided
    void drive() noexcept;                         // the parameters that a clip moves
    void aim (size_t param, bool snap) noexcept;   // towards its goal
    void prime (Voice&) noexcept;                  // sources and routes as they are now, before the first step
    void setFixedSources (Voice&, bool sameNote = false) noexcept;
    void releaseVoice (Voice&, float velocity) noexcept;
    void pickUpChanges (bool snap) noexcept;
    void swapSound (int at) noexcept;
    bool asked() const noexcept { return swapsHeld.load() > 0 || swapsAsked.load() != swapsDone; } // another sound is being written, or waits
    void beginStep() noexcept;
    void endStep() noexcept;
    void cutStep() noexcept;                       // an event: everything goes back to where it is now
    bool sharedLfo (int l) const noexcept;
    bool needsFastSteps() const noexcept;
    void moveOn (Voice&, Motion&, int samples, int ahead) noexcept;
    void moveOn (Shared&, int samples, int ahead) noexcept;
    void stepVoice (Voice&, int samples) noexcept;
    struct Reader;
    void restReader (Voice&, int osc) noexcept;             // gives back what it borrowed
    void startReader (Voice&, int osc, bool keep) noexcept; // the recordings of a note
    void stepReader (Voice&, int osc, float pitch, int samples) noexcept;
    void showGrains() noexcept;
    void part (Voice&) noexcept;
    void smoothParams (int samples) noexcept;
    void adoptCurves (int slot) noexcept;
    void setBase (size_t param, float value) noexcept;
    void applyRoutes (const std::vector<ModPlan::Entry>&, const float* sources, float* values, float each) noexcept;
    void setOversampling (int factor) noexcept;
    void routeVoice (Voice&, int samples) noexcept; // gains between the sources and the filters
    void arrange (Voice&) noexcept;                // in which order its parts are computed
    struct Parts;
    void renderParts (Voice&, Parts&, int from, int n) noexcept;
    float follow (int n) noexcept;
    bool tablesStill = false;                      // none is being replaced
    int followLength = 0;
    double followRate = 0;
    float followed = 0;
    void render (float* l, float* r, int n) noexcept;
    void applyQuality() noexcept;
    void place (Shared&, float k) noexcept;        // the switches of the mixer, turned within a few milliseconds
    const LfoCurves& curvesOf (int l, int kind) const noexcept { return kind == LfoKind::Path ? plan->path[size_t (l)] : plan->lfo[size_t (l)]; }
    void finish (float* l, float* r, int n) noexcept; // from the four mixes to the output
    LfoSettings lfoSettings (int index, const float* values) const noexcept;
    Envelope::Settings envSettings (int index, const float* values, float times = 1) const noexcept;
    void advanceLfo (Lfo&, int index, const float* values, int samples, int ahead) noexcept; // ahead: from the transport's position
    void show() noexcept;
    // Tuning: the file of the song, then what the host shares between instruments, then equal temperament.
    float notePitch (int key, int channel) const noexcept;       // A4 left aside
    float stepsPitch (const Voice&, float periods, float steps) const noexcept; // from the note, along its scale
    bool plays (int key, int channel) const noexcept;
    void tune() noexcept;                          // once per block
    Retuner* retuner = nullptr;
    Slot<Tuning> tuningSlot;
    const Tuning* tuning = nullptr;
    bool retuned = false;                         // the retuner decides
    float a4 = 440, a4Shift = 0;                   // the second one in semitones
    // MPE: a note has its channel, whose controllers are its own. Two zones at most, from each end.
    int lowerZone = 0, upperZone = 0;              // channels of the notes in each, set by a message or by the parameter
    bool zonesGiven = false, mpeAsked = false;
    std::atomic<int> announced { -1 };
    bool member (int channel) const noexcept { return (channel > 0 && channel <= lowerZone) || (channel < 15 && channel >= 15 - upperZone); }
    std::array<float, 16> channelBend {}, channelY {}, channelZ {};
    std::array<uint16_t, 16> registered {};        // the registered parameter being set, 0x3FFF: none
    void clearChannel (int channel) noexcept { channelBend[size_t (channel)] = channelZ[size_t (channel)] = 0; channelY[size_t (channel)] = 0.5f; }

    std::array<std::atomic<float>, P::Count> target;
    static constexpr size_t words = (P::Count + 63) / 64;
    std::array<std::atomic<uint64_t>, words> dirty;

    std::array<float, P::Count> norm {}, mid {}, goal {}; // smoothed value (two poles: no kink at the start), value to reach
    std::array<float, P::Count> base {}, real {};  // unmodulated; with the global modulations
    std::array<int, P::Count> moving {};
    std::array<bool, P::Count> isMoving {};
    int numMoving = 0;
    std::array<float, P::Count> normAt {}, midAt {}; // where the values moved by this step were
    std::array<int, P::Count> moved {};
    int numMoved = 0;

    Player keys;
    Slot<Score> scoreSlot;
    std::array<MidiEvent, 2048> outEvents {}; int numOut = 0;
    std::array<int, kMaxLanes> driven {}; int numDriven = 0;
    std::array<bool, P::Count> isDriven {};
    bool keepKeys = false;                         // reset(): the keys are still held
    Slot<ModPlan> planSlot;
    std::array<Slot<Wavetable>, P::numOscs> tableSlots;
    struct Heard : Recordings { std::shared_ptr<const Spectrum> spectrum; uint32_t id = 0; }; // with what spectra need, once it is ready
    std::array<Slot<Heard>, P::numOscs> recordingSlots;
    uint32_t recordingsGiven = 0;
    std::array<std::unique_ptr<GrainPool>, P::numOscs> grains;
    std::array<std::unique_ptr<SpectralPool>, P::numOscs> spectra;
    SpectralTurn spectralTurn;                    // one voice begins at a time, all oscillators together
    uint64_t lastTurn = ~uint64_t (0);
    bool needsSpectrum (int osc) const noexcept;
    struct Analysis { std::thread thread; std::atomic<bool> done { false }, stop { false }; std::shared_ptr<const Sample> from; std::shared_ptr<const Spectrum> made; };
    std::weak_ptr<const Sample> hopeless;          // could not be analysed: played whole, not tried again
    std::unique_ptr<Analysis> analysis;            // one at a time, away from the audio thread
    int oscType[P::numOscs] {};                    // what is heard: a change waits for silence
    const ModPlan* plan = nullptr;
    Slot<Sample> noiseSlot;
    using DrawnSet = std::array<std::shared_ptr<const DrawnFilter>, P::numFilters>;
    Slot<DrawnSet> drawnSlot;
    std::shared_ptr<const Wavetable> subTable = Wavetable::subShapes();
    std::array<Shape, size_t (P::numOscs) * 2> remapShapes;                                  // what the sets below were made from
    std::array<Slot<RemapSet>, size_t (P::numOscs) * 2> remapSlots;
    static constexpr int numFades = P::numOscs + 1;                                          // the tables, then the noise
    float tableFade[numFades] {}, tableFadeAt[numFades] {}, tableFadeSlope[numFades] {}; // 1 -> 0 before a table is replaced, then back

    std::atomic<int> swapsHeld { 0 };
    std::atomic<uint32_t> swapsAsked { 0 };
    // The audio thread says that it takes what was written, then looks whether somebody writes; who writes says so,
    // then waits until nothing is being taken. One of the two always sees the other, and the audio thread never waits.
    std::atomic<bool> taking { false };
    struct Taking
    {
        explicit Taking (Engine& x) noexcept : e (x) { e.taking.store (true); alone = e.swapsHeld.load() <= 0; if (! alone) e.taking.store (false); }
        ~Taking() { if (alone) e.taking.store (false); }
        Taking (const Taking&) = delete;
        Taking& operator= (const Taking&) = delete;
        Engine& e;
        bool alone;                                // false: a sound is being written, nothing may be taken
    };
    uint32_t swapsDone = 0;
    bool swapping = false;
    float swapGain = 1;                            // of what is heard, on its way out
    std::array<MidiEvent, 128> waiting {}; int numWaiting = 0; // played meanwhile

    Racks racks;
    std::vector<Voice> voices;
    std::vector<float> filterMemory;               // the delay lines of the voices' filters
    std::unique_ptr<Shared[]> shared;              // LFOs and controllers of all the voices: start and end of the step
    Voice* last = nullptr;                         // the last voice played drives the global destinations
    std::array<float, Source::Count> globalSources {};
    std::array<uint32_t, kMaxUnison> lastPhases[P::numOscs] {};
    Random random;

    double rate = 48000;
    int oversampling = 2;
    std::atomic<bool> offline { false };
    uint64_t time = 0, order = 0, notes = 0;
    std::array<uint32_t, 128> played {};         // the turn of each key, 0: not played yet
    int stepLength = kTick, stepLeft = 0;
    int64_t idle = 0;
    float volume = 0, volumeStep = 0;
    bool pedal = false, quiet = false;
    float bend = 0;
    std::array<Key, 256> stack {}; int stackSize = 0; // keys held, for mono playing
    bool alternate = false;
    Transport transport;

    HalfbandCoefs<12> fine { 0.044 };
    HalfbandCoefs<6> coarse { 0.25 };
    Halfband<12> down2[P::numMixes][2];
    Halfband<6> down4[P::numMixes][2];
    float mix[P::numMixes][2][kMaxSegment] {};     // main, the buses, direct
    bool startMix = true;                          // the next step starts at its values
    int since[P::numMixes] {};                     // samples since something was sent there
    struct Ramp { float v = 0, d = 0; void to (float x, int n, bool snap) noexcept { if (snap) { v = x; d = 0; } else d = (x - v) / float (n); } float next() noexcept { return v += d; } bool any() const noexcept { return v != 0 || d != 0; } };
    Ramp stripGain[P::numMixes][2], busTo[2][P::busPlaces];
    std::atomic<bool> metering { false };
    std::array<std::atomic<float>, P::numStrips + P::numMixes> stripPeaks {};
    void meter (int s, const float* l, const float* r, int n, float gain = 1) noexcept;
    std::atomic<int> shownVoices { 0 };
    std::atomic<float> shownBpm { 120 };
    std::array<std::atomic<float>, P::Count> shownValues {};
    std::array<std::atomic<bool>, P::Count> drivenShown {};
    std::array<std::atomic<float>, Source::Count> shownSources {};
    std::array<std::atomic<float>, kNumLfos> shownLfo {};
    std::array<std::array<std::atomic<float>, 2>, kNumLfos> shownOuts {};
    std::array<std::atomic<float>, P::numFilters> shownCutoffs {};
    std::array<std::atomic<float>, P::numOscs> shownPlaces { -1.0f, -1.0f, -1.0f };
    std::array<std::atomic<int>, P::numOscs> shownZones {};
    static constexpr int mostShown = GrainPool::most;
    std::array<std::array<std::atomic<float>, mostShown>, P::numOscs> shownGrain {};
    std::array<std::atomic<int>, P::numOscs> grainsShown {};
    std::array<std::atomic<float>, P::numEnvs> shownEnv {};
    std::atomic<float> peak[2] {};
    std::atomic<bool> loud { false };
};
}
