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
    if (const char* f = std::getenv ("HOULE_MEASURES"))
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
#endif
// CPU time of this thread: other programs do not disturb it as much as the clock on the wall.
inline double threadSeconds()
{
#if defined(_WIN32)
    FILETIME c, x, k, u; GetThreadTimes (GetCurrentThread(), &c, &x, &k, &u);
    const auto s = [] (FILETIME f) { return double ((uint64_t (f.dwHighDateTime) << 32) | f.dwLowDateTime) * 1e-7; };
    return s (k) + s (u);
#else
    timespec t; clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return double (t.tv_sec) + double (t.tv_nsec) * 1e-9;
#endif
}

struct Rendered { std::vector<float> l, r; };
struct Note { double on, off; int key; int vel = 100; };

inline void set (houle::Engine& e, const char* id, float real)
{
    const int i = houle::findParam (id);
    REQUIRE (i >= 0);
    e.setParam (i, houle::registry()[size_t (i)].toNorm (real));
}

inline Rendered render (houle::Engine& e, double rate, double seconds, int block, const std::vector<Note>& notes, houle::Transport t = {})
{
    std::vector<houle::MidiEvent> ev;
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
    std::vector<houle::MidiEvent> now;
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
