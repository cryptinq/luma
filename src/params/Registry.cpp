#include "params/Registry.h"
#include "core/Number.h"
#include "params/Params.h"
#include "core/Filter.h"
#include "core/Score.h"
#include "core/Warp.h"
#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

namespace luma
{
float ParamInfo::toReal (float n) const noexcept
{
    n = n >= 0 ? std::min (n, 1.0f) : 0.0f; // also turns NaN into 0
    switch (curve)
    {
        case Curve::Linear:      return min + (max - min) * n;
        case Curve::Exponential: return min * same::exp (n * octaves);
        case Curve::Power:       return min + (max - min) * same::pow (n, skew);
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
        case Curve::Exponential: return same::log (r / min) / same::log (max / min);
        case Curve::Power:       return same::pow ((r - min) / (max - min), 1 / skew);
        default:                 return (r - min) / (max - min);
    }
}

static std::string format (const char* f, double v)
{
    const auto b = writeNumber (f, v);
    // "-0.0" reads as a mistake
    if (b[0] == '-' && b.find_first_of ("123456789") == std::string::npos) return b.substr (1);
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
        case Unit::Percent:   return format (min < 0 ? "%+.1f %%" : "%.1f %%", v * 100);
        case Unit::Hertz:     if (digits == 1) return format ("%.1f Hz", v);
                              return v >= 1000 ? format ("%.2f kHz", v / 1000) : v >= 100 ? format ("%.0f Hz", v) : v >= 10 ? format ("%.1f Hz", v) : format ("%.2f Hz", v);
        case Unit::Seconds:   return v >= 1 ? format ("%.2f s", v) : v >= 0.1f ? format ("%.0f ms", v * 1000) : format ("%.1f ms", v * 1000);
        case Unit::Gain:      return v <= 1.6e-5f ? "-inf dB" : format ("%.1f dB", 20 * same::log10 (v));
        case Unit::Bipolar:   return format ("%+.0f %%", v * 100);
        case Unit::Decibels:  return v <= -96 ? "-inf dB" : format ("%.1f dB", v);
        case Unit::Semitones: return format (curve == Curve::Integer ? "%+.0f st" : "%+.2f st", v);
        case Unit::Cents:     return format ("%+.1f ct", v);
        case Unit::Octaves:   return format ("%+.0f oct", v);
        case Unit::Degrees:   return format ("%.0f deg", v);
        case Unit::Pan:       return std::fabs (v) < 0.005f ? "C" : v < 0 ? format ("%.0f L", -v * 100) : format ("%.0f R", v * 100);
        case Unit::Ratio:     return format ("%.2f:1", v);
        case Unit::Bpm:       return format ("%.1f BPM", v);
        case Unit::Key:
        {
            static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int k = int (std::floor (v + 0.5f)), cents = int (std::lround ((v - float (k)) * 100));
            const auto n = std::string (names[(k % 12 + 12) % 12]) + std::to_string (int (std::floor (float (k) / 12)) - 2); // C3 is 60
            return cents == 0 ? n : n + format (" %+.0f ct", float (cents));
        }
        case Unit::None:      break;
    }
    return format (curve == Curve::Integer ? "%.0f" : "%.2f", v);
}

