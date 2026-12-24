#include "engine/Engine.h"
#include "core/Stop.h"
#include "params/Registry.h"
#include <chrono>
#include <cstring>

namespace luma
{
using namespace P;

namespace
{
struct Glide // a controller: two poles, so that a jump has no edge
{
    float goal = 0, mid = 0, value = 0;
    void jump (float x) noexcept { goal = mid = value = x; }
    bool still() const noexcept { return value == goal && mid == goal; }
    void move (float k) noexcept
    {
        if (still()) return;
        mid += (goal - mid) * k; value += (mid - value) * k;
        if (std::fabs (goal - mid) + std::fabs (mid - value) < 1e-5f) mid = value = goal;
    }
};
}

// All that moves with time exists twice, at the start and at the end of a step: an event that cuts
// the step starts again from the first.
struct Engine::Motion
{
    Envelope env[numEnvs];
    luma::Lfo lfo[numLfos];
    double glide = 1; // 0 -> 1
    double age = 0;   // since the note began, seconds
    float fade = 1;   // stolen: goes down to 0 within a few milliseconds
    Glide pressure, slideX, slideY; // of the note alone
    Glide filterOn[numFilters], series, toFilters[numSources]; // switches, turned within a few milliseconds
    Glide vary[VaryTime]; // pan, tuning and cutoff of the variation by voice

