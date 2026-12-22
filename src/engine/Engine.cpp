#include "engine/Engine.h"
#include "params/Registry.h"

namespace houle
{
using namespace P;

struct Engine::Motion
{
    Envelope env[numEnvs];
    houle::Lfo lfo[numLfos];
    double glide = 1; // 0 -> 1
};

struct Engine::Voice
{
    Motion at, end;              // where the step begins, where it ends
    WavetableOsc osc[numOscs];
    UnisonSettings unison[numOscs];
    UnisonLayout layout[numOscs];
    std::array<float, P::Count> v {};
    std::array<float, Source::Count> src {};
    int channel = 0, key = -1;
    float pitchFrom = 60, pitchTo = 60;
    float velocity = 0, bend = 0, pressure = 0, each = 0;
    bool active = false, held = false, sustained = false, stale = true;
    uint64_t born = 0, released = 0;
    float gain = 0, dgain = 0;   // amplitude of the voice
    float fade = 1;              // stolen: goes down to 0 within a few milliseconds
    bool dying = false;
};

static float smoothstep (float x) noexcept { return x * x * (3 - 2 * x); }

static constexpr double divisionBeats[] = { 128, 64, 32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125, 0.0625, 0.03125, 0.015625 };

Engine::Engine() : voices (maxVoices), freeMotion (std::make_unique<Motion>())
{
    const auto& r = registry();
    for (size_t i = 0; i < r.size(); ++i) target[i] = r[i].defaultNorm();
    for (auto& d : dirty) d = ~0ull;
    setPatch (Patch());
    prepare (48000);
}
Engine::~Engine() = default;

void Engine::setParam (int i, float n) noexcept
{
    if (! std::isfinite (n)) return;
    target[size_t (i)].store (clamp (n, 0.0f, 1.0f), std::memory_order_relaxed);
    dirty[size_t (i) / 64].fetch_or (1ull << (i & 63), std::memory_order_release);
}

void Engine::setPatch (const Patch& p)
{
    planSlot.publish (compile (p.routes, p.lfos, p.velocity, p.note));
    for (size_t i = 0; i < tableSlots.size(); ++i)
        if (tableSlots[i].latest() != p.tables[i]) tableSlots[i].publish (p.tables[i]);
}
void Engine::collect()
{
    planSlot.collect();
    for (auto& s : tableSlots) s.collect();
}

void Engine::prepare (double sr)
{
    rate = sr;
    reset();
}

void Engine::reset() noexcept
{
    for (auto& v : voices)
    {
        for (auto& e : v.at.env) e.kill();
        v.active = v.held = v.sustained = v.dying = false;
    }
    *freeMotion = Motion();
    for (auto& d : dirty) d.store (~0ull);
    for (auto& s : tableSlots) s.adopt();
    for (auto& f : tableFade) f = 1;
    pickUpChanges (true);
    applyQuality();
    for (int c = 0; c < 2; ++c) { down2[c].reset(); down4[c].reset(); }
    std::fill (std::begin (held), std::end (held), uint8_t (0));
    globalSources = {};
    globalSources[Source::Constant] = 1;
    globalSources[Source::PitchBend] = 0.5f;
    stackSize = 0; last = nullptr;
    random.seed (1);
    time = order = 0; stepLeft = 0;
    idle = 1ll << 40; // silent for long: the first values given by the host are taken as they are
    pedal = alternate = false; bend = 0;
    volume = real[MasterVolume]; volumeStep = 0;
}

void Engine::applyQuality() noexcept
{
    const int off = int (base[OfflineQuality]);
    const int q = offline.load (std::memory_order_relaxed) && off > 0 ? off - 1 : int (base[Quality]);
    const int factor = 1 << q;
    if (factor != oversampling)
        for (int c = 0; c < 2; ++c) { down2[c].reset(); down4[c].reset(); }
    oversampling = factor;
    for (auto& v : voices) for (auto& o : v.osc) o.prepare (rate * factor);
}

// Values changed by the host or the interface since the last block.
void Engine::pickUpChanges (bool snap) noexcept
{
    const auto& r = registry();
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
            goal[i] = target[i].load (std::memory_order_relaxed);
            if (snap || r[i].discrete() || idle > 0)
            {
                norm[i] = mid[i] = goal[i];
                base[i] = real[i] = r[i].toReal (norm[i]);
                for (auto& v : voices) if (v.active) v.v[i] = base[i];
            }
            else if (! isMoving[i]) { isMoving[i] = true; moving[size_t (numMoving++)] = int (i); }
        }
    if (planSlot.changed() || snap)
    {
        plan = planSlot.adopt();
        real = base;
        for (auto& v : voices) v.stale = true;
    }
}