bool ParamInfo::parse (std::string_view in, float& norm, double bpm) const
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
    if ((unit == Unit::Decibels || unit == Unit::Gain) && s.rfind ("-inf", 0) == 0) { norm = 0; return true; }

    char* end = nullptr;
    if (unit == Unit::Key && s[0] >= 'a' && s[0] <= 'g')
    {
        static constexpr int semis[] = { 9, 11, 0, 2, 4, 5, 7 };
        size_t i = 1; int k = semis[s[0] - 'a'];
        if (i < s.size() && (s[i] == '#' || s[i] == 'b')) k += s[i++] == '#' ? 1 : -1;
        const char* rest = s.c_str() + i;
        const long octave = std::strtol (rest, &end, 10);
        if (end == rest || octave < -2 || octave > 8) return false;
        const double cents = readNumber (end, nullptr);
        norm = toNorm (float (k + 12 * (int (octave) + 2)) + float (std::isfinite (cents) ? cents / 100 : 0));
        return true;
    }
    double v = readNumber (s.c_str(), &end);
    if (end == s.c_str() || ! std::isfinite (v)) return false;
    std::string u = end;
    u.erase (0, u.find_first_not_of (' ') == std::string::npos ? u.size() : u.find_first_not_of (' '));
    if ((unit == Unit::Seconds || unit == Unit::Hertz) && ! u.empty() && (u[0] == '/' || u.rfind ("bar", 0) == 0))
    {
        double whole = v; // in whole notes
        if (u[0] == '/')
        {
            const char* rest = u.c_str() + 1;
            const double under = readNumber (rest, &end);
            if (end == rest || ! (under > 0)) return false;
            whole /= under;
            while (*end == ' ') ++end;
            if (*end == 't') whole *= 2.0 / 3;
            if (*end == 'd' || *end == '.') whole *= 1.5;
        }
        const double seconds = whole * 4 * 60 / bpm;
        if (! (seconds > 0)) return false;
        norm = toNorm (float (unit == Unit::Seconds ? seconds : 1 / seconds));
        return true;
    }
    switch (unit)
    {
        case Unit::Percent:
            if (! u.empty() && u[0] == 'd')
            {
                if (decibels <= 0) return false;
                v = same::pow (10, v / 20 / double (decibels));
                break;
            }
            v /= 100;
            break;
        case Unit::Bipolar: v /= 100; break;
        case Unit::Gain:    v = same::pow (10, v / 20); break;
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
        p.min = mn; p.max = mx; p.def = def; p.unit = unit; p.curve = c; p.skew = skew; p.octaves = c == Curve::Exponential ? same::log (mx / mn) : 0;
        list.push_back (std::move (p));
        return list.back();
    }
    ParamInfo& level (std::string id, std::string name, float def) // linear gain, shown in percent
    {
        return add (std::move (id), std::move (name), 0, 1, def, Unit::Percent);
    }
    // Switches and lists are not modulated, unless said otherwise.
    ParamInfo& toggle (std::string id, std::string name, bool def)
    {
        auto& p = add (std::move (id), std::move (name), 0, 1, def ? 1.f : 0.f, Unit::None, Curve::Toggle);
        p.modulatable = false;
        return p;
    }
    ParamInfo& integer (std::string id, std::string name, float mn, float mx, float def, Unit u = Unit::None)
    {
        auto& p = add (std::move (id), std::move (name), mn, mx, def, u, Curve::Integer);
        p.modulatable = false;
        return p;
    }
    ParamInfo& choice (std::string id, std::string name, std::vector<std::string> c, int def)
    {
        auto& p = add (std::move (id), std::move (name), 0, float (c.size() - 1), float (def), Unit::None, Curve::Choice);
        p.choices = std::move (c);
        p.modulatable = false;
        return p;
    }
};