    bool settled() const noexcept
    {
        bool still = glide >= 1 && series.still();
        for (auto& g : filterOn) still &= g.still();
        for (auto& g : toFilters) still &= g.still();
        for (auto& g : vary) still &= g.still();
        return still;
    }
    // The LFOs that nothing uses stay where they are, on both sides: with fast steps, copying them
    // would cost as much as computing the others.
    void follow (const Motion& m, uint32_t lfos) noexcept
    {
        std::copy (m.env, m.env + numEnvs, env);
        for (int l = 0; l < numLfos; ++l) if (lfos >> l & 1) lfo[l] = m.lfo[l];
        glide = m.glide; age = m.age; fade = m.fade; pressure = m.pressure; slideX = m.slideX; slideY = m.slideY; series = m.series;
        std::copy (m.filterOn, m.filterOn + numFilters, filterOn);
        std::copy (m.toFilters, m.toFilters + numSources, toFilters);
        std::copy (m.vary, m.vary + VaryTime, vary);
    }
};
struct Engine::Shared
{
    luma::Lfo lfo[numLfos];
    Glide wheel, pressure, bend, expression[1 + kNumExpressions];
    // The mixer: where each strip goes, whether it is heard; the same for the buses and the four mixes.
    Glide place[numStrips][numMixes], open[numStrips], busPlace[2][busPlaces], mixOpen[numMixes];
    bool turning = true;
};

// The recordings that one note plays in an oscillator. Those of the note before may still be on their way out.
struct Engine::Reader
{
    struct Layer
    {
        RecordingOsc osc;
        const Sample* sample = nullptr;            // null: free
        const Zone* zone = nullptr;                // null: a recording alone
        float from = 0, to = 1;                    // the part of it that is played
        double born = 0;                           // age of the note when it began
        float level = 1;                           // of the zone, velocity included
        bool leaving = false, waits = true;        // waits: for its turn to begin
    };
    std::array<Layer, size_t (Instrument::layers) * 3> layers; // two notes on their way out, and this one
    GrainOsc grains;
    SpectralOsc spectral;
    float from = 0, to = 1;                        // the slice they take
    double released = -1;                          // age of the note when its key went up
    bool on = false;                               // the oscillator was switched on
    bool sounding() const noexcept { for (auto& l : layers) if (l.sample) return true; return grains.sounding() || spectral.sounding(); }
    void rest (GrainPool* g, SpectralPool* s) noexcept { for (auto& l : layers) { l.sample = nullptr; l.osc.rest(); } grains.rest (g); spectral.rest (s); }
};

struct Engine::Voice
{
    Motion motion[2];            // where the step begins, where it ends: they change places after each step
    int now = 0;
    Motion& at() noexcept { return motion[now]; }
    const Motion& at() const noexcept { return motion[now]; }
    Motion& end() noexcept { return motion[now ^ 1]; }
    WavetableOsc osc[numOscs], sub;
    Reader reader[numOscs];
    bool reads[numOscs] {};                    // recordings, instead of a wavetable
    bool sounds (int o) const noexcept { return reads[o] ? reader[o].sounding() : osc[o].sounding(); }
    bool closing (int o) const noexcept { if (! reads[o]) return osc[o].closing(); for (auto& l : reader[o].layers) if (l.sample && l.osc.closing()) return true; return reader[o].grains.closing(); }
    int warpMode (int o, int slot) const noexcept { if (! reads[o]) return osc[o].warpMode (slot); for (auto& l : reader[o].layers) if (l.sample && ! l.waits) return l.osc.warpMode (slot); return reader[o].grains.sounding() ? reader[o].grains.warpMode (slot) : 0; }
    SamplePlayer noise;
    bool noiseOn = false;                      // switched on during the note: it starts then
    UnisonSettings unison[numOscs];
    UnisonLayout layout[numOscs];
    float note[numOscs] { -1e9f, -1e9f, -1e9f }, frequency[numOscs] {};
    std::array<float, P::Count> v {};
    std::array<float, Source::Count> src {};
    int channel = 0, key = -1, varyStep = 0;
    float pitchFrom = 60, pitchTo = 60;
    float velocity = 0, each = 0;
    uint32_t turn = 0;                         // of the recordings that take turns
    float bent = 0;                            // semitones, by the wheel
    bool member = false;                       // of an MPE zone: its channel is its own
    bool parted = false;                       // its key is up: the channel belongs to the next finger
    float ownBend = 0;                         // the wheel of that channel, -1 to 1
    float slide = 0;                           // seconds, when this note has its own glide
    bool inZone[numOscs] { true, true, true }; // the key and the velocity it was played with
    bool active = false, held = false, sustained = false, stale = true;
    uint64_t born = 0, released = 0;
    float gain = 0, dgain = 0;   // amplitude of the voice
    bool dying = false;
    luma::Filter filter[numFilters];
    struct Ramp { float v = 0, d = 0; void to (float x, float k, bool snap) noexcept { if (snap) { v = x; d = 0; } else d = (x - v) * k; } float next() noexcept { return v += d; } };
    Ramp send[numSources][numFilters];           // to each filter
    Ramp to[numStrips][numMixes];                // to each mix
    Ramp out[numFilters][2], series;
    uint32_t goes[numStrips] {}, mixes = 0;      // which mixes get something: a bit for each
    bool filterRuns[numFilters] {}, fresh = true, away[numSources] {}; // away: silent sources, not followed
    float lastOut[numNodes] {};                // last sample of each part, for the loops between them
    int order[numNodes] { NodeA, NodeB, NodeC, NodeSub, NodeNoise, NodeFilter1, NodeFilter2 };
    uint32_t heard = 0;                        // parts whose sound modulates something
    bool loops = false;
    // Steps since something moved that no route moves: the settings, the pitch, the switches. From the
    // third one, what depends on them alone is not computed again. With fast modulation, that is most of it.
    int still = 0;
    float bend = 0, pitch = 60, glided = 60;   // glided: the key alone
    uint32_t sounding = 0;
    UnisonLayout one = layoutUnison ({});
};

static float smoothstep (float x) noexcept { return x * x * (3 - 2 * x); }

static constexpr double divisionBeats[] = { 128, 64, 32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125, 0.0625, 0.03125, 0.015625 };

Engine::Engine() : voices (maxVoices), shared (std::make_unique<Shared[]> (2))
{
    const auto& r = registry();
    for (size_t i = 0; i < r.size(); ++i) target[i] = r[i].defaultNorm();
    for (auto& d : dirty) d = ~0ull;
    prepareWarps(); prepareSamples(); prepareChaos(); GrainWindow::prepare();
    for (auto& g : grains) g = std::make_unique<GrainPool>();
    for (auto& s : spectra) { s = std::make_unique<SpectralPool>(); s->shared = &spectralTurn; }
    setPatch (Patch());
    prepare (48000);
}

void Engine::setParam (int i, float n) noexcept
{
    if (! std::isfinite (n)) return;
    target[size_t (i)].store (clamp (n, 0.0f, 1.0f), std::memory_order_relaxed);
    dirty[size_t (i) / 64].fetch_or (1ull << (i & 63), std::memory_order_release);
}

const ParamInfo& Engine::info (int i) const noexcept
{
    static_assert (P::numFxSlots == kFxSlots && P::FxSlotParams - P::FxFirst == kFxParams);
    if (P::isFx (i)) if (const auto* m = fxMeaning (i, racks.typeOf (fxSlotOf (i)))) return *m;
    return registry()[size_t (i)];
}

void Engine::setPatch (const Patch& p)
{
    racks.setPatch (p.fx);
    if (tuningSlot.latest() != p.tuning) tuningSlot.publish (p.tuning);
    if (const auto now = scoreSlot.latest(); ! now || ! (*now == p.score)) scoreSlot.publish (std::make_shared<const Score> (p.score));
    for (size_t i = 0; i < remapSlots.size(); ++i)
    {
        if (remapSlots[i].latest() && p.remaps[i] == remapShapes[i]) continue;
        remapShapes[i] = p.remaps[i];
        const auto make = [] (const Shape& x)
        {
            auto set = std::make_shared<RemapSet>();
            for (int v = 0; v < 4; ++v) (*set)[size_t (v)] = RemapTable (x, v);
            return set;
        };
        static const std::shared_ptr<const RemapSet> straight = make (Route::straight()); // the usual one, shared
        remapSlots[i].publish (p.remaps[i] == Route::straight() ? straight : make (p.remaps[i]));
    }
    planSlot.publish (compile (p.routes, p.lfos, p.paths, p.velocity, p.note));
    if (const auto now = drawnSlot.latest(); ! now || *now != p.drawn) drawnSlot.publish (std::make_shared<const DrawnSet> (p.drawn));
    if (noiseSlot.latest() != p.noise) noiseSlot.publish (p.noise);
    for (size_t i = 0; i < tableSlots.size(); ++i)
    {
        if (tableSlots[i].latest() != p.tables[i]) tableSlots[i].publish (p.tables[i]);
        if (const auto now = recordingSlots[i].latest(); ! now || ! (static_cast<const Recordings&> (*now) == p.recordings[i]))
        {
            auto h = std::make_shared<Heard>();
            static_cast<Recordings&> (*h) = p.recordings[i]; h->id = ++recordingsGiven;
            if (needsSpectrum (int (i))) h->spectrum = Spectrum::ready (h->sample); // otherwise in the background
            recordingSlots[i].publish (std::move (h));
        }
    }
}
void Engine::hold (bool on) noexcept
{
    if (! on) { swapsAsked.fetch_add (1); swapsHeld.fetch_sub (1); return; }
    swapsHeld.fetch_add (1);
    // As long as the beginning of a step, at most. A host that has frozen its audio thread right there must not freeze this one.
    if (! taking.load()) return;
    for (const auto start = std::chrono::steady_clock::now(); taking.load() && std::chrono::steady_clock::now() - start < std::chrono::milliseconds (200);) std::this_thread::yield();
}
Engine::~Engine() { if (analysis) { analysis->stop = true; analysis->thread.join(); } }
void Engine::complete()
{
    for (int i = 0; i < numOscs + 1; ++i) // each analysis begins once the one before is published
    {
        collect();
        if (! analysis) return;
        while (stopFlag && ! analysis->done) { if (stopAsked()) analysis->stop = true; std::this_thread::sleep_for (std::chrono::milliseconds (1)); }
        analysis->thread.join(); analysis->thread = std::thread ([] {});
    }
    collect();
}
bool Engine::needsSpectrum (int o) const noexcept { return int (std::lround (info (osc (o, OscType)).toReal (target[size_t (osc (o, OscType))].load (std::memory_order_relaxed)))) == TypeSpectral; }

void Engine::collect()
{
    // An oscillator that became spectral: its recording is analysed meanwhile, and played whole until then.
    if (analysis && analysis->done)
    {
        analysis->thread.join();
        if (! analysis->made) hopeless = analysis->from;
        for (int o = 0; o < numOscs; ++o)
            if (const auto now = recordingSlots[size_t (o)].latest(); now && analysis->made && now->sample == analysis->from && ! now->spectrum && needsSpectrum (o))
            {
                auto h = std::make_shared<Heard> (*now);
                h->spectrum = analysis->made;
                recordingSlots[size_t (o)].publish (std::move (h));
            }
        analysis.reset();
    }
    for (int o = 0; o < numOscs && ! analysis; ++o)
        if (const auto now = recordingSlots[size_t (o)].latest(); now && now->sample && ! now->spectrum && needsSpectrum (o) && hopeless.lock() != now->sample)
        {
            analysis = std::make_unique<Analysis>();
            analysis->from = now->sample;
            try { analysis->thread = std::thread ([a = analysis.get()] { stopFlag = &a->stop; try { a->made = Spectrum::of (a->from, &a->stop); } catch (...) {} a->done = true; }); }
            catch (...) { analysis.reset(); break; }
        }
    planSlot.collect(); noiseSlot.collect(); drawnSlot.collect(); racks.collect(); tuningSlot.collect();
    for (auto& s : tableSlots) s.collect();
    for (auto& s : recordingSlots) s.collect();
    for (auto& s : remapSlots) s.collect();
}

void Engine::prepare (double sr)
{
    rate = sr;
    const size_t each = luma::Filter::memoryNeeded (rate * 4);
    filterMemory.assign (each * size_t (maxVoices * numFilters), 0.0f);
    racks.prepare (rate);
    oversampling = 0; // everything is prepared again
    keys.prepare (rate);
    reset();
}

void Engine::reset() noexcept
{
    swapsDone = swapsAsked.load(); // before anything is taken
    swapping = false; swapGain = 1; numWaiting = 0;
    numDriven = 0; isDriven = {}; for (auto& d : drivenShown) d.store (false, std::memory_order_relaxed);
    for (auto& v : voices)
    {
        for (auto& e : v.at().env) e.kill();
        v.active = v.held = v.sustained = v.dying = false;
        for (int o = 0; o < numOscs; ++o) restReader (v, o); // what they read may be gone
    }
    shared[0] = Shared();
    shared[0].bend.jump (0.5f);
    shared[1] = shared[0];
    for (auto& d : dirty) d.store (~0ull);
    for (auto& s : tableSlots) s.adopt();
    for (auto& s : recordingSlots) s.adopt();
    for (int i = 0; i < int (remapSlots.size()); ++i) adoptCurves (i);
    noiseSlot.adopt(); drawnSlot.adopt();
    for (int o = 0; o < numFades; ++o) { tableFade[o] = tableFadeAt[o] = 1; tableFadeSlope[o] = 0; }
    pickUpChanges (true);
    if (keepKeys) keys.restart();
    keys.use (real.data(), scoreSlot.adopt());
    if (! keepKeys) keys.reset();
    keys.settle();
    for (int o = 0; o < numOscs; ++o) oscType[o] = int (base[osc (o, OscType)]);
    for (int o = 0; o < numOscs; ++o) { grains[size_t (o)]->clear(); spectra[size_t (o)]->clear(); }
    stepLeft = 0; applyQuality(); // no step to close: everything begins again
    racks.reset();
    place (shared[0], 1); shared[1] = shared[0];
    for (int m = 0; m < numMixes; ++m) { for (int c = 0; c < 2; ++c) { down2[m][c].reset(); down4[m][c].reset(); } since[m] = 1 << 20; }
    for (auto& m : stripGain) for (auto& g : m) g = {};
    for (auto& b : busTo) for (auto& g : b) g = {};
    startMix = true;
    globalSources = {};
    globalSources[Source::Constant] = 1;
    globalSources[Source::PitchBend] = 0.5f;
    stackSize = 0; last = nullptr;
    random.seed (1);
    played.fill (0); time = order = notes = 0; stepLeft = 0; lastTurn = ~uint64_t (0); spectralTurn.reset(); numMoved = 0; quiet = false;
    idle = 1ll << 40; // silent for long: the first values given by the host are taken as they are
    pedal = alternate = false; bend = 0;
    if (! keepKeys) { for (int c = 0; c < 16; ++c) clearChannel (c); registered.fill (0x3FFF); }
    tuning = tuningSlot.adopt();
    volume = real[MasterVolume]; volumeStep = 0;
}

void Engine::applyQuality() noexcept
{
    const int off = int (base[OfflineQuality]);
    const int q = offline.load (std::memory_order_relaxed) && off > 0 ? off - 1 : int (base[Quality]);
    if (const int factor = 1 << q; factor != oversampling)
    {
        if (stepLeft > 0) cutStep(); // it was prepared for another number of samples: its ramps would go past their goals
        setOversampling (factor);
    }
}

void Engine::setOversampling (int factor) noexcept
{
    for (int m = 0; m < numMixes; ++m) for (int c = 0; c < 2; ++c) { down2[m][c].reset(); down4[m][c].reset(); }
    oversampling = factor;
    const size_t each = filterMemory.size() / size_t (maxVoices * numFilters);
    float* memory = filterMemory.data();
    for (auto& g : grains) g->prepare (rate * factor); // the notes let go of them below
    for (auto& s2 : spectra) s2->clear();
    for (auto& v : voices)
    {
        v.still = 0;
        for (auto& o : v.osc) o.prepare (rate * factor);
        for (auto& r : v.reader) for (auto& l : r.layers) l.osc.prepare (rate * factor, factor > 1);
        for (int o = 0; o < numOscs; ++o)
        {
            auto& r = v.reader[o];
            const bool heard = r.grains.sounding() || r.spectral.sounding();
            r.grains.prepare (rate * factor, factor > 1); r.spectral.prepare (rate * factor);
            if (heard && v.active && oscType[o] >= TypeGranular) startReader (v, o, false); // a note that is held begins again
        }
        v.sub.prepare (rate * factor); v.noise.prepare (rate * factor, factor > 1);
        for (auto& f : v.filter) { f.prepare (rate * factor, memory, each); memory += each; }
    }
}

// Values changed by the host or the interface since the last block.
void Engine::pickUpChanges (bool snap) noexcept
{
    const bool newPlan = (planSlot.changed() && ! asked()) || snap, still = idle > 0 && racks.silent(); // still: nobody can hear a jump
    racks.look();
    if (newPlan) plan = planSlot.adopt();
    for (size_t w = 0; w < words; ++w)
        for (uint64_t bits = dirty[w].load (std::memory_order_relaxed) ? dirty[w].exchange (0, std::memory_order_acquire) : 0; bits != 0; bits &= bits - 1)
        {
#if defined(_MSC_VER)
            unsigned long b; _BitScanForward64 (&b, bits);
#else
            const int b = __builtin_ctzll (bits);
#endif
            const size_t i = w * 64 + size_t (b);
            if (i >= P::Count) break;
            if (isDriven[i]) continue; // taken when the clip lets go of it
            goal[i] = target[i].load (std::memory_order_relaxed);
            aim (i, snap || still);
        }
    if (newPlan)
    {
        real = base;
        if (plan) applyRoutes (plan->global, globalSources.data(), real.data(), last ? last->each : 0);
        for (auto& v : voices) v.stale = true;
    }
}

void Engine::adoptCurves (int i) noexcept
{
    remapSlots[size_t (i)].adopt();
    const int o = i / 2 * 2;
    for (auto& v : voices) v.osc[i / 2].setCurves (remapSlots[size_t (o)].get(), remapSlots[size_t (o + 1)].get());
}

// A modulated value is left to applyRoutes(): the envelopes and LFOs must never see it without its
// modulation, even for one step.
void Engine::aim (size_t i, bool snap) noexcept
{
    if (int (i) >= mixBase && int (i) < arpBase) shared[0].turning = true;
    if (snap || info (int (i)).discrete() || (P::isFx (int (i)) && ! racks.heard (fxSlotOf (int (i)))))
    {
        norm[i] = mid[i] = goal[i];
        setBase (i, registry()[i].toReal (norm[i]));
    }
    else if (! isMoving[i]) { isMoving[i] = true; moving[size_t (numMoving++)] = int (i); }
}

void Engine::drive() noexcept
{
    std::array<Player::Drive, kMaxLanes> now;
    const int n = keys.drives (now);
    if (n == 0 && numDriven == 0) return;
    for (int i = 0; i < numDriven; ++i) isDriven[size_t (driven[size_t (i)])] = false;
    const auto old = driven; const int numOld = numDriven;
    numDriven = 0;
    const bool still = idle > 0 && racks.silent();
    for (int i = 0; i < n; ++i)
    {
        const auto p = size_t (now[size_t (i)].target);
        const auto& f = info (int (p));
        if (! f.automatable || isDriven[p]) continue;
        isDriven[p] = true; driven[size_t (numDriven++)] = int (p); drivenShown[p].store (true, std::memory_order_relaxed);
        if (const float x = f.snap (now[size_t (i)].value); x != goal[p]) { goal[p] = x; aim (p, still); }
    }
    for (int i = 0; i < numOld; ++i) // let go: back to what the user had set. On the way out that is already the next sound's: it stays where it is
        if (const auto p = size_t (old[size_t (i)]); ! isDriven[p]) { drivenShown[p].store (false, std::memory_order_relaxed); if (swapping) continue; goal[p] = target[p].load (std::memory_order_relaxed); aim (p, still); }
}

void Engine::setBase (size_t i, float value) noexcept
{
    base[i] = value;
    if (! plan || ! plan->toGlobal[i]) real[i] = value;
    if (! plan || ! plan->toVoice[i]) for (auto& v : voices) { v.still = 0; if (v.active) v.v[i] = value; }
    else for (auto& v : voices) v.still = 0;
}

void Engine::smoothParams (int samples) noexcept
{
    numMoved = 0;
    if (numMoving == 0) return;
    const auto& r = registry();
    const float k = 1 - same::exp (-float (samples) / float (rate * 0.003));
    for (int m = 0; m < numMoving;)
    {
        const size_t i = size_t (moving[size_t (m)]);
        moved[size_t (numMoved++)] = int (i); normAt[i] = norm[i]; midAt[i] = mid[i];
        mid[i] += (goal[i] - mid[i]) * k;
        norm[i] += (mid[i] - norm[i]) * k;
        const bool there = std::fabs (goal[i] - norm[i]) < 2e-5f && std::fabs (goal[i] - mid[i]) < 2e-5f;
        if (there) norm[i] = mid[i] = goal[i];
        setBase (i, r[i].toReal (norm[i]));
        if (there) { isMoving[i] = false; moving[size_t (m)] = moving[size_t (--numMoving)]; }
        else ++m;
    }
}

void Engine::applyRoutes (const std::vector<ModPlan::Entry>& list, const float* src, float* v, float each) noexcept
{
    const auto& r = registry();
    const auto read = [&] (int s, const ModPlan::Entry& e)
    {
        if (s >= Source::Macro1 && s <= Source::Macro8) return v[macro (s - Source::Macro1)];
        if (s == Source::RandomEach) { const float x = each + e.eachSeed; return x - std::floor (x); }
        return src[s];
    };
    for (size_t i = 0; i < list.size();)
    {
        const int d = list[i].dest;
        float sum = 0;
        for (; i < list.size() && list[i].dest == d; ++i)
        {
            const auto& e = list[i];
            float s = read (e.source, e);
            if (e.curved) s = e.curve.at (s);
            if (e.bipolar) s -= 0.5f; // same span, with the knob in the middle
            if (e.aux != Source::None)
            {
                float a = read (e.aux, e);
                if (e.auxCurved) a = e.auxCurve.at (a);
                s *= e.invert ? 1 - a : a;
            }
            sum += s * v[e.amount];
        }
        v[d] = r[size_t (d)].toReal (norm[size_t (d)] + sum);
    }
}

Envelope::Settings Engine::envSettings (int e, const float* v, float times) const noexcept
{
    const float* p = v + env (e, 0);
    Envelope::Settings s { p[EnvAttack], p[EnvHold], p[EnvDecay], p[EnvSustain], p[EnvRelease], p[EnvCurveA], p[EnvCurveD], p[EnvCurveR] };
    if (p[EnvSync] > 0.5f)
        for (float* t : { &s.attack, &s.hold, &s.decay, &s.release })
            *t = float (syncedSeconds (double (*t), transport.bpm));
    for (float* t : { &s.attack, &s.hold, &s.decay, &s.release }) *t *= times;
    return s;
}

double syncedSeconds (double seconds, double bpm) noexcept
{
    // Nearest subdivision, straight, dotted or triplet, on a logarithmic scale.
    if (seconds < 0.001) return 0;
    const double beats = seconds * bpm / 60;
    double best = 1, distance = 1e9;
    for (double d : divisionBeats)
        for (double m : { 1.0, 1.5, 2.0 / 3 })
            if (const double x = std::fabs (same::log (d * m / beats)); x < distance - 1e-9) { distance = x; best = d * m; }
    return best * 60 / bpm;
}

LfoSettings Engine::lfoSettings (int l, const float* v) const noexcept
{
    const float* p = v + lfo (l, 0);
    LfoSettings s;
    s.mode = LfoSettings::Mode (int (p[LfoMode]));
    s.direction = LfoSettings::Direction (int (p[LfoDirection])); s.kind = int (p[LfoType]);
    s.phase = p[LfoPhase] / 360; s.rise = p[LfoRise]; s.delay = p[LfoDelay]; s.smooth = p[LfoSmooth];
    if (p[LfoSync] > 0.5f)
    {
        double beats = divisionBeats[int (p[LfoDivision])];
        if (p[LfoTriplet] > 0.5f) beats *= 2.0 / 3;
        if (p[LfoDotted] > 0.5f) beats *= 1.5;
        s.cyclesPerSample = transport.bpm / (60 * rate * beats);
    }
    else s.cyclesPerSample = double (p[LfoRate]) * (p[LfoTimesTen] > 0.5f ? 10 : 1) / rate;
    return s;
}

void Engine::advanceLfo (luma::Lfo& o, int l, const float* v, int n, int ahead) noexcept
{
    auto s = lfoSettings (l, v);
    const float* p = v + lfo (l, 0);
    const auto& t = curvesOf (l, s.kind);
    if (s.mode == LfoSettings::Free && p[LfoHost] > 0.5f && transport.playing)
    {
        const double perBeat = s.cyclesPerSample * rate * 60 / transport.bpm;
        if (p[LfoSync] < 0.5f) o.placeAt (transport.seconds * s.cyclesPerSample * rate + s.cyclesPerSample * ahead, s, t, n, rate);
        else if (base[SwingAmount] <= 0 || p[LfoSwing] < 0.5f) o.placeAt (transport.ppq * perBeat + s.cyclesPerSample * ahead, s, t, n, rate);
        else o.placeAt (keys.written (transport.ppq + ahead * transport.bpm / (60 * rate)) * perBeat, s, t, n, rate);
        return;
    }
    if (base[SwingAmount] > 0 && p[LfoSync] > 0.5f && p[LfoSwing] > 0.5f && n > 0)
    {
        // As fast as the song as written goes by, during these samples.
        const double each = transport.bpm / (60 * rate), to = keys.position() + ahead * each;
        s.cyclesPerSample *= (keys.written (to) - keys.written (to - n * each)) / (n * each);
    }
    o.advance (s, t, n, rate);
}

bool Engine::sharedLfo (int l) const noexcept { return base[lfo (l, LfoMono)] > 0.5f || int (base[lfo (l, LfoMode)]) == LfoSettings::Free; }

void Engine::setFixedSources (Voice& v, bool sameNote) noexcept
{
    if (! sameNote)
    {
    v.src[Source::Velocity] = plan->velocity.at (v.velocity);
    v.src[Source::NoteNumber] = plan->note.at (float (v.key) / 127);
    }
    for (int s : { int (Source::ModWheel), int (Source::PitchBend), int (Source::ChannelPressure), int (Source::ActiveVoices), int (Source::Constant) })
        v.src[size_t (s)] = globalSources[size_t (s)];
}

void Engine::prime (Voice& v) noexcept
{
    v.still = 0;
    if (! plan) return;
    setFixedSources (v);
    v.src[Source::PolyPressure] = v.src[Source::MpeZ] = v.at().pressure.value; v.src[Source::MpeX] = v.at().slideX.value; v.src[Source::MpeY] = v.at().slideY.value;
    for (int e = 0; e < numEnvs; ++e) v.src[size_t (Source::Env1 + e)] = v.at().env[e].value();
    for (int l = 0; l < numLfos; ++l)
        if (plan->lfosUsed >> l & 1)
        {
            if (! sharedLfo (l)) advanceLfo (v.at().lfo[l], l, v.v.data(), 0, 0);
            const auto& o = sharedLfo (l) ? shared[0].lfo[l] : v.at().lfo[l];
            v.src[size_t (Source::Lfo1 + l)] = o.out; v.src[size_t (Source::LfoY1 + l)] = o.outY;
        }
    applyRoutes (plan->voice, v.src.data(), v.v.data(), v.each);
}

void Engine::noteOn (const Player::Note& n) noexcept
{
    if (! plays (n.key, n.channel)) return; // no note there in this tuning
    const bool tied = stackSize > 0;
    if (stackSize == int (stack.size())) { std::copy (stack.begin() + 1, stack.end(), stack.begin()); --stackSize; }
    stack[size_t (stackSize++)] = { n.channel, n.key };
    play (n, tied);
}

float Engine::notePitch (int key, int channel) const noexcept
{
    if (tuning) return tuning->at (key);
    if (! retuned) return float (key);
    const double f = retuner->frequency (clamp (key, 0, 127), lowerZone + upperZone > 0 ? -1 : channel);
    return f > 0 && f < 1e5 ? float (69 + 12 * same::log2 (f / 440)) : float (key);
}
bool Engine::plays (int key, int channel) const noexcept
{
    if (tuning) return tuning->mapped[size_t (key & 127)];
    return ! retuned || retuner->mapped (key & 127, lowerZone + upperZone > 0 ? -1 : channel);
}
float Engine::stepsPitch (const Voice& v, float periods, float steps) const noexcept
{
    const float period = tuning ? tuning->period : retuned ? float (clamp (retuner->period(), 0.01, 120.0)) : 12;
    const int whole = int (std::floor (steps)); // between two steps when something moves it
    const float low = notePitch (v.key + whole, v.channel), high = steps > float (whole) ? notePitch (v.key + whole + 1, v.channel) : low;
    return periods * period + lerp (low, high, steps - float (whole)) - notePitch (v.key, v.channel);
}
void Engine::tune() noexcept
{
    // The parameter speaks for controllers that say nothing.
    if (const bool on = base[Mpe] > 0.5f; on != mpeAsked) { mpeAsked = on; if (on != (lowerZone + upperZone > 0)) zonesGiven = false; } // moved after the controller spoke: it decides again
    if (! zonesGiven && ! swapping)
        if (const int zone = base[Mpe] > 0.5f ? 15 : 0; zone != lowerZone || upperZone > 0) { lowerZone = zone; upperZone = 0; for (int c = 0; c < 16; ++c) clearChannel (c); }
    bool moved = false;
    if (! swapping && tuningSlot.changed() && ! asked()) { tuning = tuningSlot.adopt(); moved = true; }
    const bool given = ! tuning && retuner && base[MtsEsp] > 0.5f && retuner->connected();
    moved |= given != retuned; retuned = given;
    if (given && retuner->changed()) moved |= base[MtsNoteOn] < 0.5f;
    if (base[P::A4] != a4) { a4 = base[P::A4]; a4Shift = 12 * same::log2 (a4 / 440); if (std::fabs (a4 - 440) < 1e-3f) a4Shift = 0; moved = true; }
    if (! moved) return;
    for (auto& v : voices)
        if (v.active) { v.pitchTo = notePitch (v.key, v.channel); if (v.at().glide >= 1) v.pitchFrom = v.pitchTo; v.still = 0; }
}
void Engine::play (const Player::Note& note, bool tied) noexcept
{
    const int channel = note.channel, key = note.key;
    const float velocity = note.velocity;
    const bool mono = base[Mono] > 0.5f, connected = tied && base[Legato] > 0.5f;
    const float to = notePitch (key, channel), from = last ? last->pitchTo : to;
    Voice* v = nullptr;
    if (mono) for (auto& o : voices) if (o.active && ! o.dying && (! v || o.born > v->born)) v = &o;

    const bool keep = v != nullptr;
    if (keep)
    {
        // Where the glide is now becomes its starting point.
        v->pitchFrom = lerp (v->pitchFrom, v->pitchTo, Envelope::shape (float (v->at().glide), v->v[PortaCurve]));
        // Notes left from before Mono was switched on.
        for (auto& o : voices) if (&o != v && o.active && ! o.dying && (o.held || o.sustained)) releaseVoice (o, 0.5f);
    }
    else
    {
        if (base[SameNote] > 0.5f)
            for (auto& o : voices) if (o.active && ! o.dying && o.key == key && o.channel == channel) o.dying = true;
        int count = 0;
        for (auto& o : voices) count += o.active && ! o.dying;
        const int limit = mono ? 1 : int (base[Polyphony]);
        for (; count >= limit; --count)
        {
            Voice* victim = nullptr;
            const int rule = int (base[StealPriority]);
            const auto better = [&] (const Voice& a, const Voice& b) // a goes rather than b
            {
                const bool ra = ! a.held && ! a.sustained, rb = ! b.held && ! b.sustained;
                if (ra != rb) return ra;
                if (ra) return a.released < b.released;
                switch (rule)
                {
                    case 0:
                    {
                        // A note that is still rising is not a quiet one: a chord must not steal itself.
                        const bool ua = a.at().env[0].current() == Envelope::Attack, ub = b.at().env[0].current() == Envelope::Attack;
                        if (ua != ub) return ub;
                        if (! ua && a.gain != b.gain) return a.gain < b.gain;
                        break;
                    }
                    case 1: return a.born < b.born; // the name says who stays
                    case 2: return a.born > b.born;
                    case 3: if (a.key != b.key) return a.key < b.key; break;
                    case 4: if (a.key != b.key) return a.key > b.key; break;
                    case 5: if (a.velocity != b.velocity) return a.velocity < b.velocity; break;
                    default: break;
                }
                return a.born < b.born;
            };
            for (auto& o : voices) if (o.active && ! o.dying && (! victim || better (o, *victim))) victim = &o;
            if (! victim) break;
            victim->dying = true;
        }
        for (auto& o : voices) if (! o.active) { v = &o; break; }
        if (! v) // every slot is fading: take the one that is closest to silence
        {
            v = &voices[0];
            for (auto& o : voices) if (o.gain < v->gain) v = &o;
        }
        v->at() = v->end() = Motion();
        v->v = base;
        v->stale = false;
        v->gain = 0; v->dying = false;
        v->pitchFrom = to;
        for (auto& u : v->unison) u.voices = 0;
        v->fresh = true;
        for (auto& runs : v->filterRuns) runs = false;
        for (int f = 0; f < numFilters; ++f) v->at().filterOn[f].jump (base[filter (f, FltOn)]);
        for (int s = 0; s < numSources; ++s) v->at().toFilters[s].jump (base[sourceRoute (s)] < 0.5f ? 1.0f : 0.0f);
        std::fill (std::begin (v->lastOut), std::end (v->lastOut), 0.0f);
        for (int s = Source::OscA; s <= Source::Filter2; ++s) v->src[size_t (s)] = 0.5f;
        v->noise.rest();
        for (int o = 0; o < numOscs; ++o) restReader (*v, o);
        v->at().series.jump (base[FilterSeries]);
    }

    v->channel = channel; v->key = key; v->velocity = velocity;
    const int struck = clamp (int (std::lround (velocity * 127)), 1, 127);
    for (int o = 0; o < numOscs; ++o)
    {
        const float* z = base.data() + zone (o, 0);
        v->inZone[o] = key >= int (z[ZoneKeyLow]) && key <= int (z[ZoneKeyHigh]) && struck >= int (z[ZoneVelLow]) && struck <= int (z[ZoneVelHigh]);
    }
    v->still = 0;
    v->active = v->held = true; v->sustained = false;
    v->born = ++order;
    v->member = member (channel); v->parted = false; v->ownBend = v->member ? channelBend[size_t (channel)] : 0;
    v->at().pressure.jump (v->member ? channelZ[size_t (channel)] : 0); // what the finger did before the note counts
    v->at().slideX.jump (v->member ? 0.5f + 0.5f * channelBend[size_t (channel)] : 0.5f);
    v->at().slideY.jump (v->member ? channelY[size_t (channel)] : 0);
    v->each = random.uni();
    alternate = ! alternate;
    v->src[Source::Random1] = random.uni();
    v->src[Source::Random2] = random.uni();
    v->src[Source::Alternate1] = alternate ? 1.0f : 0.0f;
    v->src[Source::Alternate2] = alternate ? 0.0f : 1.0f;
    v->src[Source::ReleaseVelocity] = 0;
    v->src[Source::VoiceIndex] = float (notes % 8) / 7;
    v->pitchTo = to;
    v->varyStep = int (notes % uint64_t (base[VarySteps]));
    if (! keep) for (int i = 0; i < VaryTime; ++i) v->at().vary[i].jump (base[vary (v->varyStep, i)]);

    for (int e = 0; e < numEnvs; ++e)
    {
        auto& x = v->at().env[e];
        const bool over = x.current() == Envelope::Release || ! x.active(); // must start again, whatever Legato says
        if (over || connected == (base[env (e, EnvLegatoInvert)] > 0.5f)) x.start (false);
    }
    for (int l = 0; l < numLfos; ++l)
        if (int (base[lfo (l, LfoMode)]) != LfoSettings::Free && ! (keep && connected))
        {
            const auto seed = uint32_t (notes * numLfos + uint64_t (l)) + 1;
            v->at().lfo[l].trigger (seed);
            v->end().lfo[l] = v->at().lfo[l];
            if (base[lfo (l, LfoMono)] > 0.5f && ! connected) shared[0].lfo[l].trigger (seed);
        }

    // From here on the values are those of this note, modulations included.
    prime (*v);
    const float* p = v->v.data();
    if (! keep)
        for (int o = 0; o < numOscs; ++o)
        {
            const float* q = p + osc (o, 0);
            const int memory = int (q[OscPhaseMemory]);
            if (memory == 1 && notes > 0) { v->osc[o].setPhases (lastPhases[o].data()); continue; }
            Random fixed; fixed.seed (uint64_t (o) + 7);
            v->osc[o].start (q[OscPhase] / 360, q[OscPhaseRandom], memory == 2 ? fixed : random);
        }
    // Each key takes its turns for itself: two keys in alternation do not always meet the same recording.
    auto& turn = played[size_t (key & 127)];
    v->turn = turn ? turn : uint32_t (notes);
    turn = v->turn + 1;
    for (int o = 0; o < numOscs; ++o)
    {
        v->reads[o] = oscType[o] != TypeWavetable;
        v->reader[o].released = -1;
        v->reader[o].on = base[osc (o, OscOn)] > 0.5f && v->inZone[o];
        if (v->reads[o] && v->reader[o].on && (! keep || ! connected || ! v->reader[o].sounding())) startReader (*v, o, keep);
    }
    if (! keep) v->sub.start (p[sub (SubPhase)] / 360, 0, random);
    // A recording starts again with each note, even when a voice goes from one to the next.
    float from01 = p[noise (NoiseStart)] + random.uni() * p[noise (NoiseStartRandom)];
    if (from01 > 1) from01 -= 1;
    v->noiseOn = base[noise (NoiseOn)] > 0.5f;
    if (const auto* s = noiseSlot.get(); s && v->noiseOn && (! keep || ! connected || ! v->noise.sounding())) v->noise.start (*s, from01, keep);
    const bool glide = p[PortaTime] > 0.0005f && notes > 0 && (base[PortaAlways] > 0.5f || tied);
    v->slide = note.slide;
    if (note.slide > 0) { if (! keep) v->pitchFrom = notePitch (note.from, channel); v->at().glide = 0; }
    else if (glide) { if (! keep) v->pitchFrom = from; v->at().glide = 0; }
    else { v->pitchFrom = to; v->at().glide = 1; }
    last = v;
    ++notes;
    idle = 0;
}

// Its key is up: what its channel says from now on is for another note.
void Engine::part (Voice& v) noexcept
{
    if (! v.member || v.parted) return;
    v.ownBend = channelBend[size_t (v.channel)]; v.parted = true;
}

void Engine::releaseVoice (Voice& v, float velocity) noexcept
{
    part (v);
    v.held = v.sustained = false;
    v.released = ++order;
    v.src[Source::ReleaseVelocity] = velocity;
    for (auto& e : v.at().env) e.release();
    for (auto& r : v.reader) if (r.released < 0) r.released = v.at().age;
    prime (v);
}

void Engine::noteOff (int channel, int key, float vel, bool arp) noexcept
{
    const Key gone { uint8_t (channel), uint8_t (key) };
    stackSize = int (std::remove (stack.begin(), stack.begin() + stackSize, gone) - stack.begin());
    Voice* newest = nullptr;
    if (base[Mono] > 0.5f && stackSize > 0)
        for (auto& v : voices) if (v.active && ! v.dying && (! newest || v.born > newest->born)) newest = &v;
    for (auto& v : voices)
        if (v.active && v.held && v.key == key && v.channel == channel)
        {
            if (&v == newest) { const auto back = stack[size_t (stackSize - 1)]; play ({ true, back.channel, back.key, v.velocity }, true); return; } // back to the previous key
            part (v);
            v.held = false;
            if (pedal && ! arp) v.sustained = true;
            else releaseVoice (v, vel);
        }
}

void Engine::midi (const MidiEvent& e) noexcept
{
    const int channel = e.status & 0x0F;
    if (const int kind = e.status & 0xF0; swapping && (kind == 0x80 || kind == 0x90 || (kind == 0xB0 && (e.d1 == 64 || e.d1 >= 120))))
    {
        if (numWaiting < int (waiting.size())) { waiting[size_t (numWaiting++)] = e; return; }
        // More than anyone plays in a few milliseconds: at least, no note is left hanging.
        if (kind != 0xB0) for (int i = 0; i < numWaiting; ++i) if (auto& w = waiting[size_t (i)]; (w.status & 0xF0) == 0x90 && (w.status & 0x0F) == channel && w.d1 == e.d1) w.d2 = 0;
        if (kind != 0xB0) return;
    }
    switch (e.status & 0xF0)
    {
        case 0x90:
            if (e.d2 > 0) { keys.press (channel, e.d1 & 127, float (e.d2 & 127) / 127); break; }
            [[fallthrough]];
        case 0x80: keys.release (channel, e.d1 & 127, float ((e.status & 0xF0) == 0x80 ? e.d2 & 127 : 64) / 127); break;
        case 0xA0: for (auto& v : voices) if (v.active && v.key == keys.heardAs (channel, e.d1 & 127) && v.channel == channel) v.at().pressure.goal = float (e.d2 & 127) / 127; break;
        case 0xD0:
            if (member (channel)) { channelZ[size_t (channel)] = float (e.d1 & 127) / 127; for (auto& v : voices) if (v.active && v.member && ! v.parted && v.channel == channel) v.at().pressure.goal = channelZ[size_t (channel)]; break; }
            shared[0].pressure.goal = float (e.d1 & 127) / 127; break;
        case 0xE0:
        {
            const int b = ((e.d2 & 127) << 7 | (e.d1 & 127)) - 8192;
            const float x = b < 0 ? float (b) / 8192 : float (b) / 8191;
            if (member (channel)) { channelBend[size_t (channel)] = x; for (auto& v : voices) if (v.active && v.member && ! v.parted && v.channel == channel) v.at().slideX.goal = 0.5f + 0.5f * x; break; }
            bend = x;
            shared[0].bend.goal = 0.5f + 0.5f * bend;
            break;
        }
        case 0xB0:
            switch (e.d1)
            {
                case 1: shared[0].wheel.goal = float (e.d2 & 127) / 127; break;
                case 74: // the vertical axis
                    if (! member (channel)) break;
                    channelY[size_t (channel)] = float (e.d2 & 127) / 127;
                    for (auto& v : voices) if (v.active && v.member && ! v.parted && v.channel == channel) v.at().slideY.goal = channelY[size_t (channel)];
                    break;
                case 98: case 99: registered[size_t (channel)] = 0x3FFF; break;
                case 101: registered[size_t (channel)] = uint16_t ((registered[size_t (channel)] & 0x7F) | (e.d2 & 127) << 7); break;
                case 100: registered[size_t (channel)] = uint16_t ((registered[size_t (channel)] & 0x3F80) | (e.d2 & 127)); break;
                case 6: // how many channels an MPE controller uses
                    if (registered[size_t (channel)] != 6 || (channel != 0 && channel != 15)) break;
                    zonesGiven = true;
                    (channel == 0 ? lowerZone : upperZone) = std::min (15, int (e.d2 & 127));
                    if (int& other = channel == 0 ? upperZone : lowerZone; lowerZone + upperZone > 14) other = std::max (0, 14 - (channel == 0 ? lowerZone : upperZone));
                    for (int c = 0; c < 16; ++c) clearChannel (c);
                    announced.store (lowerZone + upperZone > 0 ? 1 : 0, std::memory_order_relaxed);
                    break;
                case 64:
                    keys.pedal (e.d2 >= 64); // what the arpeggiator plays is not held, its keys are
                    pedal = e.d2 >= 64;
                    if (! pedal) for (auto& v : voices) if (v.active && v.sustained) releaseVoice (v, 0.5f);
                    break;
                case 120: keys.silence(); drain (e.offset); for (auto& v : voices) { v.dying = v.active; v.held = v.sustained = false; } stackSize = 0; break;
                case 121: // reset all controllers
                    if (member (channel))
                    {
                        clearChannel (channel);
                        for (auto& v : voices) if (v.active && v.member && ! v.parted && v.channel == channel) { v.at().pressure.goal = 0; v.at().slideX.goal = v.at().slideY.goal = 0.5f; }
                        break;
                    }
                    shared[0].wheel.goal = shared[0].pressure.goal = 0; shared[0].bend.goal = 0.5f; bend = 0;
                    pedal = false; keys.pedal (false);
                    for (auto& v : voices) if (v.active) { v.at().pressure.goal = 0; if (v.sustained) releaseVoice (v, 0.5f); }
                    break;
                case 123: keys.silence(); drain (e.offset); for (auto& v : voices) if (v.active && (v.held || v.sustained)) releaseVoice (v, 0.5f); stackSize = 0; break;
                default: break;
            }
            break;
        default: break;
    }
}

void Engine::drain (int offset) noexcept
{
    for (int i = 0; i < keys.numNotes(); ++i)
        if (const auto& n = keys.notes()[i]; n.on) noteOn (n); else noteOff (n.channel, n.key, n.velocity, n.arp);
    for (int i = 0; i < keys.numSent() && numOut < int (outEvents.size()); ++i)
    {
        const auto& n = keys.sent()[i];
        outEvents[size_t (numOut++)] = { offset, uint8_t ((n.on ? 0x90 : 0x80) | n.channel), n.key, uint8_t (clamp (int (std::lround (n.velocity * 127)), n.on ? 1 : 0, 127)) };
    }
    keys.clear();
}

// How far a value held by hand goes in n samples: the same for every voice, so kept.
float Engine::follow (int n) noexcept
{
    if (n != followLength || rate != followRate) { followLength = n; followRate = rate; followed = 1 - same::exp (-float (n) / float (rate * 0.003)); }
    return followed;
}

void Engine::moveOn (Voice& v, Motion& m, int n, int ahead) noexcept
{
    const float* p = v.v.data();
    const float slower = p[vary (v.varyStep, VaryTime)], times = slower == 0 ? 1.0f : semitones (24 * slower);
    for (int e = 0; e < numEnvs; ++e)
    {
        auto& x = m.env[e];
        const bool waits = x.current() == Envelope::Idle || (x.current() == Envelope::Sustain && x.value() == p[env (e, EnvSustain)]);
        if (! waits) x.advance (envSettings (e, p, times), n, rate);
    }
    for (int l = 0; l < numLfos; ++l)
        if ((plan->lfosUsed >> l & 1) && ! sharedLfo (l)) advanceLfo (m.lfo[l], l, p, n, ahead);
    const float k = follow (n);
    m.age += n / rate;
    m.pressure.move (k); m.slideX.move (k); m.slideY.move (k);
    if (v.still > 2) return;
    for (int i = 0; i < VaryTime; ++i) { m.vary[i].goal = p[vary (v.varyStep, i)]; m.vary[i].move (k); }
    for (int f = 0; f < numFilters; ++f) { m.filterOn[f].goal = p[filter (f, FltOn)]; m.filterOn[f].move (k); }
    for (int s = 0; s < numSources; ++s) { m.toFilters[s].goal = p[sourceRoute (s)] < 0.5f ? 1.0f : 0.0f; m.toFilters[s].move (k); }
    m.series.goal = p[FilterSeries]; m.series.move (k);
    if (m.glide < 1)
    {
        double t = v.slide > 0 ? double (v.slide) : double (p[PortaTime]);
        if (p[PortaScaled] > 0.5f && v.slide <= 0) t *= std::max (0.02, std::fabs (double (v.pitchTo - v.pitchFrom)) / 12);
        m.glide = std::min (1.0, m.glide + n / (rate * std::max (t, 0.0005)));
    }
    if (v.dying) m.fade = std::max (0.0f, m.fade - float (n / (rate * 0.004)));
}
void Engine::moveOn (Shared& m, int n, int ahead) noexcept
{
    for (int l = 0; l < numLfos; ++l)
        if (plan->lfosUsed >> l & 1) advanceLfo (m.lfo[l], l, real.data(), n, ahead);
    const float k = idle > 0 ? 1.0f : follow (n);
    for (auto* g : { &m.wheel, &m.pressure, &m.bend }) g->move (k);
    for (int i = 0; i <= kNumExpressions; ++i) { m.expression[i].goal = keys.expression (i); m.expression[i].move (k); }
    if (m.turning) place (m, k);
}

void Engine::place (Shared& m, float k) noexcept
{
    m.turning = false;
    const auto turn = [&] (Glide& g, bool on) { g.goal = on ? 1.0f : 0.0f; if (k >= 1) g.jump (g.goal); else g.move (k); m.turning |= ! g.still(); };
    for (int s = 0; s < numStrips; ++s)
    {
        for (int d = 0; d < numMixes; ++d) turn (m.place[s][d], int (base[strip (s, StripOut)]) == d);
        turn (m.open[s], base[strip (s, StripMute)] < 0.5f);
    }
    for (int d = 0; d < numMixes; ++d) turn (m.mixOpen[d], base[mixStrip (d, MixMute)] < 0.5f);
    // Each bus may feed the other, but not both at once: then the second one goes to the main mix. The way that
    // closes does so before the other one opens.
    const bool one = int (base[busOut (0)]) == BusToOther, two = int (base[busOut (1)]) == BusToOther && ! one;
    const auto free = [] (const Glide& g) { return g.value == 0 && g.goal == 0; };
    turn (m.busPlace[1][BusToOther], two && free (m.busPlace[0][BusToOther]));
    turn (m.busPlace[0][BusToOther], one && free (m.busPlace[1][BusToOther]));
    m.turning |= m.busPlace[0][BusToOther].value != float (one) || m.busPlace[1][BusToOther].value != float (two);
    for (int b = 0; b < 2; ++b)
        for (int d : { int (BusToMain), int (BusToMainEffects), int (BusToDirect) })
            turn (m.busPlace[b][d], int (base[busOut (b)]) == d || (d == BusToMain && b == 1 && one && int (base[busOut (1)]) == BusToOther));
}

void Engine::stepVoice (Voice& v, int n) noexcept
{
    float* p = v.v.data();
    if (v.stale) { v.v = base; v.stale = false; v.still = 0; applyRoutes (plan->voice, v.src.data(), p, v.each); }
    uint32_t sounding = 0;
    bool closing = false;
    for (int o = 0; o < numOscs; ++o) { sounding |= uint32_t (v.sounds (o)) << o; closing |= v.closing (o); }
    sounding |= uint32_t (v.sub.sounding()) << SourceSub | uint32_t (v.noise.sounding()) << SourceNoise;
    const float own = ! v.member ? 0 : v.parted ? v.ownBend : channelBend[size_t (v.channel)];
    const bool calm = tablesStill && ! closing && ! (plan->touched & ModPlan::Other) && sounding == v.sounding && bend == v.bend && own == v.ownBend && ! v.fresh && ! v.dying && (v.still > 2 || v.at().settled());
    v.still = calm ? std::min (v.still + 1, 4) : 0;
    v.sounding = sounding; v.bend = bend; v.ownBend = own;

    v.end().follow (v.at(), plan->lfosUsed);
    moveOn (v, v.end(), n, n);
    setFixedSources (v, v.still > 2);
    v.src[Source::PolyPressure] = v.src[Source::MpeZ] = v.end().pressure.value; v.src[Source::MpeX] = v.end().slideX.value; v.src[Source::MpeY] = v.end().slideY.value;
    for (int e = 0; e < numEnvs; ++e) v.src[size_t (Source::Env1 + e)] = v.end().env[e].value();
    for (int l = 0; l < numLfos; ++l)
        if (plan->lfosUsed >> l & 1)
        {
            const auto& o = sharedLfo (l) ? shared[1].lfo[l] : v.end().lfo[l];
            v.src[size_t (Source::Lfo1 + l)] = o.out; v.src[size_t (Source::LfoY1 + l)] = o.outY;
        }
    applyRoutes (plan->voice, v.src.data(), p, v.each);

    const float bendRange = bend >= 0 ? p[BendUp] : p[BendDown];
    const float glided = v.end().glide >= 1 ? v.pitchTo : lerp (v.pitchFrom, v.pitchTo, Envelope::shape (float (v.end().glide), p[PortaCurve]));
    if (v.still <= 2) v.pitch = glided + bend * bendRange + own * p[MpeBend] + p[MainTuning] + (retuned ? 0 : a4Shift) + v.end().vary[VaryTune].value * 0.01f;
    v.glided = glided;
    v.bent = bend * bendRange + own * p[MpeBend];
    const float pitch = v.pitch;

    for (int o = 0; o < numOscs; ++o)
    {
        if (v.reads[o]) { stepReader (v, o, pitch, n); continue; }
        if (v.still > 2 && ! (plan->touched >> o & 1) && (! (sounding >> o & 1) || v.osc[o].steady())) { v.osc[o].hold(); continue; }
        const float* q = p + osc (o, 0);
        const Wavetable* t = tableSlots[size_t (o)].get();
        const bool on = q[OscOn] > 0.5f && v.inZone[o];
        if (! t || (! on && ! v.osc[o].sounding())) { v.osc[o].rest(); continue; }
        const UnisonSettings u { int (q[OscUnison]), q[OscDetune], q[OscDetuneRange], q[OscBlend], q[OscWidth], Detune (int (q[OscDetuneLaw])), Stack (int (q[OscStack])) };
        if (! (u == v.unison[o])) { v.unison[o] = u; v.layout[o] = layoutUnison (u); }
        OscTargets to;
        to.on = on;
        const int kind = int (q[OscTuning]);
        const float interval = kind == 0 ? q[OscOctave] * 12 + q[OscSemi] : kind == 3 ? stepsPitch (v, q[OscOctave], q[OscSemi]) : 12 * same::log2 (kind == 1 ? q[OscHarmonic] : q[OscRatioUp] / q[OscRatioDown]);
        const float note = (q[OscKeyTrack] > 0.5f ? pitch : 60.0f) + interval + q[OscFine] * 0.01f + q[OscCoarse];
        if (note != v.note[o]) { v.note[o] = note; v.frequency[o] = 440 * semitones (note - 69); }
        to.frequency = v.frequency[o];
        const float g = q[OscLevel] * q[OscLevel] * smoothstep (tableFade[o]);
        const float pan = clamp (q[OscPan] + v.end().vary[VaryPan].value, -1.0f, 1.0f);
        to.left = g * std::min (1.0f, 1 - pan); to.right = g * std::min (1.0f, 1 + pan);
        to.position = q[OscPosition] * float (t->frames() - 1);
        to.positionSpread = q[OscPosSpread] * float (t->frames() - 1);
        to.smooth = q[OscSmooth] > 0.5f;
        for (int w = 0; w < 2; ++w) { to.warp.mode[w] = int (q[warp (w, WarpKind)]); if (WarpMode::isSpectral (to.warp.mode[w])) to.warp.mode[w] = WarpMode::Off; to.warp.amount[w] = q[warp (w, WarpAmount)]; to.warp.var[w] = q[warp (w, WarpVar)]; }
        to.warp.spread = q[OscWarpSpread];
        v.osc[o].step (*t, v.layout[o], to, n * oversampling);
    }
    const auto gains = [&] (float level, float pan, float& left, float& right)
    {
        const float g = level * level, x = clamp (pan + v.end().vary[VaryPan].value, -1.0f, 1.0f);
        left = g * std::min (1.0f, 1 - x); right = g * std::min (1.0f, 1 + x);
    };
    if (const float* q = p + subBase; q[SubOn] > 0.5f || v.sub.sounding())
    {
        OscTargets to;
        to.on = q[SubOn] > 0.5f;
        to.frequency = 440 * semitones (pitch + q[SubOctave] * 12 + q[SubCoarse] - 69);
        gains (q[SubLevel], q[SubPan], to.left, to.right);
        to.position = q[SubShape];
        v.sub.step (*subTable, v.one, to, n * oversampling);
    }
    else v.sub.rest();
    if (const bool on = p[noise (NoiseOn)] > 0.5f; on != v.noiseOn)
    {
        v.noiseOn = on;
        if (const auto* s = noiseSlot.get(); s && on && ! v.noise.sounding()) v.noise.start (*s, p[noise (NoiseStart)], true);
    }
    if (const auto* s = noiseSlot.get(); s && v.noise.sounding())
    {
        const float* q = p + noiseBase;
        SampleTargets to;
        to.on = q[NoiseOn] > 0.5f; to.loop = q[NoiseLoop] > 0.5f;
        to.speed = double (semitones ((q[NoiseKeyTrack] > 0.5f ? pitch - 60 : 0.0f) + q[NoiseCoarse] + q[NoiseFine] * 0.01f));
        gains (q[NoiseLevel], q[NoisePan], to.left, to.right);
        const float g = smoothstep (tableFade[numOscs]);
        to.left *= g; to.right *= g;
        v.noise.step (*s, to, n * oversampling);
    }

    for (int f = 0; f < numFilters; ++f)
    {
        const bool runs = v.at().filterOn[f].value > 0 || v.end().filterOn[f].value > 0;
        if (runs && ! v.filterRuns[f]) v.filter[f].start();
        v.filterRuns[f] = runs;
        if (! runs) continue;
        const float* q = p + filter (f, 0);
        FilterSettings s;
        s.type = int (q[FltType]);
        const float higher = (pitch - 60) * q[FltKey] + v.end().vary[VaryCutoff].value;
        s.cutoff = clamp (q[FltCutoff] * (higher == 0 ? 1.0f : semitones (higher)), 5.0f, 24000.0f);
        s.resonance = q[FltRes]; s.drive = q[FltDrive]; s.clean = q[FltClean] > 0.5f; s.var = q[FltVar];
        s.y = q[FltY];
        if (const auto* d = drawnSlot.get()) s.drawn = (*d)[size_t (f)].get();
        s.mix = q[FltMix]; s.level = q[FltLevel]; s.spread = q[FltSpread] * 0.5f;
        v.filter[f].step (s, n * oversampling);
        if (&v == last) shownCutoffs[size_t (f)].store (s.cutoff, std::memory_order_relaxed);
    }
    if (v.still <= 3) routeVoice (v, n * oversampling);

    const float gain = v.src[Source::Env1] * p[Amp] * smoothstep (v.end().fade);
    v.dgain = (gain - v.gain) / float (n * oversampling);
}

void Engine::showGrains() noexcept
{
    float at[mostShown];
    for (int o = 0; o < numOscs; ++o)
    {
        int count = 0;
        if (const auto* what = recordingSlots[size_t (o)].get(); oscType[o] == TypeGranular && what && what->sample)
            for (auto& v : voices) if (v.active) count += v.reader[o].grains.show (*what->sample, *grains[size_t (o)], at + count, mostShown - count);
        for (int i = 0; i < count; ++i) shownGrain[size_t (o)][size_t (i)].store (at[i], std::memory_order_relaxed);
        grainsShown[size_t (o)].store (count, std::memory_order_relaxed);
    }
}
int Engine::shownGrains (int o, float* places, int most) const noexcept
{
    const int n = std::min (most, grainsShown[size_t (o)].load (std::memory_order_relaxed));
    for (int i = 0; i < n; ++i) places[i] = shownGrain[size_t (o)][size_t (i)].load (std::memory_order_relaxed);
    return n;
}
void Engine::restReader (Voice& v, int o) noexcept { v.reader[o].rest (grains[size_t (o)].get(), spectra[size_t (o)].get()); }

// The recordings that a note plays: one, one of its slices, or the zones of an instrument.
void Engine::startReader (Voice& v, int o, bool keep) noexcept
{
    auto& r = v.reader[o];
    const auto* what = recordingSlots[size_t (o)].get();
    const float* q = v.v.data() + osc (o, 0);
    r.released = -1;
    for (auto& l : r.layers) if (l.sample) l.leaving = true;
    if (! what) return;
    const auto add = [&] (const Sample& s, const Zone* zone, float from, float to, float level)
    {
        Reader::Layer* free = nullptr;
        for (auto& l : r.layers) if (! l.sample) { free = &l; break; }
        if (! free) for (auto& l : r.layers) if (l.leaving) { free = &l; break; }
        if (! free) return;
        auto& l = *free;
        l.sample = &s; l.zone = zone; l.from = from; l.to = to; l.level = level; l.born = v.at().age; l.leaving = false; l.waits = true;
        l.osc.start (0, q[RecRandom], random, keep);
    };
    if (oscType[o] != TypeMultisample)
    {
        if (! what->sample) return;
        float from = 0, to = 1;
        if (const int slicing = int (q[RecSlicing]); slicing != SliceOff && ! what->slices.empty())
        {
            const int count = int (what->slices.size()), i = slicing == SliceKeys ? v.key - int (q[RecSliceKey]) : std::min (count - 1, int (q[RecSlice] * float (count)));
            if (i < 0 || i >= count) return;    // no slice on this key
            from = what->slices[size_t (i)];
            if (q[RecSliceToEnd] < 0.5f && i + 1 < count) to = what->slices[size_t (i + 1)];
        }
        r.from = from; r.to = to;
        const float spread = q[RecRandom];
        if (oscType[o] == TypeGranular) r.grains.start (0, spread, random, keep);
        else if (oscType[o] == TypeSpectral) r.spectral.start (spread * random.uni(), keep);
        else add (*what->sample, nullptr, from, to, 1);
        return;
    }
    if (! what->instrument) return;
    const Zone* found[Instrument::layers];
    const int velocity = clamp (int (std::lround (v.velocity * 127)), 1, 127), key = clamp (int (std::lround (float (v.key) + q[SetTimbre])), 0, 127);
    const int n = what->instrument->find (key, velocity, random.uni(), v.turn, found);
    for (int i = 0; i < n; ++i)
    {
        const float track = found[i]->velocity * q[SetVelocity], loud = track >= 0 ? v.velocity : 1 - v.velocity;
        add (*found[i]->sample, found[i], found[i]->start, std::max (found[i]->start, found[i]->end), found[i]->gain * lerp (1.0f, loud * loud, std::fabs (track)));
    }
    if (n > 0) shownZones[size_t (o)].store (int (found[0] - what->instrument->zones.data()), std::memory_order_relaxed);
}

void Engine::stepReader (Voice& v, int o, float pitch, int n) noexcept
{
    auto& r = v.reader[o];
    const float* q = v.v.data() + osc (o, 0);
    const bool on = q[OscOn] > 0.5f && v.inZone[o];
    if (on != r.on) { r.on = on; if (on && ! r.sounding()) startReader (v, o, true); }
    if (! r.sounding()) return;
    const UnisonSettings u { int (q[OscUnison]), q[OscDetune], q[OscDetuneRange], q[OscBlend], q[OscWidth], Detune (int (q[OscDetuneLaw])), Stack (int (q[OscStack])) };
    if (! (u == v.unison[o])) { v.unison[o] = u; v.layout[o] = layoutUnison (u); }
    const int kind = int (q[OscTuning]);
    const float interval = (kind == 0 ? q[OscOctave] * 12 + q[OscSemi] : kind == 3 ? stepsPitch (v, q[OscOctave], q[OscSemi]) : 12 * same::log2 (kind == 1 ? q[OscHarmonic] : q[OscRatioUp] / q[OscRatioDown])) + q[OscFine] * 0.01f + q[OscCoarse];
    const bool tracks = q[OscKeyTrack] > 0.5f, slices = oscType[o] != TypeMultisample && int (q[RecSlicing]) == SliceKeys;
    const float g = q[OscLevel] * q[OscLevel] * smoothstep (tableFade[o]), pan = q[OscPan] + v.end().vary[VaryPan].value;
    const double age = v.end().age;
    RecordingTargets to;
    for (int w = 0; w < 2; ++w) { to.warp.mode[w] = int (q[warp (w, WarpKind)]); to.warp.amount[w] = q[warp (w, WarpAmount)]; to.warp.var[w] = q[warp (w, WarpVar)]; }
    to.warp.spread = q[OscWarpSpread];
    const float played = tracks ? pitch : 60 + (q[RecBend] > 0.5f ? v.bent : 0.0f); // without the keys, the wheel may still act
    to.frequency = 440 * semitones (played + interval - 69);
    float place = -1;
    if (oscType[o] >= TypeGranular)
    {
        const auto* what = recordingSlots[size_t (o)].get();
        if (! what || ! what->sample) { restReader (v, o); return; }
        const float root = q[RecRoot], length = r.to - r.from, left = std::min (1.0f, 1 - clamp (pan, -1.0f, 1.0f)), right = std::min (1.0f, 1 + clamp (pan, -1.0f, 1.0f));
        const float note = (slices ? root : played) + interval;
        ReadingHead::Bounds b { r.from + q[RecStart] * length, r.from + q[RecEnd] * length, r.from + q[RecLoopStart] * length, r.from + q[RecLoopEnd] * length, int (q[RecMode]), q[RecLeave] > 0.5f && r.released >= 0 };
        if (oscType[o] == TypeGranular)
        {
            GrainTargets t;
            t.scan = double (q[RecSpeed]); t.speed = double (semitones (note - root)); t.frequency = to.frequency; t.bounds = b; t.position = q[GrnPosition];
            t.density = q[GrnDensity]; t.length = q[GrnLength] * (q[GrnTrack] > 0.5f ? semitones (60 - note) : 1.0f);
            t.backwards = q[GrnBackwards]; t.window = int (q[GrnWindow]); t.amount = q[GrnShape];
            t.randomPosition = q[GrnRandPosition]; t.randomLength = q[GrnRandLength]; t.randomPitch = q[GrnRandPitch]; t.randomPan = q[GrnRandPan]; t.randomWarp = q[GrnRandWarp];
            t.warp = to.warp; t.left = g * left; t.right = g * right; t.on = on;
            r.grains.step (*what->sample, v.layout[o], t, *grains[size_t (o)], random, n * oversampling);
            place = r.grains.shownPlace (*what->sample);
        }
        else
        {
            SpectralTargets t;
            t.scan = double (q[RecSpeed]); t.speed = double (semitones (note - root)); t.bounds = b;
            t.low = std::min (q[SpecLow], q[SpecHigh]); t.high = std::max (q[SpecLow], q[SpecHigh]); t.hits = q[SpecHits];
            t.timbre = semitones (q[SpecFormant] - (q[SpecKeep] > 0.5f ? note - root : 0.0f)); t.root = 440 * semitones (root - 69);
            t.warp = to.warp;
            t.left = g * left; t.right = g * right; t.on = on;
            r.spectral.step (*what->sample, what->spectrum.get(), v.layout[o], t, *spectra[size_t (o)], random, n * oversampling);
            place = r.spectral.shownPlace (*what->sample);
        }
        if (&v == last) shownPlaces[size_t (o)].store (place, std::memory_order_relaxed);
        return;
    }
    for (auto& l : r.layers)
    {
        if (! l.sample) continue;
        if (! l.waits && ! l.osc.sounding()) { l.sample = nullptr; continue; } // it came to its end
        const auto* z = l.zone;
        float gain = l.level, side = pan;
        to.on = on && ! l.leaving;
        if (! z)
        {
            // A key that plays a slice plays it as it was recorded.
            const float root = q[RecRoot], length = l.to - l.from;
            to.speed = double (semitones ((slices ? root : played) + interval - root));
            to.start = l.from + q[RecStart] * length; to.end = l.from + q[RecEnd] * length;
            to.loopStart = l.from + q[RecLoopStart] * length; to.loopEnd = l.from + q[RecLoopEnd] * length;
            to.fade = q[RecFade]; to.mode = int (q[RecMode]); to.leave = q[RecLeave] > 0.5f && r.released >= 0;
        }
        else
        {
            const ZoneEnvelope own { q[SetDelay], q[SetAttack], q[SetHold], q[SetDecay], q[SetSustain], q[SetRelease] };
            const auto& env = q[SetOwnEnv] > 0.5f ? own : z->env;
            const double t = age - l.born, up = r.released < 0 || z->loop == Zone::OneShot ? -1.0 : std::max (0.0, r.released - l.born);
            if (l.waits && t < double (env.delay)) { if (up >= 0) l.sample = nullptr; continue; }
            gain *= env.at (t, up);
            if (up >= 0 && t - up >= double (std::max (0.001f, env.release))) to.on = false;
            side += z->pan;
            // The zone says how much the keys matter; the settings and the wheel act in full.
            const float keys = tracks ? v.glided : 60.0f;
            to.speed = double (semitones (clamp ((keys - z->root) * z->track + z->tune + interval + played - keys, -240.0f, 240.0f)));
            to.start = l.from; to.end = l.to; to.loopStart = z->loopStart; to.loopEnd = z->loopEnd; to.fade = 0;
            to.mode = z->loops() ? int (ReadMode::Forward) : int (ReadMode::OneShot);
            to.leave = z->loop == Zone::Sustain && up >= 0;
        }
        to.speed *= double (q[RecSpeed]);
        side = clamp (side, -1.0f, 1.0f);
        to.left = g * gain * std::min (1.0f, 1 - side); to.right = g * gain * std::min (1.0f, 1 + side);
        l.osc.step (*l.sample, v.layout[o], to, n * oversampling);
        l.waits = false;
        if (! l.osc.sounding()) { l.sample = nullptr; continue; }
        if (! l.leaving) place = l.osc.shownPlace (*l.sample);
    }
    if (&v == last) shownPlaces[size_t (o)].store (place, std::memory_order_relaxed);
}

void Engine::routeVoice (Voice& v, int n) noexcept
{
    const float* p = v.v.data();
    const float k = 1 / float (n), on[] = { v.end().filterOn[0].value, v.end().filterOn[1].value };
    const auto& g = shared[1];
    // What goes to each mix: `rest` where its output leads, and what is sent to the buses besides.
    const auto lead = [&] (int s, float rest, bool snap)
    {
        const float* q = p + strip (s, 0);
        const float open = g.open[s].value, bus[] = { 0, q[StripBus1] * q[StripBus1], q[StripBus2] * q[StripBus2], q[StripDirect] * q[StripDirect] }, amount = q[StripAmount] * q[StripAmount];
        v.goes[s] = 0;
        for (int d = 0; d < numMixes; ++d)
        {
            auto& r = v.to[s][d];
            r.to ((rest * amount * g.place[s][d].value + bus[d]) * open, k, snap);
            if (r.v != 0 || r.d != 0) v.goes[s] |= 1u << d;
        }
        v.mixes |= v.goes[s];
    };
    v.mixes = 0;
    for (int o = 0; o < numSources; ++o)
    {
        // Silent and off: straight to where it should be, for when it comes back.
        const bool rests = o < numOscs ? ! v.sounds (o) : o == SourceSub ? ! v.sub.sounding() : ! v.noise.sounding();
        if (rests) { for (auto& r : v.send[o]) r = {}; for (auto& r : v.to[o]) r = {}; v.goes[o] = 0; v.away[o] = true; continue; }
        const bool snap = v.fresh || v.away[o] || v.still == 3;
        v.away[o] = false;
        // Balance: both filters in full in the middle. What no filter takes goes around them.
        const float b = p[sourceBalance (o)], in = v.end().toFilters[o].value;
        // In series, a first filter that is off lets the sound through to the second.
        const float one = std::min (1.0f, 2 - 2 * b), two = std::min (1.0f, 2 * b);
        const float a[] = { in * on[0] * one, in * on[1] * std::min (1.0f, two + (1 - on[0]) * one * v.end().series.value) };
        for (int f = 0; f < numFilters; ++f) v.send[o][f].to (a[f] * g.open[o].value, k, snap);
        lead (o, 1 - std::max (a[0], a[1]), snap);
    }
    const bool snap = v.fresh || v.still == 3;
    const float series = v.end().series.value * on[1];
    v.series.to (series * g.open[numSources].value, k, snap);
    for (int f = 0; f < numFilters; ++f)
    {
        const float pan = p[filterPan (f)];
        v.out[f][0].to (on[f] * std::min (1.0f, 1 - pan), k, snap); v.out[f][1].to (on[f] * std::min (1.0f, 1 + pan), k, snap);
        lead (numSources + f, f == 0 ? 1 - series : 1, snap);
    }
    v.fresh = false;
    arrange (v);
}

bool Engine::needsFastSteps() const noexcept
{
    // Audio sources and fast LFOs are followed sample by sample.
    if (plan->audioRate) return true;
    for (int l = 0; l < numLfos; ++l)
    {
        if (! (plan->lfosUsed >> l & 1)) continue;
        const auto fast = [&] (const float* values) { return lfoSettings (l, values).cyclesPerSample * rate > 100; };
        if (sharedLfo (l)) { if (fast (real.data())) return true; }
        else for (auto& v : voices) if (v.active && fast (v.v.data())) return true;
    }
    return false;
}

void Engine::beginStep() noexcept
{
    int count = 0;
    bool sounding = false;
    for (auto& v : voices) { count += v.active && ! v.dying; sounding |= v.active; }
    // Nothing to hear any more, filters included: only the shared LFOs move on.
    const bool wasQuiet = quiet;
    quiet = ! sounding && idle >= int64_t (rate * 0.05) && racks.silent();
    const int n = ! quiet && needsFastSteps() ? 1 : int (kTick - time % kTick);

    // Steps may be one sample long: what is shared out in turn follows the clock, not the steps.
    const bool turn = time / kTick != lastTurn; lastTurn = time / kTick;
    if (turn) spectralTurn.next();
    for (auto& s : spectra) s->beginStep (turn);
    for (auto& g : grains) g->beginStep();
    if (int (time & 511) < n) showGrains();
    drive();
    smoothParams (quiet ? int (rate) : n);
    // A table is replaced in silence: down in 5 ms, swap, then up.
    for (int o = 0; o < numFades; ++o)
    {
        const bool table = o < numOscs;
        bool other = ! swapping && (table ? tableSlots[size_t (o)].changed() || recordingSlots[size_t (o)].changed() || int (base[osc (o, OscType)]) != oscType[o] : noiseSlot.changed()) && ! asked(); // in this order: what belongs to the next sound comes after its announcement
        for (int w = 0; w < 2 && table && ! swapping; ++w) // so is a drawn curve, when it is heard
            if (remapSlots[size_t (o * 2 + w)].changed())
            {
                bool used = false;
                for (auto& v : voices) used |= v.active && v.sounds (o) && WarpMode::isRemap (v.warpMode (o, w));
                if (used) other = true; else adoptCurves (o * 2 + w);
            }
        const float slope = float (1 / (rate * 0.005));
        auto& f = tableFade[o];
        tableFadeAt[o] = f; tableFadeSlope[o] = other ? -slope : slope;
        f = clamp (f + tableFadeSlope[o] * float (n), 0.0f, 1.0f);
        if (tableFadeSlope[o] < 0 && (f == 0 || idle > 0))
        {
            if (table)
            {
                tableSlots[size_t (o)].adopt(); adoptCurves (o * 2); adoptCurves (o * 2 + 1);
                const int type = int (base[osc (o, OscType)]);
                const bool turned = type != oscType[o];
                const auto id = [&] { const auto* h = recordingSlots[size_t (o)].get(); return h ? h->id : 0; };
                const uint32_t was = id();
                recordingSlots[size_t (o)].adopt(); oscType[o] = type;
                const bool other2 = id() != was; // the same one, analysed meanwhile: its notes go on
                if (turned || other2)
                    for (auto& v : voices)
                    {
                        const bool playing = v.active && v.reader[o].on;
                        restReader (v, o);
                        if (turned) { v.osc[o].rest(); if (type == TypeWavetable) v.osc[o].start (0, 0, random); }
                        v.reads[o] = type != TypeWavetable; v.still = 0;
                        if (playing && v.reads[o] && v.reader[o].released < 0) startReader (v, o, true); // the notes that are held hear the new one
                    }
            }
            else if (const auto* s = noiseSlot.adopt()) for (auto& v : voices) if (v.active && v.noise.sounding()) { v.noise.rest(); v.noise.start (*s, 0, true); }
            tableFadeAt[o] = f; tableFadeSlope[o] = 0;
        }
    }
    if (! swapping && drawnSlot.changed() && ! asked()) { drawnSlot.adopt(); for (auto& v : voices) v.still = 0; }
    tablesStill = true;
    for (int o = 0; o < numFades; ++o) tablesStill &= tableFadeAt[o] >= 1 && tableFade[o] >= 1;
    shared[1] = shared[0];
    const bool turning = shared[1].turning;
    moveOn (shared[1], n, n);
    if (turning) for (auto& v : voices) v.still = 0;
    globalSources[Source::ActiveVoices] = std::min (1.0f, float (count) / std::max (1.0f, base[Polyphony]));
    globalSources[Source::ModWheel] = shared[1].wheel.value;
    globalSources[Source::ChannelPressure] = shared[1].pressure.value;
    globalSources[Source::PitchBend] = shared[1].bend.value;
    for (int i = 0; i <= kNumExpressions; ++i) globalSources[size_t (Source::ArpExpression + i)] = shared[1].expression[i].value;

    for (auto& v : voices) if (v.active) stepVoice (v, n);

    if (last && last->active)
        for (int s = 1; s < Source::Count; ++s)
            if (sourceInfo (s).perVoice) globalSources[size_t (s)] = last->src[size_t (s)];
    for (int l = 0; l < numLfos; ++l)
        if ((plan->lfosUsed >> l & 1) && sharedLfo (l)) { globalSources[size_t (Source::Lfo1 + l)] = shared[1].lfo[l].out; globalSources[size_t (Source::LfoY1 + l)] = shared[1].lfo[l].outY; } // even without a voice
    applyRoutes (plan->global, globalSources.data(), real.data(), last ? last->each : 0);
    if (quiet) { if (! wasQuiet) racks.sleep(); racks.rest(); }
    else racks.step (real.data() + fxBase, n, { transport.bpm, transport.ppq + n * transport.bpm / (60 * rate), transport.playing, uint32_t (notes) });
    if (quiet) volume = real[MasterVolume];
    volumeStep = (real[MasterVolume] - volume) / float (n);
    const bool snap = quiet || std::exchange (startMix, false);
    if (quiet && shared[1].turning) place (shared[1], 1);
    for (int m = 0; m < numMixes; ++m)
    {
        const float* q = real.data() + mixStrip (m, 0);
        const float g = q[MixLevel] * shared[1].mixOpen[m].value;
        stripGain[m][0].to (g * std::min (1.0f, 1 - q[MixPan]), n, snap); stripGain[m][1].to (g * std::min (1.0f, 1 + q[MixPan]), n, snap);
    }
    for (int b = 0; b < 2; ++b) for (int d = 0; d < busPlaces; ++d) busTo[b][d].to (shared[1].busPlace[b][d].value, n, snap);
    stepLength = stepLeft = n;
}

void Engine::endStep() noexcept
{
    shared[0] = shared[1];
    for (auto& v : voices)
        if (v.active)
        {
            v.now ^= 1;
            if (! v.at().env[0].active() || v.at().fade <= 0) { v.active = v.held = v.sustained = false; for (int o = 0; o < numOscs; ++o) restReader (v, o); }
        }
}

void Engine::cutStep() noexcept
{
    const int done = stepLength - stepLeft;
    for (auto& v : voices) v.still = 0;
    for (auto& v : voices) if (v.active) moveOn (v, v.at(), done, 0);
    moveOn (shared[0], done, 0);
    for (int o = 0; o < numFades; ++o) tableFade[o] = clamp (tableFadeAt[o] + tableFadeSlope[o] * float (done), 0.0f, 1.0f);
    for (int m = 0; m < numMoved; ++m)
    {
        const size_t i = size_t (moved[size_t (m)]);
        norm[i] = normAt[i]; mid[i] = midAt[i];
        if (! isMoving[i]) { isMoving[i] = true; moving[size_t (numMoving++)] = int (i); }
    }
    smoothParams (done);
    stepLeft = 0;
}

// A part of the voice comes after those it listens to. When two of them listen to each other there
// is no such order: they are computed sample by sample, with one sample of delay.
void Engine::arrange (Voice& v) noexcept
{
    uint32_t needs[numNodes] {};
    v.heard = plan->audioRate ? (1u << numNodes) - 1 : 0;
    for (int o = 0; o < numOscs; ++o)
        for (int w = 0; w < 2 && v.sounds (o); ++w)
            if (const int from = WarpMode::source (v.warpMode (o, w)); from >= 0 && from != o) { needs[o] |= 1u << from; v.heard |= 1u << from; }
    v.loops = false;
    if (v.heard == 0) { for (int i = 0; i < numNodes; ++i) v.order[i] = i; return; }
    for (int f = 0; f < numFilters; ++f)
        for (int s = 0; s < numSources; ++s)
            if (v.send[s][f].v != 0 || v.send[s][f].d != 0) needs[NodeFilter1 + f] |= 1u << s;
    if (v.series.v != 0 || v.series.d != 0) needs[NodeFilter2] |= 1u << NodeFilter1;
    uint32_t done = 0;
    for (int i = 0; i < numNodes; ++i)
    {
        int next = -1;
        for (int k = 0; k < numNodes && next < 0; ++k) if (! (done >> k & 1) && (needs[k] & ~done) == 0) next = k;
        if (next < 0)
        {
            v.loops = true;
            for (int k = 0; k < numNodes && next < 0; ++k) if (! (done >> k & 1)) next = k;
        }
        v.order[i] = next;
        done |= 1u << next;
    }
}

struct Engine::Parts
{
    float x[numMixes][2][kMaxSegment], in[numFilters][2][kMaxSegment], node[numNodes][kMaxSegment];
};

void Engine::renderParts (Voice& v, Parts& b, int from, int n) noexcept
{
    static constexpr float silence[kMaxSegment] {};
    const bool filtered = v.filterRuns[0] || v.filterRuns[1];
    const bool metered = metering.load (std::memory_order_relaxed);
    const auto spread = [&] (int s, const float* l, const float* r)
    {
        for (int d = 0; d < numMixes; ++d)
            if (v.goes[s] >> d & 1)
            {
                auto& g = v.to[s][d];
                float *x = b.x[d][0] + from, *y = b.x[d][1] + from;
                if (g.d == 0) for (int i = 0; i < n; ++i) { x[i] += l[i] * g.v; y[i] += r[i] * g.v; }
                else for (int i = 0; i < n; ++i) { const float a = g.next(); x[i] += l[i] * a; y[i] += r[i] * a; }
            }
    };
    uint32_t done = 0;
    for (int part : v.order)
    {
        float* mono = v.heard >> part & 1 ? b.node[part] + from : nullptr;
        if (mono) std::fill (mono, mono + n, 0.0f);
        done |= 1u << part;
        if (part < NodeFilter1)
        {
            const Wavetable* t = part < NodeSub ? tableSlots[size_t (part)].get() : subTable.get();
            const Sample* s = noiseSlot.get();
            if (part < NodeSub ? ! t || ! v.sounds (part) : part == NodeSub ? ! v.sub.sounding() : ! s || ! v.noise.sounding()) continue;
            float own[2][kMaxSegment];
            float *l = b.x[0][0] + from, *r = b.x[0][1] + from;
            // The usual case: all of it to the main mix, as it is.
            const bool plain = ! filtered && ! metered && v.goes[part] == 1u << ToMain && v.to[part][ToMain].v == 1 && v.to[part][ToMain].d == 0;
            if (! plain) { std::fill (own[0], own[0] + n, 0.0f); std::fill (own[1], own[1] + n, 0.0f); l = own[0]; r = own[1]; }
            if (part < NodeSub)
            {
                std::array<const float*, 2> mod {};
                for (int w = 0; w < 2; ++w)
                    if (const int src = WarpMode::source (v.warpMode (part, w)); src >= 0 && src != part)
                        mod[size_t (w)] = done >> src & 1 ? b.node[src] + from : n == 1 ? &v.lastOut[src] : silence;
                if (v.reads[part]) { for (auto& a : v.reader[part].layers) if (a.sample && ! a.waits) a.osc.render (*a.sample, l, r, mono, n, mod);
                    if (const auto* what = recordingSlots[size_t (part)].get(); what && what->sample)
                    {
                        v.reader[part].grains.render (*what->sample, *grains[size_t (part)], l, r, mono, n, mod);
                        v.reader[part].spectral.render (*what->sample, what->spectrum.get(), *spectra[size_t (part)], l, r, mono, n);
                    }
                }
                else v.osc[part].render (*t, l, r, mono, n, mod);
                if (&v == last && ! v.reads[part]) std::copy (v.osc[part].phase(), v.osc[part].phase() + kMaxUnison, lastPhases[part].begin());
            }
            else if (part == NodeSub) v.sub.render (*t, l, r, mono, n);
            else v.noise.render (*s, l, r, mono, n);
            if (plain) continue;
            if (metered) meter (part, own[0], own[1], n, v.gain);
            if (filtered)
                for (int i = 0; i < n; ++i)
                {
                    const float p = v.send[part][0].next(), q = v.send[part][1].next();
                    for (int e = 0; e < 2; ++e) { b.in[0][e][from + i] += own[e][i] * p; b.in[1][e][from + i] += own[e][i] * q; }
                }
            spread (part, own[0], own[1]);
            continue;
        }
        const int f = part - NodeFilter1;
        if (! v.filterRuns[f]) continue;
        float *l = b.in[f][0] + from, *r = b.in[f][1] + from;
        v.filter[f].render (l, r, n);
        for (int i = 0; i < n; ++i)
        {
            l[i] *= v.out[f][0].next(); r[i] *= v.out[f][1].next();
            if (f == 0) { const float s = v.series.next(); b.in[1][0][from + i] += l[i] * s; b.in[1][1][from + i] += r[i] * s; }
            if (mono) mono[i] = (l[i] + r[i]) * 0.5f;
        }
        if (metered) meter (part, l, r, n, v.gain);
        spread (part, l, r);
    }
    for (int k = 0; k < numNodes; ++k) if (v.heard >> k & 1) v.lastOut[k] = clamp (b.node[k][from + n - 1], -4.0f, 4.0f);
}

void Engine::render (float* l, float* r, int n) noexcept
{
    const int m = n * oversampling;
    uint32_t given = 1u << ToMain;
    for (auto& v : voices) if (v.active) given |= v.mixes;
    const auto each = [] (uint32_t which, auto&& f) { for (int d = 0; d < numMixes; ++d) if (which >> d & 1) f (d); };
    each (given, [&] (int d) { for (auto& c : mix[d]) std::fill (c, c + m, 0.0f); since[d] = 0; });
    for (auto& v : voices)
    {
        if (! v.active) continue;
        // Only what this segment needs is cleared: with fast modulation it is a sample or two long.
        Parts b;
        const auto clear = [m] (float (&x)[2][kMaxSegment]) { for (auto& c : x) std::fill (c, c + m, 0.0f); };
        const uint32_t to = v.mixes | 1u << ToMain;
        each (to, [&] (int d) { clear (b.x[d]); });
        if (v.filterRuns[0] || v.filterRuns[1]) for (auto& x : b.in) clear (x);
        if (v.loops) for (int i = 0; i < m; ++i) renderParts (v, b, i, 1);
        else renderParts (v, b, 0, m);
        if (plan->audioRate) // the matrix hears them too
            for (int k = 0; k < numNodes; ++k)
            {
                float sum = 0;
                for (int i = 0; i < m; ++i) sum += b.node[k][i];
                v.src[size_t (Source::OscA + k)] = clamp (0.5f + 0.5f * sum / float (m), 0.0f, 1.0f);
            }
        for (int i = 0; i < m; ++i)
        {
            v.gain += v.dgain;
            each (to, [&] (int d) { mix[d][0][i] += b.x[d][0][i] * v.gain; mix[d][1][i] += b.x[d][1][i] * v.gain; });
        }
    }
    for (int d = 0; d < numMixes; ++d)
    {
        if (since[d] >= 512) continue;           // nothing for long: its filters are at rest
        if (! (given >> d & 1)) { for (auto& c : mix[d]) std::fill (c, c + m, 0.0f); if ((since[d] += n) >= 512) for (int c = 0; c < 2; ++c) { down2[d][c].reset(); down4[d][c].reset(); } }
        for (int c = 0; c < 2; ++c)
        {
            if (oversampling == 4) down4[d][c].down (coarse, mix[d][c], mix[d][c], n * 2);
            if (oversampling >= 2) down2[d][c].down (fine, mix[d][c], mix[d][c], n);
        }
    }
    finish (l, r, n);
}

void Engine::meter (int s, const float* l, const float* r, int n, float gain) noexcept
{
    float top = 0;
    for (int i = 0; i < n; ++i) top = std::max (top, std::max (std::fabs (l[i]), std::fabs (r[i])));
    if (top *= std::fabs (gain); top > stripPeaks[size_t (s)].load (std::memory_order_relaxed)) stripPeaks[size_t (s)].store (top, std::memory_order_relaxed);
}

void Engine::finish (float* l, float* r, int n) noexcept
{
    const bool metered = metering.load (std::memory_order_relaxed);
    bool full[numMixes];
    for (int d = 0; d < numMixes; ++d) full[d] = since[d] < 512;
    const auto need = [&] (int d) { if (! full[d]) { for (auto& c : mix[d]) std::fill (c, c + n, 0.0f); full[d] = true; } };
    const auto strip = [&] (int d)
    {
        auto &a = stripGain[d][0], &b = stripGain[d][1];
        if (a.d != 0 || b.d != 0 || a.v != 1 || b.v != 1) for (int i = 0; i < n; ++i) { mix[d][0][i] *= a.next(); mix[d][1][i] *= b.next(); }
        if (metered) meter (numStrips + d, mix[d][0], mix[d][1], n);
    };
    const auto add = [&] (Ramp& g, const float (*from)[kMaxSegment], float (*to)[kMaxSegment])
    {
        for (int i = 0; i < n; ++i) { const float a = g.next(); to[0][i] += from[0][i] * a; to[1][i] += from[1][i] * a; }
    };
    // The buses first, the one that feeds the other before it.
    bool heard[2] {};
    const int first = busTo[1][BusToOther].any() ? 1 : 0;
    for (int k = 0; k < 2; ++k)
    {
        const int b = k == 0 ? first : 1 - first, d = ToBus1 + b;
        if (! full[d] && racks.silent (d)) continue; // its gains are set again at the next step
        need (d);
        heard[b] = true;
        racks.render (d, mix[d][0], mix[d][1], n);
        strip (d);
        if (k == 0 && busTo[b][BusToOther].any()) { need (ToBus1 + 1 - b); add (busTo[b][BusToOther], mix[d], mix[ToBus1 + 1 - b]); }
        if (busTo[b][BusToMainEffects].any()) add (busTo[b][BusToMainEffects], mix[d], mix[ToMain]);
        if (busTo[b][BusToDirect].any()) { need (ToDirect); add (busTo[b][BusToDirect], mix[d], mix[ToDirect]); }
    }
    racks.render (0, mix[ToMain][0], mix[ToMain][1], n);
    strip (ToMain);
    for (int b = 0; b < 2; ++b) if (heard[b] && busTo[b][BusToMain].any()) add (busTo[b][BusToMain], mix[ToBus1 + b], mix[ToMain]);
    if (full[ToDirect])
    {
        strip (ToDirect);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) mix[ToMain][c][i] += mix[ToDirect][c][i];
    }
    for (int i = 0; i < n; ++i) { volume += volumeStep; l[i] = mix[ToMain][0][i] * volume; r[i] = mix[ToMain][1][i] * volume; }
}

