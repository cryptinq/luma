#pragma once
#include "core/Math.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace luma
{
// Numbers with a point, whatever the language of the program that hosts us: strtod and printf follow it.
// Reads as strtod does: *end is where the number stops, and is `s` when there is none.
inline double readNumber (const char* s, char** end) noexcept
{
    const char* p = s;
    while (*p == ' ' || (*p >= '\t' && *p <= '\r')) ++p;
    const bool minus = *p == '-';
    if (*p == '-' || *p == '+') ++p;
    uint64_t digits = 0;
    int shift = 0;
    bool any = false;
    const auto take = [&] (bool after)
    {
        for (; *p >= '0' && *p <= '9'; ++p) { any = true; if (digits < 1000000000000000000ull) { digits = digits * 10 + uint64_t (*p - '0'); shift -= after; } else shift += ! after; }
    };
    take (false);
    if (*p == '.') { ++p; take (true); }
    if (! any) { if (end) *end = const_cast<char*> (s); return 0; }
    if (*p == 'e' || *p == 'E')
    {
        const char* q = p + 1;
        const bool down = *q == '-';
        if (*q == '-' || *q == '+') ++q;
        if (*q >= '0' && *q <= '9') { int e = 0; for (; *q >= '0' && *q <= '9'; ++q) e = e < 10000 ? e * 10 + (*q - '0') : e; shift += down ? -e : e; p = q; }
    }
    if (end) *end = const_cast<char*> (p);
    double v = double (digits);
    if (shift < -300) { v /= 1e300; shift += 300; }
    v = shift < 0 ? v / same::pow (10.0, -shift) : shift > 0 && digits != 0 ? v * same::pow (10.0, shift) : v; // powers up to 22 are exact
    return minus ? -v : v;
}

// printf for one number, with a point.
inline std::string writeNumber (const char* format, double v)
{
    char b[64];
    std::snprintf (b, sizeof b, format, v);
    for (char* c = b; *c; ++c) if (*c == ',') *c = '.';
    return b;
}
}
