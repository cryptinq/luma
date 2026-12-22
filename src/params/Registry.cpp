#include "params/Registry.h"
#include "params/Params.h"
#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

namespace houle
{
float ParamInfo::toReal (float n) const noexcept
{
    n = n >= 0 ? std::min (n, 1.0f) : 0.0f; // also turns NaN into 0
    switch (curve)
    {
        case Curve::Linear:      return min + (max - min) * n;
        case Curve::Exponential: return min * std::exp (n * std::log (max / min));
        case Curve::Power:       return min + (max - min) * std::pow (n, skew);
        case Curve::Integer:
        case Curve::Choice:
        case Curve::Toggle:      return min + std::floor ((max - min) * n + 0.5f);
    }
    return min;
}

float ParamInfo::toNorm (float r) const noexcept
{
    if (! (r > min)) return 0;
    if (r >= max) return 1;
    switch (curve)
    {
        case Curve::Exponential: return std::log (r / min) / std::log (max / min);
        case Curve::Power:       return std::pow ((r - min) / (max - min), 1 / skew);
        default:                 return (r - min) / (max - min);
    }
}

static std::string format (const char* f, double v)
{
    char b[48];
    std::snprintf (b, sizeof b, f, v);
    // "-0.0" reads as a mistake
    if (b[0] == '-' && std::string_view (b).find_first_of ("123456789") == std::string_view::npos) return b + 1;
    return b;
}

std::string ParamInfo::text (float norm) const
{
    const float v = toReal (norm);
    switch (curve)
    {
        case Curve::Toggle: return v > 0.5f ? "On" : "Off";
        case Curve::Choice: return choices[size_t (v)];
        default: break;
    }
    switch (unit)
    {
        case Unit::Percent:   return format (max > 2 ? "%.0f %%" : "%.1f %%", v * 100);
        case Unit::Hertz:     return v >= 1000 ? format ("%.2f kHz", v / 1000) : v >= 100 ? format ("%.0f Hz", v) : v >= 10 ? format ("%.1f Hz", v) : format ("%.2f Hz", v);
        case Unit::Seconds:   return v >= 1 ? format ("%.2f s", v) : v >= 0.1f ? format ("%.0f ms", v * 1000) : format ("%.1f ms", v * 1000);
        case Unit::Decibels:  return v <= -96 ? "-inf dB" : format ("%.1f dB", v);
        case Unit::Semitones: return format (curve == Curve::Integer ? "%+.0f st" : "%+.2f st", v);
        case Unit::Cents:     return format ("%+.1f ct", v);
        case Unit::Octaves:   return format ("%+.0f oct", v);
        case Unit::Degrees:   return format ("%.0f deg", v);
        case Unit::Pan:       return std::fabs (v) < 0.005f ? "C" : v < 0 ? format ("%.0f L", -v * 100) : format ("%.0f R", v * 100);
        case Unit::Ratio:     return format ("%.2f:1", v);
        case Unit::Bpm:       return format ("%.1f BPM", v);
        case Unit::None:      break;
    }
    return format (curve == Curve::Integer ? "%.0f" : "%.2f", v);
}

bool ParamInfo::parse (std::string_view in, float& norm) const
{
    std::string s;
    for (char c : in) s += char (std::tolower ((unsigned char) (c == ',' ? '.' : c)));
    const auto a = s.find_first_not_of (" \t");
    if (a == std::string::npos) return false;
    s = s.substr (a, s.find_last_not_of (" \t") - a + 1);

    if (curve == Curve::Toggle && (s == "on" || s == "off")) { norm = s == "on" ? 1.f : 0.f; return true; }
    if (curve == Curve::Choice)
        for (size_t i = 0; i < choices.size(); ++i)
        {
            std::string c;
            for (char ch : choices[i]) c += char (std::tolower ((unsigned char) ch));
            if (c == s) { norm = toNorm (float (i)); return true; }
        }
    if (unit == Unit::Pan && s == "c") { norm = toNorm (0); return true; }
    if (unit == Unit::Decibels && s.rfind ("-inf", 0) == 0) { norm = 0; return true; }

    char* end = nullptr;
    double v = std::strtod (s.c_str(), &end);
    if (end == s.c_str() || ! std::isfinite (v)) return false;
    std::string u = end;
    u.erase (0, u.find_first_not_of (' ') == std::string::npos ? u.size() : u.find_first_not_of (' '));
    switch (unit)
    {
        case Unit::Percent: v /= 100; break;
        case Unit::Hertz:   if (! u.empty() && u[0] == 'k') v *= 1000; break;
        case Unit::Seconds: if (u.empty() || u[0] == 'm') v /= 1000; break;
        case Unit::Pan:     v /= 100; if (! u.empty() && u[0] == 'l') v = -v; break;
        default: break;
    }
    norm = toNorm (float (v));
    return true;
}

namespace
{
struct Builder
{
    std::vector<ParamInfo> list;
    ParamInfo& add (std::string id, std::string name, float mn, float mx, float def, Unit unit = Unit::None, Curve c = Curve::Linear, float skew = 1)
    {
        ParamInfo p;
        p.id = std::move (id); p.name = std::move (name);
        p.min = mn; p.max = mx; p.def = def; p.unit = unit; p.curve = c; p.skew = skew;
        list.push_back (std::move (p));
        return list.back();
    }
    ParamInfo& level (std::string id, std::string name, float def) // linear gain, shown in percent
    {
        return add (std::move (id), std::move (name), 0, 1, def, Unit::Percent);
    }
};

std::vector<ParamInfo> build()
{
    Builder b;
    b.add ("master_volume", "Main Volume", -60, 6, -6, Unit::Decibels).skew = 1;
    assert (int (b.list.size()) == P::GlobalCount);

    for (int e = 0; e < P::numEnvs; ++e)
    {
        const std::string i = "env" + std::to_string (e + 1) + "_", n = "Env " + std::to_string (e + 1) + " ";
        b.add (i + "attack", n + "Attack", 0, 32, 0.0005f, Unit::Seconds, Curve::Power, 5);
        b.add (i + "hold", n + "Hold", 0, 32, 0, Unit::Seconds, Curve::Power, 5);
        b.add (i + "decay", n + "Decay", 0, 32, 1, Unit::Seconds, Curve::Power, 5);
        b.level (i + "sustain", n + "Sustain", 1);
        b.add (i + "release", n + "Release", 0, 32, 0.015f, Unit::Seconds, Curve::Power, 5);
    }
    assert (int (b.list.size()) == P::Count);
    return std::move (b.list);
}
}

const std::vector<ParamInfo>& registry()
{
    static const std::vector<ParamInfo> r = build();
    return r;
}

int findParam (std::string_view id)
{
    static const auto map = []
    {
        std::unordered_map<std::string_view, int> m;
        for (size_t i = 0; i < registry().size(); ++i) m.emplace (registry()[i].id, int (i));
        return m;
    }();
    const auto it = map.find (id);
    return it == map.end() ? -1 : it->second;
}
}
