#pragma once
#include "plugin/Processor.h"
#include "core/Stop.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

// A sound played to nobody: two single notes, a chord, then what remains of them. It tells the level of
// a sound, and whether it is one. Never on the audio thread.
namespace houle::audition
{
struct Way { int macro = -1; float wheel = 0, velocity = 1; }; // a macro turned all the way, the wheel, softer notes
struct Heard
{
    double peak = 0, rms = 0, offset = 0, tail = 0; // linear; tail: the last second of a long wait after the notes
    double quietest = 0;                            // rms of the quietest of the notes
    bool finite = true;
    std::vector<float> left;
};
constexpr double rate = 48000, playing = 5.0;

inline Heard play (const Sound& sound, const Way& way = {}, double wait = 0)
{
    auto s = sound;
    if (way.macro >= 0) s.values[size_t (P::macro (way.macro))] = 1;
    const auto engine = std::make_unique<Engine>();
    auto& e = *engine;
    e.setPatch (s.patch);
    for (int i = 0; i < P::Count; ++i) e.setParam (i, s.values[size_t (i)]);
    e.complete();
    e.prepare (rate);
    struct Note { double on, off; int key, velocity; };
    static constexpr Note notes[] = { { 0, 0.9, 36, 90 }, { 1, 1.4, 48, 120 }, { 1.5, 1.95, 55, 100 }, { 2, 4.4, 48, 100 }, { 2, 4.4, 51, 100 }, { 2, 4.4, 55, 100 } };
    Heard h;
    constexpr int block = 480;
    std::vector<float> l (block), r (block);
    double sum[2] {}, power = 0, part = 0;
    h.quietest = 1e9;
    const int blocks = int ((playing + wait) * rate / block), last = blocks - int (rate / block);
    for (int b = 0; b < blocks && ! stopAsked(); ++b)
    {
        const double t = b * block / rate;
        MidiEvent ev[8]; int n = 0;
        if (b == 0 && way.wheel > 0) ev[n++] = { 0, 0xB0, 1, uint8_t (way.wheel * 127) };
        for (auto& x : notes) if (std::fabs (t - x.off) < 1e-6) ev[n++] = { 0, 0x80, uint8_t (x.key), 64 };
        for (auto& x : notes) if (std::fabs (t - x.on) < 1e-6) { ev[n++] = { 0, 0x90, uint8_t (x.key), uint8_t (std::max (1.0f, float (x.velocity) * way.velocity)) }; if (t > 0 && part >= 0) h.quietest = std::min (h.quietest, part); part = -1; }
        Transport at; at.playing = true; at.bpm = 120; at.ppq = t * 2; at.seconds = t;
        e.process (l.data(), r.data(), block, ev, n, at);
        double loud = 0;
        for (int i = 0; i < block; ++i)
        {
            const double x = l[size_t (i)], y = r[size_t (i)];
            if (! std::isfinite (x) || ! std::isfinite (y)) { h.finite = false; return h; }
            h.peak = std::max ({ h.peak, std::fabs (x), std::fabs (y) });
            const double q = (x * x + y * y) / 2;
            loud += q;
            if (t < playing) { power += q; sum[0] += x; sum[1] += y; }
        }
        part = std::max (part, std::sqrt (loud / block));
        if (b >= last) h.tail = std::max (h.tail, std::sqrt (loud / block));
        if (t < playing) h.left.insert (h.left.end(), l.begin(), l.end());
    }
    h.quietest = std::min (h.quietest, part);
    const double n = playing * rate;
    h.rms = std::sqrt (power / n);
    h.offset = std::max (std::fabs (sum[0]), std::fabs (sum[1])) / n;
    return h;
}
inline double dB (double x) { return 20 * std::log10 (std::max (x, 1e-9)); }
// How far two renders are, relative to the louder: 0 dB when nothing is alike.
inline double distance (const Heard& a, const Heard& b)
{
    double d = 0, p = 0, q = 0;
    for (size_t i = 0; i < std::min (a.left.size(), b.left.size()); ++i) { const double x = a.left[i], y = b.left[i]; d += (x - y) * (x - y); p += x * x; q += y * y; }
    return dB (std::sqrt (d / std::max ({ p, q, 1e-12 })));
}
// Puts its loudest peak at -6 dBFS with the master volume, as far as it goes. False for silence.
inline bool setLevel (Sound& s)
{
    const auto h = play (s);
    if (! h.finite || dB (h.rms) < -70) return false;
    auto& v = s.values[P::MasterVolume];
    const auto& info = registry()[P::MasterVolume];
    v = info.toNorm (float (std::pow (10, std::clamp (std::round ((dB (info.toReal (v)) - 6 - dB (h.peak)) * 10) / 10, -24.0, 2.9) / 20)));
    return true;
}
// What is wrong with a preset of the factory (SPEC 9), in words; nothing when all is well. `detail` tells the measures.
inline std::vector<std::string> faults (const Sound& s, std::string& detail)
{
    char text[200];
    std::vector<std::string> bad;
    const auto say = [&] (std::string& to, const char* format, auto... x) { std::snprintf (text, sizeof (text), format, x...); to += text; };
    const auto add = [&] (const char* format, auto... x) { std::snprintf (text, sizeof (text), format, x...); bad.push_back (text); };
    const auto h = play (s, {}, 30);
    if (! h.finite) { add ("%s", "not finite"); return bad; }
    if (const double p = dB (h.peak); p < -12 || p > -3) add ("peak %.1f", p);
    if (dB (h.quietest) < -45) add ("a note is silent %.1f", dB (h.quietest));
    if (dB (h.offset) > -54) add ("offset %.1f", dB (h.offset));
    if (dB (h.tail) > -70) add ("tail %.1f", dB (h.tail));
    const auto wheel = play (s, { -1, 1, 1 }), soft = play (s, { -1, 0, 0.4f });
    say (detail, "rms %.1f, wheel %.1f, velocity %.1f", dB (h.rms), distance (h, wheel), distance (h, soft));
    if (distance (h, wheel) < -30 && distance (h, soft) < -30) add ("neither wheel nor velocity");
    if (dB (wheel.peak) > 0) add ("wheel: peak %.1f", dB (wheel.peak));
    int macros = 0;
    for (int m = 0; m < kNumMacros; ++m)
    {
        const auto& name = s.patch.macroNames[size_t (m)];
        if (name.empty()) continue;
        const auto x = play (s, { m, 0, 1 });
        const double d = distance (h, x);
        say (detail, "  %s %.1f/%.1f", name.c_str(), d, dB (x.peak));
        if (d < -30) add ("%s does nothing", name.c_str()); else ++macros;
        if (! x.finite || dB (x.peak) > 0) add ("%s: peak %.1f", name.c_str(), dB (x.peak));
        if (dB (x.rms) < -60) add ("%s: silent", name.c_str());
    }
    if (macros < 4) add ("%d useful macros", macros);
    return bad;
}
}
