#include "engine/Engine.h"
#include "params/Registry.h"

namespace houle
{
struct Engine::Voice
{
    Envelope env;
    double phase = 0, inc = 0;
    int note = -1;
    float vel = 0;
    bool held = false, sustained = false;
    uint64_t born = 0;
};

Engine::Engine() : voices (maxVoices)
{
    const auto& r = registry();
    for (size_t i = 0; i < r.size(); ++i) { target[i] = r[i].defaultNorm(); seen[i] = -1; }
    prepare (48000);
}
Engine::~Engine() = default;

void Engine::prepare (double sr)
{
    rate = sr;
    for (auto& v : voices) v.env.setRate (sr);
    reset();
}

void Engine::reset() noexcept
{
    for (auto& v : voices) { v.env.kill(); v.held = v.sustained = false; }
    time = 0;
    pedal = false;
    tick();
    volume = dbToGain (real[P::MasterVolume]);
    volumeStep = 0;
}

void Engine::tick() noexcept
{
    const auto& r = registry();
    for (size_t i = 0; i < seen.size(); ++i)
        if (const float t = target[i].load (std::memory_order_relaxed); t != seen[i]) { seen[i] = t; real[i] = r[i].toReal (t); }
    const float goal = dbToGain (real[P::MasterVolume]);
    volumeStep = (goal - volume) * (0.2f / kTick);
}

void Engine::midi (const MidiEvent& e) noexcept
{
    const int type = e.status & 0xF0;
    if (type == 0x90 && e.d2 > 0)
    {
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.env.active()) { v = &c; break; }
        if (! v)
        {
            v = &voices[0];
            for (auto& c : voices)
                if (c.held != v->held ? ! c.held : c.born < v->born) v = &c;
        }
        v->note = e.d1; v->vel = float (e.d2) / 127; v->held = true; v->sustained = false; v->born = ++order;
        v->inc = 440.0 * std::exp2 ((e.d1 - 69) / 12.0) / rate;
        if (! v->env.active()) v->phase = 0;
        v->env.start (false);
    }
    else if (type == 0x80 || type == 0x90)
    {
        for (auto& v : voices)
            if (v.held && v.note == e.d1) { v.held = false; if (pedal) v.sustained = true; else v.env.release(); }
    }
    else if (type == 0xB0)
    {
        if (e.d1 == 64)
        {
            pedal = e.d2 >= 64;
            if (! pedal) for (auto& v : voices) if (v.sustained) { v.sustained = false; v.env.release(); }
        }
        else if (e.d1 == 120) for (auto& v : voices) { v.env.kill(); v.held = v.sustained = false; }
        else if (e.d1 == 123) for (auto& v : voices) { v.env.release(); v.held = v.sustained = false; }
    }
}

void Engine::render (float* l, float* r, int n) noexcept
{
    const Envelope::Settings s { real[size_t (P::env (0, P::EnvAttack))], real[size_t (P::env (0, P::EnvHold))], real[size_t (P::env (0, P::EnvDecay))],
                                 real[size_t (P::env (0, P::EnvSustain))], real[size_t (P::env (0, P::EnvRelease))] };
    for (auto& v : voices)
        if (v.env.active())
            for (int i = 0; i < n; ++i)
            {
                const float y = float (std::sin (2 * kPi * v.phase)) * v.env.next (s) * v.vel * 0.5f;
                v.phase += v.inc; v.phase -= std::floor (v.phase);
                l[i] += y; r[i] += y;
            }
    for (int i = 0; i < n; ++i) { volume += volumeStep; l[i] *= volume; r[i] *= volume; }
}

void Engine::process (float* l, float* r, int n, const MidiEvent* ev, int numEv, const Transport&) noexcept
{
    const NoDenormals nd;
    std::fill (l, l + n, 0.0f);
    std::fill (r, r + n, 0.0f);
    int pos = 0, e = 0;
    while (pos < n)
    {
        while (e < numEv && ev[e].offset <= pos) midi (ev[e++]);
        if (time % kTick == 0) tick();
        int len = std::min (n - pos, int (kTick - time % kTick)); // steps sit on absolute time
        if (e < numEv) len = std::min (len, ev[e].offset - pos);
        render (l + pos, r + pos, len);
        pos += len; time += uint64_t (len);
    }
    while (e < numEv) midi (ev[e++]);
    int count = 0;
    for (auto& v : voices) count += v.env.active();
    shownVoices.store (count, std::memory_order_relaxed);
}
}
