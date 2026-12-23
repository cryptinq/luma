#include "core/Tuning.h"
#include "core/Math.h"
#include <cmath>
#include <sstream>
#if defined(__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wshadow"
#endif
#include <Tunings.h>
#if defined(__GNUC__)
 #pragma GCC diagnostic pop
#endif

namespace luma
{
float Tuning::at (int key) const noexcept
{
    float shift = 0;
    for (int i = 0; key < 0 && i < 64; ++i) { key += steps; shift -= period; }
    for (int i = 0; key > 127 && i < 64; ++i) { key -= steps; shift += period; }
    return pitch[size_t (key < 0 ? 0 : key > 127 ? 127 : key)] + shift;
}

// The lines that count, without the comments.
static std::vector<std::string> linesOf (const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream in (text);
    for (std::string l; std::getline (in, l);) { if (! l.empty() && l.back() == '\r') l.pop_back(); if (l.empty() || l[0] != '!') out.push_back (l); }
    return out;
}

std::shared_ptr<const Tuning> Tuning::make (const std::string& name, const std::string& scl, const std::string& kbm, std::string& why)
{
    why.clear();
    if (scl.empty() && kbm.empty()) { why = "there is nothing in it"; return nullptr; }
    if (scl.size() > longest || kbm.size() > longest) { why = "it is too large"; return nullptr; }
    try
    {
        // The library believes the counts written in the files: they are checked first.
        if (! scl.empty()) if (const auto l = linesOf (scl); l.size() < 2 || std::atoi (l[1].c_str()) < 1 || std::atoi (l[1].c_str()) > 4096) { why = "the number of notes of the scale is missing, or not between 1 and 4096"; return nullptr; }
        if (! kbm.empty()) if (const auto l = linesOf (kbm); l.size() < 7 || std::atoi (l[0].c_str()) < 0 || std::atoi (l[0].c_str()) > 4096) { why = "the keyboard mapping is incomplete"; return nullptr; }
        const auto s = scl.empty() ? Tunings::evenTemperament12NoteScale() : Tunings::parseSCLData (scl);
        const auto k = kbm.empty() ? Tunings::KeyboardMapping() : Tunings::parseKBMData (kbm);
        const Tunings::Tuning t (s, k);
        auto out = std::make_shared<Tuning>();
        out->name = name; out->scale = scl; out->keys = kbm;
        for (int i = 0; i < 128; ++i)
        {
            const double f = t.isMidiNoteMapped (i) ? t.frequencyForMidiNote (i) : 0;
            const double p = f > 0 ? 69 + 12 * same::log2 (f / 440) : 0;
            const bool good = f > 0 && std::isfinite (p) && p > -200 && p < 300;
            out->mapped[size_t (i)] = good;
            out->pitch[size_t (i)] = good ? float (p) : i > 0 ? out->pitch[size_t (i - 1)] : 0; // the note below, for what passes over it
        }
        out->steps = k.count > 0 ? k.count : s.count;
        // What the whole keyboard goes up by in that many keys: as the mapping says, or as the scale does.
        const int degree = k.count > 0 && k.octaveDegrees > 0 ? k.octaveDegrees : s.count;
        const double cents = s.tones[size_t ((degree - 1) % s.count)].cents + double ((degree - 1) / s.count) * s.tones.back().cents;
        out->period = std::isfinite (cents) && std::fabs (cents) < 12000 ? float (cents / 100) : 12.0f;
        bool any = false;
        for (bool m : out->mapped) any |= m;
        if (! any) { why = "no key plays anything"; return nullptr; }
        return out;
    }
    catch (const std::exception& e) { why = e.what(); }
    return nullptr;
}
}