void Engine::smoothParams (int samples) noexcept
{
    if (numMoving == 0) return;
    const auto& r = registry();
    const float k = 1 - std::exp (-float (samples) / float (rate * 0.003));
    for (int m = 0; m < numMoving;)
    {
        const size_t i = size_t (moving[size_t (m)]);
        mid[i] += (goal[i] - mid[i]) * k;
        norm[i] += (mid[i] - norm[i]) * k;
        const bool there = std::fabs (goal[i] - norm[i]) < 2e-5f && std::fabs (goal[i] - mid[i]) < 2e-5f;
        if (there) norm[i] = mid[i] = goal[i];
        base[i] = real[i] = r[i].toReal (norm[i]);
        for (auto& v : voices) if (v.active) v.v[i] = base[i];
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

Envelope::Settings Engine::envSettings (int e, const float* v) const noexcept
{
    const float* p = v + env (e, 0);
    Envelope::Settings s { p[EnvAttack], p[EnvHold], p[EnvDecay], p[EnvSustain], p[EnvRelease], p[EnvCurveA], p[EnvCurveD], p[EnvCurveR] };
    if (p[EnvSync] > 0.5f)
        for (float* t : { &s.attack, &s.hold, &s.decay, &s.release })
            *t = float (syncedSeconds (double (*t), transport.bpm));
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
            if (const double x = std::fabs (std::log (d * m / beats)); x < distance - 1e-9) { distance = x; best = d * m; }
    return best * 60 / bpm;
}

LfoSettings Engine::lfoSettings (int l, const float* v) const noexcept
{
    const float* p = v + lfo (l, 0);
    LfoSettings s;
    s.mode = LfoSettings::Mode (int (p[LfoMode]));
    s.direction = LfoSettings::Direction (int (p[LfoDirection]));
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

void Engine::advanceLfo (houle::Lfo& o, int l, const float* v, int n) noexcept
{
    const auto s = lfoSettings (l, v);
    const float* p = v + lfo (l, 0);
    const auto& t = plan->lfo[size_t (l)];
    if (s.mode == LfoSettings::Free && p[LfoHost] > 0.5f && transport.playing)
    {
        const double c = p[LfoSync] > 0.5f ? transport.ppq * s.cyclesPerSample * rate * 60 / transport.bpm : transport.seconds * s.cyclesPerSample * rate;
        o.placeAt (c + s.cyclesPerSample * n, s, t, n, rate);
    }
    else o.advance (s, t, n, rate);
}

void Engine::startVoice (Voice& v, int channel, int key, float velocity, bool keep) noexcept
{
    const float to = notePitch (key);
    if (! keep)
    {
        v.at = Motion();
        v.v = base;
        v.stale = false;
        v.gain = 0; v.fade = 1; v.dying = false;
        for (auto& u : v.unison) u.voices = 0;
        for (int o = 0; o < numOscs; ++o)
        {
            const float* p = v.v.data() + osc (o, 0);
            const int memory = int (p[OscPhaseMemory]);
            if (memory == 1 && order > 0) v.osc[o].setPhases (lastPhases[o].data());
            else
            {
                Random fixed; fixed.seed (uint64_t (o) + 7);
                v.osc[o].start (p[OscPhase] / 360, p[OscPhaseRandom], memory == 2 ? fixed : random);
            }
        }
        v.pitchFrom = v.pitchTo = to;
    }
    v.channel = channel; v.key = key; v.velocity = velocity;
    v.active = v.held = true; v.sustained = false;
    v.born = ++order;
    v.pressure = 0;
    v.each = random.uni();
    alternate = ! alternate;
    v.src[Source::Random1] = random.uni();
    v.src[Source::Random2] = random.uni();
    v.src[Source::Alternate1] = alternate ? 1.0f : 0.0f;
    v.src[Source::Alternate2] = alternate ? 0.0f : 1.0f;
    v.src[Source::ReleaseVelocity] = 0;
    v.src[Source::VoiceIndex] = float ((order - 1) % 8) / 7;
    last = &v;
}

void Engine::noteOn (int channel, int key, int vel) noexcept
{
    const bool anyHeld = stackSize > 0;
    if (stackSize < 128) stack[size_t (stackSize++)] = uint8_t (key);
    const float velocity = float (vel) / 127;
    const bool mono = base[Mono] > 0.5f, legato = base[Legato] > 0.5f;
    const float from = last ? last->pitchTo : notePitch (key);
    Voice* playing = nullptr;
    if (mono) for (auto& v : voices) if (v.active && ! v.dying && (! playing || v.born > playing->born)) playing = &v;

    Voice* v = nullptr;
    const bool keep = playing != nullptr && (anyHeld || playing->held || playing->sustained || playing->at.env[0].active());
    if (keep)
    {
        v = playing;
        // Where the glide is now becomes its starting point.
        const float now = lerp (v->pitchFrom, v->pitchTo, Envelope::shape (float (v->at.glide), base[PortaCurve]));
        startVoice (*v, channel, key, velocity, true);
        v->pitchFrom = now;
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
                    case 0: if (a.gain != b.gain) return a.gain < b.gain; break;
                    case 1: return a.born < b.born;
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
            for (auto& o : voices) if (o.gain * o.fade < v->gain * v->fade) v = &o;
        }
        startVoice (*v, channel, key, velocity, false);
    }

    v->pitchTo = notePitch (key);
    const bool glide = base[PortaTime] > 0.0005f && order > 1 && (base[PortaAlways] > 0.5f || anyHeld);
    if (glide) { if (! keep) v->pitchFrom = from; v->at.glide = 0; }
    else { v->pitchFrom = v->pitchTo; v->at.glide = 1; }

    const bool connected = legato && anyHeld;
    for (int e = 0; e < numEnvs; ++e)
        if (! keep || connected == (base[env (e, EnvLegatoInvert)] > 0.5f)) v->at.env[e].start (false);
    for (int l = 0; l < numLfos; ++l)
        if (int (base[lfo (l, LfoMode)]) != LfoSettings::Free)
        {
            if (! keep || ! connected) v->at.lfo[l].trigger();
            if (base[lfo (l, LfoMono)] > 0.5f && ! connected) freeMotion->lfo[l].trigger();
        }
    idle = 0;
}

void Engine::releaseVoice (Voice& v, float velocity) noexcept
{
    v.held = v.sustained = false;
    v.released = ++order;
    v.src[Source::ReleaseVelocity] = velocity;
    for (auto& e : v.at.env) e.release();
}

void Engine::noteOff (int channel, int key, int vel) noexcept
{
    int n = 0;
    for (int i = 0; i < stackSize; ++i) if (stack[size_t (i)] != key) stack[size_t (n++)] = stack[size_t (i)];
    stackSize = n;
    if (base[Mono] > 0.5f && stackSize > 0)
    {
        for (auto& v : voices)
            if (v.active && ! v.dying && v.held && v.key == key) // back to the previous key
            {
                const int back = stack[size_t (stackSize - 1)];
                stackSize--; // noteOn puts it back
                const int velocity = std::max (1, int (v.velocity * 127 + 0.5f));
                const bool only = stackSize == 0;
                if (only) stack[size_t (stackSize++)] = uint8_t (back); // it is still held: a connected note
                noteOn (channel, back, velocity);
                if (only) --stackSize;
                return;
            }
        return;
    }
    for (auto& v : voices)
        if (v.active && v.held && v.key == key && v.channel == channel)
        {
            v.held = false;
            if (pedal) v.sustained = true;
            else releaseVoice (v, float (vel) / 127);
        }
}

void Engine::midi (const MidiEvent& e) noexcept
{
    const int channel = e.status & 0x0F;
    switch (e.status & 0xF0)
    {
        case 0x90:
            if (e.d2 > 0) { noteOn (channel, e.d1 & 127, e.d2 & 127); break; }
            [[fallthrough]];
        case 0x80: noteOff (channel, e.d1 & 127, (e.status & 0xF0) == 0x80 ? e.d2 & 127 : 64); break;
        case 0xA0: for (auto& v : voices) if (v.active && v.key == e.d1 && v.channel == channel) v.pressure = float (e.d2 & 127) / 127; break;
        case 0xD0: globalSources[Source::ChannelPressure] = float (e.d1 & 127) / 127; break;
        case 0xE0:
        {
            const int b = ((e.d2 & 127) << 7 | (e.d1 & 127)) - 8192;
            bend = b < 0 ? float (b) / 8192 : float (b) / 8191;
            globalSources[Source::PitchBend] = 0.5f + 0.5f * bend;
            break;
        }
        case 0xB0:
            switch (e.d1)
            {
                case 1: globalSources[Source::ModWheel] = float (e.d2 & 127) / 127; break;
                case 64:
                    pedal = e.d2 >= 64;
                    if (! pedal) for (auto& v : voices) if (v.active && v.sustained) releaseVoice (v, 0.5f);
                    break;
                case 120: for (auto& v : voices) { v.dying = v.active; v.held = v.sustained = false; } stackSize = 0; break;
                case 123: for (auto& v : voices) if (v.active && (v.held || v.sustained)) releaseVoice (v, 0.5f); stackSize = 0; break;
                default: break;
            }
            break;
        default: break;
    }
}

void Engine::stepVoice (Voice& v, int n) noexcept
{
    float* p = v.v.data();
    if (v.stale) { v.v = base; v.stale = false; }

    v.end = v.at;
    for (int e = 0; e < numEnvs; ++e)
        v.src[size_t (Source::Env1 + e)] = v.end.env[e].advance (envSettings (e, p), n, rate);
    for (int l = 0; l < numLfos; ++l)
        if (plan->lfosUsed >> l & 1)
        {
            const bool shared = base[lfo (l, LfoMono)] > 0.5f || int (base[lfo (l, LfoMode)]) == LfoSettings::Free;
            if (! shared) advanceLfo (v.end.lfo[l], l, p, n);
            v.src[size_t (Source::Lfo1 + l)] = shared ? freeMotion->lfo[l].out : v.end.lfo[l].out;
        }
    v.src[Source::Velocity] = plan->velocity.at (v.velocity);
    v.src[Source::NoteNumber] = plan->note.at (float (v.key) / 127);
    v.src[Source::PolyPressure] = v.pressure;
    for (int s : { int (Source::ModWheel), int (Source::PitchBend), int (Source::ChannelPressure), int (Source::ActiveVoices), int (Source::Constant) })
        v.src[size_t (s)] = globalSources[size_t (s)];
    applyRoutes (plan->voice, v.src.data(), p, v.each);

    if (v.end.glide < 1)
    {
        double t = double (p[PortaTime]);
        if (p[PortaScaled] > 0.5f) t *= std::max (0.02, std::fabs (double (v.pitchTo - v.pitchFrom)) / 12);
        v.end.glide = std::min (1.0, v.end.glide + n / (rate * std::max (t, 0.0005)));
    }
    const float bendRange = bend >= 0 ? p[BendUp] : p[BendDown];
    const float glided = v.end.glide >= 1 ? v.pitchTo : lerp (v.pitchFrom, v.pitchTo, Envelope::shape (float (v.end.glide), p[PortaCurve]));
    const float pitch = glided + bend * bendRange + p[MainTuning];

    for (int o = 0; o < numOscs; ++o)
    {
        const float* q = p + osc (o, 0);
        const Wavetable* t = tableSlots[size_t (o)].get();
        if (q[OscOn] < 0.5f || ! t) continue;
        const UnisonSettings u { int (q[OscUnison]), q[OscDetune], q[OscDetuneRange], q[OscBlend], q[OscWidth], Detune (int (q[OscDetuneLaw])), Stack (int (q[OscStack])) };
        if (! (u == v.unison[o])) { v.unison[o] = u; v.layout[o] = layoutUnison (u); }
        OscTargets to;
        const float note = (q[OscKeyTrack] > 0.5f ? pitch : 60.0f) + q[OscOctave] * 12 + q[OscSemi] + q[OscFine] * 0.01f + q[OscCoarse];
        to.frequency = 440 * semitones (note - 69);
        const float g = q[OscLevel] * q[OscLevel] * smoothstep (tableFade[o]);
        to.left = g * std::min (1.0f, 1 - q[OscPan]); to.right = g * std::min (1.0f, 1 + q[OscPan]);
        to.position = q[OscPosition] * float (t->frames() - 1);
        to.positionSpread = q[OscPosSpread] * float (t->frames() - 1);
        to.smooth = q[OscSmooth] > 0.5f;
        v.osc[o].step (*t, v.layout[o], to, n * oversampling);
    }

    if (v.dying) v.fade = std::max (0.0f, v.fade - float (n / (rate * 0.004)));
    const float gain = v.src[Source::Env1] * p[Amp] * smoothstep (v.fade);
    v.dgain = (gain - v.gain) / float (n * oversampling);
}

void Engine::beginStep (int n) noexcept
{
    smoothParams (n);
    // A table is replaced in silence: down in 5 ms, swap, then up.
    for (int o = 0; o < numOscs; ++o)
    {
        auto& f = tableFade[o];
        const float d = float (n / (rate * 0.005));
        if (tableSlots[size_t (o)].changed()) { if ((f = std::max (0.0f, f - d)) == 0 || idle > 0) tableSlots[size_t (o)].adopt(); }
        else f = std::min (1.0f, f + d);
    }
    int count = 0;
    for (auto& v : voices) count += v.active && ! v.dying;
    globalSources[Source::ActiveVoices] = std::min (1.0f, float (count) / std::max (1.0f, base[Polyphony]));
    for (int l = 0; l < numLfos; ++l)
        if (plan->lfosUsed >> l & 1) advanceLfo (freeMotion->lfo[l], l, real.data(), n);

    for (auto& v : voices) if (v.active) stepVoice (v, n);

    if (last)
        for (int s = 1; s < Source::Count; ++s)
            if (sourceInfo (s).perVoice) globalSources[size_t (s)] = last->src[size_t (s)];
    applyRoutes (plan->global, globalSources.data(), real.data(), last ? last->each : 0);
    volumeStep = (real[MasterVolume] - volume) / float (n);
    stepLength = stepLeft = n;
}

void Engine::render (float* l, float* r, int n) noexcept
{
    const int m = n * oversampling;
    std::fill (mix[0], mix[0] + m, 0.0f);
    std::fill (mix[1], mix[1] + m, 0.0f);
    for (auto& v : voices)
    {
        if (! v.active) continue;
        float x[2][kMaxSegment] {};
        for (int o = 0; o < numOscs; ++o)
            if (const Wavetable* t = tableSlots[size_t (o)].get(); t && v.v[size_t (osc (o, OscOn))] > 0.5f)
            {
                v.osc[o].render (*t, x[0], x[1], nullptr, m);
                if (&v == last) std::copy (v.osc[o].phase(), v.osc[o].phase() + kMaxUnison, lastPhases[o].begin());
            }
        for (int i = 0; i < m; ++i)
        {
            v.gain += v.dgain;
            mix[0][i] += x[0][i] * v.gain; mix[1][i] += x[1][i] * v.gain;
        }
    }
    for (int c = 0; c < 2; ++c)
    {
        if (oversampling == 4) down4[c].down (coarse, mix[c], mix[c], n * 2);
        if (oversampling >= 2) down2[c].down (fine, mix[c], mix[c], n);
        float* out = c ? r : l;
        float g = volume;
        for (int i = 0; i < n; ++i) { g += volumeStep; out[i] = mix[c][i] * g; }
        if (c) volume = g;
    }
    stepLeft -= n;
    if (stepLeft == 0)
        for (auto& v : voices)
            if (v.active)
            {
                v.at = v.end;
                if (! v.at.env[0].active() || v.fade <= 0) { v.active = v.held = v.sustained = false; }
            }
}

void Engine::process (float* l, float* r, int n, const MidiEvent* ev, int numEv, const Transport& t) noexcept
{
    const NoDenormals nd;
    transport = t;
    if (! (transport.bpm > 1 && transport.bpm < 10000)) transport.bpm = 120;
    pickUpChanges (false);
    applyQuality();
    if (! plan) { std::fill (l, l + n, 0.0f); std::fill (r, r + n, 0.0f); return; }

    // Audio sources and fast LFOs are followed sample by sample.
    bool fast = plan->audioRate;
    for (int i = 0; i < numLfos && ! fast; ++i)
        if (plan->lfosUsed >> i & 1) fast = lfoSettings (i, base.data()).cyclesPerSample * rate > 100;

    int e = 0;
    for (int pos = 0; pos < n;)
    {
        bool cut = false;
        for (; e < numEv && ev[e].offset <= pos; ++e)
        {
            if (! cut && stepLeft > 0 && stepLeft < stepLength)
                // The step stops here. Everything that has a duration restarts from its exact position.
                for (auto& v : voices)
                    if (v.active)
                    {
                        const int done = stepLength - stepLeft;
                        for (int i = 0; i < numEnvs; ++i) v.at.env[i].advance (envSettings (i, v.v.data()), done, rate);
                        const float whole = float (v.end.glide - v.at.glide);
                        v.at.glide += double (whole) * done / stepLength;
                        for (int i = 0; i < numLfos; ++i) if (plan->lfosUsed >> i & 1) advanceLfo (v.at.lfo[i], i, v.v.data(), done);
                    }
            cut = true;
            midi (ev[e]);
        }
        const int next = e < numEv ? std::min (n, ev[e].offset) : n;

        bool sounding = false;
        for (auto& v : voices) sounding |= v.active;
        if (! sounding && idle >= int64_t (rate * 0.05))
        {
            // Nothing sounds: only the shared LFOs move on, in one go.
            const int len = next - pos;
            std::fill (l + pos, l + next, 0.0f);
            std::fill (r + pos, r + next, 0.0f);
            for (int i = 0; i < numLfos; ++i)
                if (plan->lfosUsed >> i & 1) advanceLfo (freeMotion->lfo[i], i, real.data(), len);
            if (numMoving) smoothParams (int (rate));
            volume = real[MasterVolume];
            idle += len; time += uint64_t (len); pos = next; stepLeft = 0;
            transport.ppq += len * transport.bpm / (60 * rate); transport.seconds += len / rate;
            continue;
        }
        if (cut || stepLeft == 0) beginStep (fast ? 1 : int (kTick - time % kTick));
        const int len = std::min (stepLeft, next - pos);
        render (l + pos, r + pos, len);
        if (! sounding) idle += len;
        pos += len; time += uint64_t (len);
        transport.ppq += len * transport.bpm / (60 * rate); transport.seconds += len / rate;
    }
    for (; e < numEv; ++e) midi (ev[e]);
    int count = 0;
    for (auto& v : voices) count += v.active;
    shownVoices.store (count, std::memory_order_relaxed);
    float top[2] {};
    for (int i = 0; i < n; ++i) { top[0] = std::max (top[0], std::fabs (l[i])); top[1] = std::max (top[1], std::fabs (r[i])); }
    for (int c = 0; c < 2; ++c) if (top[c] > peak[c].load (std::memory_order_relaxed)) peak[c].store (top[c], std::memory_order_relaxed);
    show();
}

void Engine::show() noexcept
{
    const bool sounding = last && last->active;
    for (auto& e : plan->voice) shownValues[size_t (e.dest)].store (sounding ? last->v[size_t (e.dest)] : base[size_t (e.dest)], std::memory_order_relaxed);
    for (auto& e : plan->global) shownValues[size_t (e.dest)].store (real[size_t (e.dest)], std::memory_order_relaxed);
    for (int s = 0; s < Source::Count; ++s) shownSources[size_t (s)].store (globalSources[size_t (s)], std::memory_order_relaxed);
    for (int i = 0; i < numLfos; ++i)
        if (plan->lfosUsed >> i & 1)
        {
            const bool shared = base[size_t (lfo (i, LfoMono))] > 0.5f || int (base[size_t (lfo (i, LfoMode))]) == LfoSettings::Free || ! last;
            const auto& o = shared ? freeMotion->lfo[i] : last->at.lfo[i];
            shownLfo[size_t (i)].store (o.position (lfoSettings (i, shared ? real.data() : last->v.data()), plan->lfo[size_t (i)]), std::memory_order_relaxed);
        }
    for (int e = 0; e < numEnvs; ++e)
        shownEnv[size_t (e)].store (sounding ? float (int (last->at.env[e].current())) + std::min (0.999f, last->at.env[e].progress()) : 0, std::memory_order_relaxed);
}
}
