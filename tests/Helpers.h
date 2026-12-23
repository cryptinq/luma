#pragma once
#include "Analysis.h"
#include "AudioThread.h"
#include "engine/Engine.h"
#include "params/Registry.h"
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// A named measurement of the table in SPEC 5.2, or of a phase's exit criteria. tools/verify.py
// reads these lines and repeats the comparison itself.
inline void measure (const std::string& name, double value, const char* op, double limit, const std::string& unit)
{
    const bool ok = op[0] == '<' ? value <= limit : value >= limit;
    if (const char* f = std::getenv ("LUMA_MEASURES"))
        if (auto* h = std::fopen (f, "a"))
        {
            std::fprintf (h, "{\"name\":\"%s\",\"value\":%.6g,\"op\":\"%s\",\"limit\":%.6g,\"unit\":\"%s\"}\n", name.c_str(), std::isfinite (value) ? value : 1e30, op, limit, unit.c_str());
            std::fclose (h);
        }
    INFO (name << ": " << value << " " << unit << ", threshold " << op << " " << limit);
    CHECK (ok);
}

#include <ctime>
#if defined(_WIN32)
 #include <windows.h>
 #include <intrin.h>
#endif
// CPU time of this thread: other programs do not disturb it as much as the clock on the wall.
inline double threadSeconds()
{
#if defined(_WIN32)
    // The times of a thread only move every 15 ms, and a short measure would read 0: its cycles, brought to seconds, do not.
    const auto cycles = [] { ULONG64 c = 0; QueryThreadCycleTime (GetCurrentThread(), &c); return double (c); };
    static const double perSecond = []
    {
        LARGE_INTEGER f, a, b;
        QueryPerformanceFrequency (&f); QueryPerformanceCounter (&a);
        const uint64_t from = __rdtsc();
        do QueryPerformanceCounter (&b); while (b.QuadPart - a.QuadPart < f.QuadPart / 5);
        return double (__rdtsc() - from) * double (f.QuadPart) / double (b.QuadPart - a.QuadPart);
    }();
    return cycles() / perSecond;
#else
    timespec t; clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return double (t.tv_sec) + double (t.tv_nsec) * 1e-9;
#endif
}

// The CPU limits are those of a recent core. On the machines of the CI, which are slower and shared,
// the time is brought back to that of the reference machine, with a computation of the same kind.
inline double coreShare (double seconds, double audioSeconds)
{
    static const double slower = [] // 0.0287 s: this loop on the reference machine, a Core i7-9700K
    {
        if (! std::getenv ("CI")) return 1.0;
        double best = 1e9;
        for (int t = 0; t < 5; ++t)
        {
            volatile float seed = 0.3f;
            float x = seed, s = 0;
            const double t0 = threadSeconds();
            for (int i = 0; i < 4000000; ++i) { const float q = x * x; x = x * (27 + q) / (27 + 9 * q) * 1.4f + 0.01f * s; s += (x - s) * 0.1f; if (x > 2) x = -x; }
            seed = x;
            best = std::min (best, threadSeconds() - t0);
        }
        return std::max (1.0, best / 0.0287);
    }();
    return 100 * seconds / audioSeconds / slower;
}

// Cost of a piece of work, in percent of a core. The best of a few tries: what is on top of it is
// what the other programs took.
template <class Work> double coreCost (double audioSeconds, Work&& work)
{
    double best = 1e9;
    for (int t = 0; t < 5; ++t) { const double t0 = threadSeconds(); work(); best = std::min (best, threadSeconds() - t0); }
    return coreShare (best, audioSeconds);
}

struct Rendered { std::vector<float> l, r; };
struct Note { double on, off; int key; int vel = 100; };

inline void set (luma::Engine& e, const char* id, float real)
{
    const int i = luma::findParam (id);
    REQUIRE (i >= 0);
    e.setParam (i, luma::registry()[size_t (i)].toNorm (real));
}

inline Rendered render (luma::Engine& e, double rate, double seconds, int block, const std::vector<Note>& notes, luma::Transport t = {})
{
    std::vector<luma::MidiEvent> ev;
    for (auto& n : notes)
    {
        ev.push_back ({ int (n.on * rate), 0x90, uint8_t (n.key), uint8_t (n.vel) });
        ev.push_back ({ int (n.off * rate), 0x80, uint8_t (n.key), 0 });
    }
    std::stable_sort (ev.begin(), ev.end(), [] (auto& a, auto& b) { return a.offset < b.offset; });
    e.prepare (rate);
    const int total = int (seconds * rate);
    Rendered out { std::vector<float> (size_t (total)), std::vector<float> (size_t (total)) };
    size_t next = 0;
    std::vector<luma::MidiEvent> now;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        now.clear();
        for (; next < ev.size() && ev[next].offset < pos + n; ++next) { auto m = ev[next]; m.offset -= pos; now.push_back (m); }
        const AudioThreadScope watched;
        e.process (out.l.data() + pos, out.r.data() + pos, n, now.data(), int (now.size()), t);
        if (t.playing) { t.ppq += n / rate * t.bpm / 60; t.seconds += n / rate; }
    }
    return out;
}
