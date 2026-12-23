#pragma once
#include "core/Convolver.h"
#include "core/Recording.h"
#include "core/Warp.h"

namespace houle
{
// A recording cut in two: what lasts, and what strikes. Both together are the recording again.
// Heavy to make: never on the audio thread.
class Spectrum
{
public:
    static std::shared_ptr<const Spectrum> of (const std::shared_ptr<const Sample>&, const std::atomic<bool>* stop = nullptr); // prepared once, as long as somebody holds it
    static std::shared_ptr<const Spectrum> ready (const std::shared_ptr<const Sample>&); // only if it was prepared already
    std::shared_ptr<const Sample> tone, hits;
    std::vector<float> onsets;               // samples, where the strokes begin
    bool struck = false;                     // it begins with a stroke rather than with something that lasts
};

// The magnitudes of a recording for the display: columns from left to right, rows from low to high, 0 to 1.
struct Spectrogram { int columns = 0, rows = 0; std::vector<float> level; };
Spectrogram spectrogram (const Sample&, float from, float to, int columns, int rows, double lowest = 30, double highest = 20000);
// The other way: a picture (rows from low to high, 0 to 1) made into sound.
std::shared_ptr<const Sample> soundOf (const Spectrogram&, std::string name, double seconds, double rate = 48000, double lowest = 30, double highest = 16000);

struct SpectralTargets
{
    double scan = 1, speed = 1;              // of the head; of the pitch
    ReadingHead::Bounds bounds;
    float low = 20, high = 20000;            // Hz, as they are heard
    float timbre = 1;                        // by how much the formants move apart from the pitch
    float root = 100;                        // Hz of the recording, for what follows its harmonics
    float hits = 1;                          // level of the strokes
    float bend = 0, shift = 0, smear = 0, gate = 0; // -1 to 1, Hz, 0 to 1, 0 to 1
    float left = 1, right = 1;
    WarpSettings warp;                       // sets the four above, for each voice of the unison
    bool on = true;
};

constexpr int kSpectralSize = 4096, kSpectralHop = kSpectralSize / 4;

// What one voice of a unison needs. Its memory is only used once it has played.
struct SpectralLane
{
    static constexpr int margin = 8, room = kSpectralSize, need = (room + margin * 2) * 2 + kSpectralSize * 2;
    float* sound[2] {};                      // the last frame begins at its margin, over what the others left
    float *re = nullptr, *im = nullptr;      // the last frame, both sides packed in one transform
    double at = 0, centre = 0;               // where it is read, in `sound`; where the last frame was taken
    double step = 1, dstep = 0;
    float l = 0, r = 0, m = 0, dl = 0, dr = 0, dm = 0;
    float rise = 1, drise = 0;               // when it comes or goes by itself
    int level = 0, frames = 0, late = 0;
    bool used = false;
};

// What may begin, for all the spectra of an instrument: a voice at a time, whatever the length of the steps.
struct SpectralTurn
{
    int starts = 1;
    bool queue = false, refused = false;
    void next() noexcept { starts = 1; queue = refused; refused = false; }
    void reset() noexcept { starts = 1; queue = refused = false; }
};

// Shared by the notes of an oscillator: the lanes, and room to work.
class SpectralPool
{
public:
    static constexpr int most = 64;
    SpectralPool();
    void clear() noexcept { for (int i = 0; i < most; ++i) lanes[i].used = false; quota = 1; turned = short_ = starved = false; }
    int take() noexcept { for (int i = 0; i < most; ++i) if (! lanes[i].used) { lanes[i].used = true; return i; } return -1; }
    int room() const noexcept { int n = 0; for (auto& l : lanes) n += ! l.used; return n; }
    // Frames that may wait are made one at a time, and one voice begins at a time: the notes first, then what surrounds them.
    // turn: sixteen samples have gone by, on the clock of the engine.
    void beginStep (bool turn) noexcept { turned = turn; if (turn) quota = 1; short_ = starved; starved = false; }
    // A note found no lane at all: the others give half of theirs.
    void starve() noexcept { starved = true; }
    bool mustTrim() const noexcept { return short_; }
    bool mayBegin (bool note) noexcept
    {
        if (shared->starts <= 0) { shared->refused |= note; return false; }
        if (! note && (shared->queue || shared->refused)) return false;
        --shared->starts; return true;
    }
    SpectralLane& lane (int i) noexcept { return lanes[i]; }
    void frame (SpectralLane&, const Sample&, double centre, const SpectralTargets&, double step, double rate, const Spectrum*, uint32_t seed, double travel) noexcept; // travel: of the head, from one frame to the next
    int quota = 1;
    bool turned = true;
    SpectralTurn* shared = nullptr;          // set by the engine

private:
    bool short_ = false, starved = false;
    void transform (float* re, float* im) const noexcept { for (int p = 0; p < fft.pieces(); ++p) fft.piece (p, re, im); }
    SpectralLane lanes[most];
    std::unique_ptr<float[]> memory;         // left as it comes: what is not played is not touched
    SplitFft fft { kSpectralSize };
    std::vector<float> window, first, xr, xi, pr, pi, power, body, outRe, outIm;
};

class SpectralOsc
{
public:
    void prepare (double oversampledRate) noexcept { rate = oversampledRate; count = 0; alive = false; fresh = true; } // the pool is cleared too
    void start (float from, bool rising) noexcept;
    void rest (SpectralPool*) noexcept;
    SpectralOsc() { for (auto& r : ratios) r = 1; }
    bool sounding() const noexcept { return alive; }
    void step (const Sample&, const Spectrum*, const UnisonLayout&, const SpectralTargets&, SpectralPool&, Random&, int samples) noexcept;
    void render (const Sample&, const Spectrum*, SpectralPool&, float* left, float* right, float* mono, int n) noexcept;
    float shownPlace (const Sample& s) const noexcept { return alive ? float (head.at / std::max (1, s.length())) : -1.0f; }

private:
    struct Stroke { double at = 0; float level = 0, goal = 0; double due = 0; }; // due: where the stroke it was started for begins
    double rate = 96000;
    ReadingHead head;
    ReadingHead::Bounds bounds;
    double pace = 0, size = 1;
    int mine[kMaxUnison] {}, count = 0, voices = 0, held = 0; // held: the lanes that this note keeps, of the voices that are asked for
    int old[kMaxUnison] {};                  // what each lane replaces, -1: nothing
    float semis[kMaxUnison] {};              // the detune that ratios were computed for: steps may be a sample long
    double ratios[kMaxUnison];
    double settling = 0;                     // samples left to share the level again between fewer lanes
    float first = 0, gate = 1, dgate = 0;
    bool alive = false, fresh = true, rises = false;
    Stroke strokes[2];                       // the one that is heard, the one that is left
    double hitStep = 1, dhitStep = 0;
    int hitLevel = 0;
    float hitGain[2] {}, dhitGain[2] {}, hitMono = 1, dhitMono = 0, cut[2] { 0, 1 }, state[2][4] {};
};
}