std::vector<ParamInfo> build()
{
    Builder b;
    const auto voice = [&] (size_t from) { for (size_t i = from; i < b.list.size(); ++i) b.list[i].scope = Scope::Voice; };

    b.add ("master_volume", "Main Volume", 0, 1.4125375f, 0.7071068f, Unit::Gain, Curve::Power, 2);
    b.add ("main_tuning", "Main Tuning", -64, 64, 0, Unit::Semitones).scope = Scope::Voice;
    { auto& a4 = b.add ("a4", "A4", 380, 500, 440, Unit::Hertz); a4.modulatable = false; a4.digits = 1; }
    b.toggle ("mts_esp", "MTS-ESP", true);
    b.toggle ("mts_note_on", "MTS-ESP at Note-On Only", false);
    b.toggle ("mpe", "MPE", false);
    b.integer ("mpe_bend", "MPE Bend Range", 1, 96, 48, Unit::Semitones);
    { auto& amp = b.level ("amp", "Amp", 1); amp.scope = Scope::Voice; amp.decibels = 1; }
    b.choice ("quality", "Oversampling", { "1x", "2x", "4x" }, 1);
    b.choice ("offline_quality", "Offline Oversampling", { "Same", "1x", "2x", "4x" }, 0);
    b.integer ("polyphony", "Polyphony", 1, 32, 8);
    b.toggle ("mono", "Mono", false);
    b.toggle ("legato", "Legato", false);
    b.toggle ("same_note", "One Voice per Note", false);
    b.choice ("steal_priority", "Steal Priority", { "Quietest", "Newest", "Oldest", "Highest", "Lowest", "Velocity" }, 0);
    b.add ("porta_time", "Portamento", 0, 10, 0, Unit::Seconds, Curve::Power, 4).scope = Scope::Voice;
    b.add ("porta_curve", "Portamento Curve", -1, 1, 0.3f, Unit::Bipolar).scope = Scope::Voice;
    b.toggle ("porta_always", "Portamento Always", false);
    b.toggle ("porta_scaled", "Portamento Scaled", false);
    b.integer ("bend_up", "Bend Up", 0, 48, 2, Unit::Semitones);
    b.integer ("bend_down", "Bend Down", 0, 48, 2, Unit::Semitones);
    assert (int (b.list.size()) == P::GlobalCount);

    size_t from = b.list.size();
    for (int i = 0; i < P::numMacros; ++i) b.level ("macro" + std::to_string (i + 1), "Macro " + std::to_string (i + 1), 0);
    for (int i = 0; i < P::numRoutes; ++i)
        b.add ("matrix" + std::to_string (i + 1) + "_amount", "Matrix " + std::to_string (i + 1) + " Amount", -1, 1, 0, Unit::Percent);
    assert (int (b.list.size()) == P::envBase);

    for (int e = 0; e < P::numEnvs; ++e)
    {
        const std::string i = "env" + std::to_string (e + 1) + "_", n = "Env " + std::to_string (e + 1) + " ";
        b.add (i + "attack", n + "Attack", 0, 32, 0.0005f, Unit::Seconds, Curve::Power, 5);
        b.add (i + "hold", n + "Hold", 0, 32, 0, Unit::Seconds, Curve::Power, 5);
        b.add (i + "decay", n + "Decay", 0, 32, 1, Unit::Seconds, Curve::Power, 5);
        b.level (i + "sustain", n + "Sustain", 1).decibels = 1;
        b.add (i + "release", n + "Release", 0, 32, 0.015f, Unit::Seconds, Curve::Power, 5);
        b.add (i + "curve_attack", n + "Attack Curve", -1, 1, 0, Unit::Bipolar);
        b.add (i + "curve_decay", n + "Decay Curve", -1, 1, 0.5f, Unit::Bipolar);
        b.add (i + "curve_release", n + "Release Curve", -1, 1, 0.5f, Unit::Bipolar);
        b.toggle (i + "sync", n + "Tempo Sync", false);
        b.toggle (i + "legato_inverted", n + "Legato Inverted", false);
    }
    assert (int (b.list.size()) == P::lfoBase);

    const std::vector<std::string> divisions { "32 bar", "16 bar", "8 bar", "4 bar", "2 bar", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64", "1/128", "1/256" };
    for (int l = 0; l < P::numLfos; ++l)
    {
        const std::string i = "lfo" + std::to_string (l + 1) + "_", n = "LFO " + std::to_string (l + 1) + " ";
        b.choice (i + "mode", n + "Trigger", { "Free", "Retrigger", "Envelope" }, 0);
        b.toggle (i + "sync", n + "Tempo Sync", true);
        b.add (i + "rate", n + "Rate", 0.01f, 100, 1, Unit::Hertz, Curve::Exponential);
        b.choice (i + "division", n + "Division", divisions, 7).modulatable = true;
        b.toggle (i + "triplet", n + "Triplet", false);
        b.toggle (i + "dotted", n + "Dotted", false);
        b.toggle (i + "times_ten", n + "Rate x10", false);
        b.toggle (i + "host", n + "Host Anchor", true);
        b.add (i + "phase", n + "Phase", 0, 360, 0, Unit::Degrees);
        b.add (i + "rise", n + "Rise", 0, 20, 0, Unit::Seconds, Curve::Power, 4);
        b.add (i + "delay", n + "Delay", 0, 20, 0, Unit::Seconds, Curve::Power, 4);
        b.add (i + "smooth", n + "Smooth", 0, 2, 0, Unit::Seconds, Curve::Power, 4);
        b.choice (i + "direction", n + "Direction", { "Forward", "Reverse", "Ping-pong" }, 0);
        b.toggle (i + "mono", n + "Mono", false);
        b.choice (i + "type", n + "Type", { "Drawn", "Path", "Lorenz", "Rossler", "Sample & Hold" }, 0);
        b.toggle (i + "swing", n + "Follows Swing", true);
    }
    assert (int (b.list.size()) == P::oscBase);

    std::vector<std::string> warps;
    for (int m = 0; m < WarpMode::Count; ++m) warps.push_back (warpInfo (m).name);
    for (int o = 0; o < P::numOscs; ++o)
    {
        const std::string i = std::string ("osc_") + char ('a' + o) + "_", n = std::string ("Osc ") + char ('A' + o) + " ";
        b.toggle (i + "on", n + "On", o == 0);
        b.integer (i + "octave", n + "Octave", -4, 4, 0, Unit::Octaves).modulatable = true;
        b.integer (i + "semi", n + "Semitone", -12, 12, 0, Unit::Semitones).modulatable = true;
        b.add (i + "fine", n + "Fine", -100, 100, 0, Unit::Cents);
        b.add (i + "coarse", n + "Coarse", -64, 64, 0, Unit::Semitones);
        b.add (i + "phase", n + "Phase", 0, 360, 180, Unit::Degrees);
        b.level (i + "phase_random", n + "Phase Random", 1);
        b.choice (i + "phase_memory", n + "Phase Memory", { "Off", "Continue", "Per Voice" }, 0);
        b.level (i + "level", n + "Level", 0.75f).decibels = 2;
        b.add (i + "pan", n + "Pan", -1, 1, 0, Unit::Pan);
        b.toggle (i + "key_track", n + "Key Tracking", true);
        b.integer (i + "unison", n + "Unison", 1, 16, 1).modulatable = true;
        b.level (i + "detune", n + "Unison Detune", 0.25f);
        b.add (i + "detune_range", n + "Unison Range", 0.1f, 48, 2, Unit::Semitones, Curve::Exponential);
        b.level (i + "blend", n + "Unison Blend", 0.75f);
        b.level (i + "width", n + "Unison Width", 1);
        b.choice (i + "detune_law", n + "Unison Mode", { "Linear", "Super", "Exp", "Inv", "Random" }, 0);
        b.choice (i + "stack", n + "Unison Stack", { "Off", "12 (1x)", "12 (2x)", "12+7 (1x)", "12+7 (2x)", "Center -12", "Center -24" }, 0);
        b.level (i + "position_spread", n + "Unison Position Spread", 0);
        b.level (i + "position", n + "Table Position", 0);
        b.toggle (i + "smooth", n + "Smooth Position", false);
        b.choice (i + "route", n + "Route", { "Filters", "No Filter" }, 0);
        b.level (i + "balance", n + "Filter Balance", 0); // 0: filter 1, 50 %: both in full, 100 %: filter 2
        // Replaces octave and semitone: whole multiples of the note, for FM.
        b.choice (i + "tuning", n + "Tuning", { "Semitones", "Harmonics", "Ratio", "Steps" }, 0);
        b.integer (i + "harmonic", n + "Harmonic", 1, 32, 1).modulatable = true;
        b.integer (i + "ratio_up", n + "Ratio Numerator", 1, 32, 1).modulatable = true;
        b.integer (i + "ratio_down", n + "Ratio Denominator", 1, 32, 1).modulatable = true;
        for (int w = 1; w <= 2; ++w)
        {
            const std::string j = i + "warp" + std::to_string (w), m = n + "Warp " + std::to_string (w);
            b.choice (j + "_mode", m + " Mode", warps, 0);
            b.level (j + "_amount", m + " Amount", 0);
            b.level (j + "_var", m + " Var", 0.2f);
        }
        b.level (i + "warp_spread", n + "Unison Warp Spread", 0);

        b.choice (i + "type", n + "Type", { "Wavetable", "Sample", "Multisample", "Granular", "Spectral" }, 0);
        b.add (i + "speed", n + "Speed", -4, 4, 1, Unit::Bipolar);
        b.level (i + "start", n + "Start", 0);
        b.level (i + "end", n + "End", 1);
        b.level (i + "loop_start", n + "Loop Start", 0);
        b.level (i + "loop_end", n + "Loop End", 1);
        b.level (i + "loop_fade", n + "Loop Crossfade", 0.1f);
        b.choice (i + "loop", n + "Loop", { "One Shot", "Forward", "Backward", "Ping-Pong", "Tail" }, 0);
        b.toggle (i + "loop_exit", n + "Exit Loop on Release", false);
        b.add (i + "root", n + "Root Key", 0, 127, 60, Unit::Key);
        b.level (i + "start_random", n + "Start Random", 0);
        b.choice (i + "slicing", n + "Slicing", { "Off", "One per Key", "Single" }, 0);
        b.integer (i + "slice_key", n + "First Slice Key", 0, 120, 48, Unit::Key);
        b.toggle (i + "slice_to_end", n + "Play Slice to End", false);
        b.level (i + "slice", n + "Slice", 0);
        b.add (i + "timbre", n + "Timbre", -24, 24, 0, Unit::Semitones);
        b.level (i + "set_velocity", n + "Velocity Tracking", 1);
        b.toggle (i + "set_env", n + "Own Envelope", false);
        b.add (i + "set_delay", n + "Set Delay", 0, 10, 0, Unit::Seconds, Curve::Power, 4);
        b.add (i + "set_attack", n + "Set Attack", 0, 10, 0, Unit::Seconds, Curve::Power, 4);
        b.add (i + "set_hold", n + "Set Hold", 0, 10, 0, Unit::Seconds, Curve::Power, 4);
        b.add (i + "set_decay", n + "Set Decay", 0, 20, 1, Unit::Seconds, Curve::Power, 4);
        b.level (i + "set_sustain", n + "Set Sustain", 1);
        b.add (i + "set_release", n + "Set Release", 0, 20, 0.3f, Unit::Seconds, Curve::Power, 4);
        b.toggle (i + "bend_untracked", n + "Bend without Key Tracking", false);
        b.add (i + "offset", n + "Grain Offset", -1, 1, 0, Unit::Percent);
        b.add (i + "density", n + "Grain Density", 1, 256, 12, Unit::None, Curve::Exponential);
        b.add (i + "length", n + "Grain Length", 0.001f, 1, 0.08f, Unit::Seconds, Curve::Exponential);
        b.toggle (i + "length_track", n + "Grain Length Follows Key", false);
        b.choice (i + "window", n + "Grain Window", { "Hann", "Welch", "Gauss", "Blackman-Harris", "Triangle", "Trapezoid", "Decay", "Swell" }, 0);
        b.level (i + "window_amount", n + "Grain Window Amount", 0.5f);
        b.level (i + "backwards", n + "Backward Grains", 0);
        b.add (i + "random_offset", n + "Random Offset", 0, 2, 0.01f, Unit::Seconds, Curve::Power, 4);
        b.level (i + "random_length", n + "Random Length", 0);
        b.add (i + "random_pitch", n + "Random Pitch", 0, 24, 0, Unit::Semitones, Curve::Power, 3);
        b.level (i + "random_pan", n + "Random Pan", 0);
        b.level (i + "random_warp", n + "Random Warp", 0);
        b.add (i + "freq_low", n + "Lowest Frequency", 20, 20000, 20, Unit::Hertz, Curve::Exponential);
        b.add (i + "freq_high", n + "Highest Frequency", 20, 20000, 20000, Unit::Hertz, Curve::Exponential);
        b.add (i + "formant", n + "Formant Shift", -24, 24, 0, Unit::Semitones);
        b.toggle (i + "formant_keep", n + "Keep Formants", false);
        b.add (i + "transients", n + "Transients", 0, 2, 1, Unit::Percent);
    }
    assert (int (b.list.size()) == P::subBase);

    b.toggle ("sub_on", "Sub On", false);
    b.choice ("sub_shape", "Sub Shape", { "Sine", "Rounded", "Triangle", "Saw", "Square", "Pulse" }, 0).modulatable = true;
    b.integer ("sub_octave", "Sub Octave", -4, 4, -1, Unit::Octaves).modulatable = true;
    b.add ("sub_coarse", "Sub Coarse", -64, 64, 0, Unit::Semitones);
    b.add ("sub_phase", "Sub Phase", 0, 360, 0, Unit::Degrees);
    b.level ("sub_level", "Sub Level", 0.75f).decibels = 2;
    b.add ("sub_pan", "Sub Pan", -1, 1, 0, Unit::Pan);
    b.choice ("sub_route", "Sub Route", { "Filters", "No Filter" }, 0);
    b.level ("sub_balance", "Sub Filter Balance", 0);
    assert (int (b.list.size()) == P::noiseBase);

    b.toggle ("noise_on", "Noise On", false);
    b.toggle ("noise_loop", "Noise Loop", true);
    b.level ("noise_start", "Noise Start", 0);
    b.level ("noise_start_random", "Noise Start Random", 1);
    b.toggle ("noise_key_track", "Noise Key Tracking", false);
    b.add ("noise_coarse", "Noise Coarse", -64, 64, 0, Unit::Semitones);
    b.add ("noise_fine", "Noise Fine", -100, 100, 0, Unit::Cents);
    b.level ("noise_level", "Noise Level", 0.5f).decibels = 2;
    b.add ("noise_pan", "Noise Pan", -1, 1, 0, Unit::Pan);
    b.choice ("noise_route", "Noise Route", { "Filters", "No Filter" }, 0);
    b.level ("noise_balance", "Noise Filter Balance", 0);
    assert (int (b.list.size()) == P::filterBase);

    std::vector<std::string> types;
    for (auto& t : filterTypes()) types.push_back (t.name);
    for (int f = 0; f < P::numFilters; ++f)
    {
        const std::string i = "filter" + std::to_string (f + 1) + "_", n = "Filter " + std::to_string (f + 1) + " ";
        b.toggle (i + "on", n + "On", false);
        b.choice (i + "type", n + "Type", types, 3);
        b.add (i + "cutoff", n + "Cutoff", 8, 22000, 1000, Unit::Hertz, Curve::Exponential);
        b.level (i + "resonance", n + "Resonance", 0.1f);
        b.level (i + "drive", n + "Drive", 0);
        b.toggle (i + "clean", n + "Clean Drive", false);
        b.level (i + "var", n + "Var", 0.25f);
        b.level (i + "mix", n + "Mix", 1);
        b.add (i + "level", n + "Level", 0, 2, 1, Unit::Gain, Curve::Linear);
        b.add (i + "spread", n + "Stereo Offset", -48, 48, 0, Unit::Semitones);
        b.level (i + "key_track", n + "Key Tracking", 0);
        b.level (i + "y", n + "Y", 0.5f); // of the drawn filter, whose X is Var
    }
    b.toggle ("filter_series", "Filter 1 into Filter 2", false);
    b.integer ("vary_steps", "Variation Steps", 1, P::maxVarySteps, 1);
    for (int s = 0; s < P::maxVarySteps; ++s)
    {
        const std::string i = "vary" + std::to_string (s + 1) + "_", n = "Variation " + std::to_string (s + 1) + " ";
        b.add (i + "pan", n + "Pan", -1, 1, 0, Unit::Pan);
        b.add (i + "tune", n + "Tune", -100, 100, 0, Unit::Cents);
        b.add (i + "cutoff", n + "Cutoff", -48, 48, 0, Unit::Semitones);
        b.add (i + "time", n + "Envelope Time", -1, 1, 0, Unit::Percent); // two octaves of time each way
    }
    assert (int (b.list.size()) == P::fxBase);
    voice (from);

    for (int s = 0; s < P::numFxSlots; ++s)
    {
        const std::string i = "fx" + std::to_string (s + 1) + "_", n = "FX " + std::to_string (s + 1) + " ";
        b.toggle (i + "on", n + "On", true);
        b.level (i + "mix", n + "Mix", 1);
        for (int k = 1; k <= P::FxSlotParams - P::FxFirst; ++k) b.add (i + "p" + std::to_string (k), n + "Parameter " + std::to_string (k), 0, 1, 0);
    }

    from = b.list.size();
    static const char* const strips[][2] = { { "osc_a", "Osc A" }, { "osc_b", "Osc B" }, { "osc_c", "Osc C" }, { "sub", "Sub" }, { "noise", "Noise" }, { "filter1", "Filter 1" }, { "filter2", "Filter 2" } };
    static_assert (std::size (strips) == P::numStrips);
    for (auto& [id, name] : strips)
    {
        const std::string i = std::string (id) + "_", n = std::string (name) + " ";
        b.choice (i + "out", n + "Output", { "Main", "Bus 1", "Bus 2", "Direct", "None" }, 0);
        b.level (i + "bus1", n + "to Bus 1", 0).decibels = 2; b.level (i + "bus2", n + "to Bus 2", 0).decibels = 2;
        b.toggle (i + "mute", n + "Mute", false);
        b.level (i + "amount", n + "Output Amount", 1).decibels = 2; b.level (i + "direct", n + "to Direct", 0).decibels = 2;
    }
    for (int f = 0; f < P::numFilters; ++f) b.add ("filter" + std::to_string (f + 1) + "_pan", "Filter " + std::to_string (f + 1) + " Pan", -1, 1, 0, Unit::Pan);
    voice (from);
    static const char* const mixes[][2] = { { "main", "Main" }, { "bus1", "Bus 1" }, { "bus2", "Bus 2" }, { "direct", "Direct" } };
    for (auto& [id, name] : mixes)
    {
        const std::string i = std::string (id) + "_", n = std::string (name) + " ";
        b.add (i + "level", n + "Level", 0, 2, 1, Unit::Gain, Curve::Power, 2);
        b.add (i + "pan", n + "Pan", -1, 1, 0, Unit::Pan);
        b.toggle (i + "mute", n + "Mute", false);
    }
    b.choice ("bus1_out", "Bus 1 Output", { "Main", "Main Effects", "Bus 2", "Direct" }, 0);
    b.choice ("bus2_out", "Bus 2 Output", { "Main", "Main Effects", "Bus 1", "Direct" }, 0);
    assert (int (b.list.size()) == P::arpBase);

    // Where a launch waits for: nothing, or the next line of this grid.
    const std::vector<std::string> launches { "Off", "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bar", "4 bar" };
    std::vector<std::string> slots, octaves { "Off" }, kinds;
    for (int i = 1; i <= P::numArps; ++i) slots.push_back (std::to_string (i));
    for (int o = -2; o <= 7; ++o) octaves.push_back ("C" + std::to_string (o));
    for (auto& x : scales()) kinds.push_back (x.name);
    for (int a = 0; a < P::numArps; ++a)
    {
        const std::string i = "arp" + std::to_string (a + 1) + "_", n = "Arp " + std::to_string (a + 1) + " ";
        b.choice (i + "shape", n + "Shape", { "Up", "Down", "Up-Down", "Up-Down (repeat)", "Converge", "Diverge", "Random", "Random (no repeat)", "Chord", "As Played", "Pattern" }, 0);
        b.toggle (i + "sync", n + "Tempo Sync", true);
        b.add (i + "rate", n + "Rate", 0.1f, 100, 8, Unit::Hertz, Curve::Exponential);
        b.choice (i + "division", n + "Division", divisions, 9).modulatable = true;
        b.toggle (i + "triplet", n + "Triplet", false);
        b.toggle (i + "dotted", n + "Dotted", false);
        b.add (i + "gate", n + "Gate", 0.01f, 2, 0.8f, Unit::Percent);
        b.level (i + "chance", n + "Chance", 1);
        b.integer (i + "offset", n + "Offset", 0, 16, 0).modulatable = true;
        b.integer (i + "repeats", n + "Repeats", 0, 16, 0).modulatable = true; // 0: for ever
        b.integer (i + "shift", n + "Transpose", -24, 24, 12, Unit::Semitones).modulatable = true;
        b.integer (i + "range", n + "Range", 1, 8, 1).modulatable = true;
        b.choice (i + "range_shape", n + "Range Shape", { "Up", "Down", "Up-Down", "Random" }, 0);
        b.add (i + "velocity_time", n + "Velocity Time", 0, 20, 0, Unit::Seconds, Curve::Power, 4); // 0: as played
        b.level (i + "velocity_target", n + "Velocity Target", 0.5f);
        b.choice (i + "restart", n + "Restart", { "Song", "First Note", "Each Note" }, 0);
        b.choice (i + "every", n + "Restart Every", { "Off", "1/4", "1/2", "1 bar", "2 bar", "4 bar", "8 bar" }, 0);
    }
    b.toggle ("arp_on", "Arpeggiator On", false);
    b.choice ("arp_slot", "Arpeggiator Slot", slots, 0);
    b.toggle ("arp_latch", "Arpeggiator Latch", false);
    b.choice ("arp_octave", "Arpeggiator Trigger Octave", octaves, 0);
    b.choice ("arp_launch", "Arpeggiator Launch", launches, 0);
    b.toggle ("arp_launch_restart", "Arpeggiator Launch Restarts", false);
    b.integer ("arp_key_low", "Arpeggiator Lowest Key", 0, 127, 0, Unit::Key);
    b.integer ("arp_key_high", "Arpeggiator Highest Key", 0, 127, 127, Unit::Key);
    b.integer ("arp_velocity_low", "Arpeggiator Lowest Velocity", 1, 127, 1);
    b.integer ("arp_velocity_high", "Arpeggiator Highest Velocity", 1, 127, 127);
    assert (int (b.list.size()) == P::clipBase);

    for (int c = 0; c < P::numClips; ++c)
    {
        const std::string i = "clip" + std::to_string (c + 1) + "_", n = "Clip " + std::to_string (c + 1) + " ";
        b.choice (i + "rate", n + "Rate", { "1/8", "1/4", "1/2", "2/3", "3/4", "1", "4/3", "3/2", "2", "4", "8" }, 5).modulatable = true;
        b.integer (i + "shift", n + "Transpose", -24, 24, 0, Unit::Semitones).modulatable = true;
        b.choice (i + "mode", n + "Mode", { "Loop", "Once", "Random Slices" }, 0);
        b.choice (i + "slice", n + "Slice", { "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bar", "4 bar" }, 2);
        b.choice (i + "launch", n + "Launch", launches, 5);
        b.toggle (i + "from_start", n + "Starts from its Beginning", true);
        b.toggle (i + "follow", n + "Played by Notes", false);
        b.toggle (i + "velocity", n + "Follows Velocity", false);
        b.toggle (i + "gate", n + "Stops with the Note", false);
    }
    b.choice ("clip_slot", "Clip Slot", slots, 0);
    b.choice ("clip_octave", "Clip Trigger Octave", octaves, 0);
    b.choice ("midi_out", "MIDI Output", { "Off", "Clips", "All" }, 0);
    b.integer ("transpose", "Keyboard Transpose", -24, 24, 0, Unit::Semitones);
    b.choice ("scale_root", "Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0);
    b.choice ("scale", "Scale", kinds, 0);
    b.toggle ("scale_in", "Scale on Incoming Notes", true);
    b.toggle ("scale_out", "Scale on Arpeggiator and Clips", true);
    b.level ("swing", "Swing", 0);
    b.choice ("swing_unit", "Swing Unit", { "1/8", "1/16", "1/32" }, 1);
    from = b.list.size();
    for (int o = 0; o < P::numOscs; ++o)
    {
        const std::string i = std::string ("osc_") + char ('a' + o) + "_", n = std::string ("Osc ") + char ('A' + o) + " ";
        b.integer (i + "key_low", n + "Lowest Key", 0, 127, 0, Unit::Key);
        b.integer (i + "key_high", n + "Highest Key", 0, 127, 127, Unit::Key);
        b.integer (i + "velocity_low", n + "Lowest Velocity", 1, 127, 1);
        b.integer (i + "velocity_high", n + "Highest Velocity", 1, 127, 127);
    }
    voice (from);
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