void Engine::process (float* l, float* r, int n, const MidiEvent* ev, int numEv, const Transport& t) noexcept
{
    const NoDenormals nd;
    transport = t;
    if (! (transport.bpm > 1 && transport.bpm < 10000)) transport.bpm = 120;
    shownBpm.store (float (transport.bpm), std::memory_order_relaxed);
    numOut = 0;
    {
        const Taking now (*this);
        swapping = ! now.alone || asked();
        if (swapping) racks.wait();
        else { pickUpChanges (false); applyQuality(); }
        if (! plan) { std::fill (l, l + n, 0.0f); std::fill (r, r + n, 0.0f); return; }
        if (! swapping && scoreSlot.changed()) keys.use (real.data(), scoreSlot.adopt());
        tune();
    }
    keys.begin (transport, ! swapping);
    // What the player has just decided goes to the voices as they are at this very sample.
    const auto hear = [&] (int at) { if (keys.numNotes() == 0 && keys.numSent() == 0) return; if (stepLeft > 0 && keys.numNotes() > 0) cutStep(); drain (at); };
    hear (0);

    int e = 0;
    for (int pos = 0; pos < n;)
    {
        for (; e < numEv && ev[e].offset <= pos; ++e)
        {
            if (stepLeft > 0) cutStep();
            midi (ev[e]);
            hear (pos);
        }
        keys.settle(); hear (pos);
        int next = e < numEv ? std::min (n, ev[e].offset) : n;
        if (transport.playing && transport.looping && transport.loopEnd > transport.loopStart && transport.ppq < transport.loopEnd + 1e-6)
        {
            // A host that leaves the end of its loop within a block.
            const double each = transport.bpm / (60 * rate), left = (transport.loopEnd - transport.ppq) / each - 1e-3;
            if (left <= 0) { if (pos > 0) { const double back = transport.loopEnd - transport.loopStart; transport.ppq -= back; transport.seconds -= back * 60 / transport.bpm; keys.begin (transport); hear (pos); } }
            else if (left < double (next - pos)) next = pos + std::max (1, int (std::ceil (left)));
        }
        if (keys.until (1) == 0) { keys.play(); hear (pos); }
        next = pos + std::max (1, keys.until (next - pos));
        // Asked during this very block: nothing of the next sound is taken before this one is out.
        if (stepLeft == 0)
        {
            const Taking now (*this);
            if (! swapping && (! now.alone || asked())) { swapping = true; racks.wait(); }
            if (swapping && now.alone && (swapGain <= 0 || (idle > 0 && racks.silent()))) swapSound (pos);
            beginStep();
        }
        const int len = std::min (stepLeft, next - pos);
        if (quiet) { std::fill (l + pos, l + pos + len, 0.0f); std::fill (r + pos, r + pos + len, 0.0f); }
        else render (l + pos, r + pos, len);
        if (swapping)
            for (int i = pos; i < pos + len; ++i)
            {
                swapGain = std::max (0.0f, swapGain - float (1 / (rate * 0.012)));
                const float g = swapGain * swapGain * (3 - 2 * swapGain);
                l[i] *= g; r[i] *= g;
            }
        if ((stepLeft -= len) == 0) endStep();
        bool sounding = false;
        for (auto& v : voices) sounding |= v.active;
        if (! sounding) idle += len;
        pos += len; time += uint64_t (len);
        transport.ppq += len * transport.bpm / (60 * rate); transport.seconds += len / rate;
        keys.advance (len);
    }
    for (; e < numEv; ++e) { midi (ev[e]); hear (n - 1); }
    int count = 0;
    for (auto& v : voices) count += v.active;
    shownVoices.store (count, std::memory_order_relaxed);
    float top[2] {};
    for (int i = 0; i < n; ++i) { top[0] = std::max (top[0], std::fabs (l[i])); top[1] = std::max (top[1], std::fabs (r[i])); }
    loud.store (top[0] + top[1] > 1e-6f, std::memory_order_relaxed);
    for (int c = 0; c < 2; ++c) if (top[c] > peak[c].load (std::memory_order_relaxed)) peak[c].store (top[c], std::memory_order_relaxed);
    show();
}

// The hands stay where they are: wheel, bend, pressure and pedal. The keys held before are forgotten.
void Engine::swapSound (int at) noexcept
{
    const auto wheel = shared[0].wheel, pressure = shared[0].pressure, bent = shared[0].bend;
    const float b = bend;
    const bool down = pedal;
    const int n = numWaiting;
    keepKeys = true; reset(); keepKeys = false;
    shared[0].wheel = wheel; shared[0].pressure = pressure; shared[0].bend = bent;
    bend = b; pedal = down;
    for (int i = 0; i < n; ++i) { auto e = waiting[size_t (i)]; e.offset = at; midi (e); drain (at); } // now: the time they came at is over
}

void Engine::show() noexcept
{
    if (! last || ! last->active) for (auto& c : shownCutoffs) c.store (0, std::memory_order_relaxed);
    const bool sounding = last && last->active;
    if (! sounding) { for (auto& x : shownPlaces) x.store (-1, std::memory_order_relaxed); for (auto& x : grainsShown) x.store (0, std::memory_order_relaxed); }
    for (auto& e : plan->voice) shownValues[size_t (e.dest)].store (sounding ? last->v[size_t (e.dest)] : base[size_t (e.dest)], std::memory_order_relaxed);
    for (auto& e : plan->global) shownValues[size_t (e.dest)].store (real[size_t (e.dest)], std::memory_order_relaxed);
    for (int i = 0; i < numDriven; ++i) { const auto d = size_t (driven[size_t (i)]); if (! plan->toVoice[d] && ! plan->toGlobal[d]) shownValues[d].store (real[d], std::memory_order_relaxed); }
    for (int s = 0; s < Source::Count; ++s) shownSources[size_t (s)].store (globalSources[size_t (s)], std::memory_order_relaxed);
    for (int i = 0; i < numLfos; ++i)
        if (plan->lfosUsed >> i & 1)
        {
            const bool common = sharedLfo (i) || ! last;
            const auto& o = common ? shared[0].lfo[i] : last->at().lfo[i];
            shownOuts[size_t (i)][0].store (o.out, std::memory_order_relaxed); shownOuts[size_t (i)][1].store (o.outY, std::memory_order_relaxed);
            shownLfo[size_t (i)].store (o.position (lfoSettings (i, common ? real.data() : last->v.data()), curvesOf (i, int ((common ? real.data() : last->v.data())[lfo (i, LfoType)]))), std::memory_order_relaxed);
        }
    for (int e = 0; e < numEnvs; ++e)
        shownEnv[size_t (e)].store (sounding ? float (int (last->at().env[e].current())) + std::min (0.999f, last->at().env[e].progress()) : 0, std::memory_order_relaxed);
}
}
