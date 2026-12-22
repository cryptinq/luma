#include "core/FxParts.h"
#include <cassert>

namespace houle
{
const std::vector<std::string>& fxDivisions()
{
    static const std::vector<std::string> names { "8 bar", "4 bar", "2 bar", "1 bar", "1/2d", "1/2", "1/2t", "1/4d", "1/4", "1/4t", "1/8d", "1/8", "1/8t", "1/16d", "1/16", "1/16t", "1/32", "1/32t", "1/64" };
    return names;
}
double fxDivisionBeats (int i) noexcept
{
    static constexpr double beats[] = { 32, 16, 8, 4, 3, 2, 4.0 / 3, 1.5, 1, 2.0 / 3, 0.75, 0.5, 1.0 / 3, 0.375, 0.25, 1.0 / 6, 0.125, 1.0 / 12, 0.0625 };
    return beats[clamp (i, 0, int (std::size (beats)) - 1)];
}

namespace
{
struct List
{
    std::vector<ParamInfo> all;
    ParamInfo& add (const char* id, const char* name, float mn, float mx, float def, Unit unit = Unit::None, Curve c = Curve::Linear, float skew = 1)
    {
        ParamInfo p;
        p.id = id; p.name = name; p.min = mn; p.max = mx; p.def = def; p.unit = unit; p.curve = c; p.skew = skew; p.octaves = c == Curve::Exponential ? std::log (mx / mn) : 0;
        all.push_back (std::move (p));
        return all.back();
    }
    List& level (const char* id, const char* name, float def) { add (id, name, 0, 1, def, Unit::Percent); return *this; }
    List& bipolar (const char* id, const char* name, float def) { add (id, name, -1, 1, def, Unit::Bipolar); return *this; }
    List& hertz (const char* id, const char* name, float mn, float mx, float def) { add (id, name, mn, mx, def, Unit::Hertz, Curve::Exponential); return *this; }
    List& decibels (const char* id, const char* name, float mn, float mx, float def) { add (id, name, mn, mx, def, Unit::Decibels); return *this; }
    // From nothing at all: most of the course is for what is heard.
    List& fader (const char* id, const char* name, float mx) { add (id, name, -96, mx, 0, Unit::Decibels, Curve::Power, 0.4f); return *this; }
    List& q (const char* id, const char* name, float def) { add (id, name, 0.1f, 20, def, Unit::None, Curve::Exponential); return *this; }
    List& seconds (const char* id, const char* name, float mn, float mx, float def) { add (id, name, mn, mx, def, Unit::Seconds, mn > 0 ? Curve::Exponential : Curve::Power, 3); return *this; }
    List& toggle (const char* id, const char* name, bool def) { add (id, name, 0, 1, def, Unit::None, Curve::Toggle).modulatable = false; return *this; }
    List& integer (const char* id, const char* name, float mn, float mx, float def) { add (id, name, mn, mx, def, Unit::None, Curve::Integer); return *this; }
    List& choice (const char* id, const char* name, std::vector<std::string> c, int def, bool modulatable = false)
    {
        auto& p = add (id, name, 0, float (c.size() - 1), float (def), Unit::None, Curve::Choice);
        p.choices = std::move (c); p.modulatable = modulatable;
        return *this;
    }
    List& tempo (float hz, int division) { return toggle ("sync", "Sync", false).hertz ("rate", "Rate", 0.01f, 20, hz).choice ("division", "Division", fxDivisions(), division, true); }
};

std::vector<FxType> build()
{
    const auto mix = [] (float def) { return List().level ("mix", "Mix", def).all[0]; };
    std::vector<FxType> t;
    t.push_back ({ "distortion", "Distortion", mix (1), List()
        .choice ("shape", "Shape", { "Tube", "Soft", "Hard", "Diode 1", "Diode 2", "Fold", "Sine Fold", "Zero-square", "Downsample", "Lopsided", "Rectify", "Sine Shaper", "Overdrive", "Drawn", "Drawn (two curves)" }, 0)
        .level ("drive", "Drive", 0.3f).bipolar ("offset", "Offset", 0).level ("blend", "Curve Blend", 0)
        .choice ("filter", "Filter", { "Off", "Before", "After" }, 0).hertz ("frequency", "Frequency", 20, 20000, 1000).q ("q", "Q", 0.707f).level ("mode", "Filter Mode", 0).decibels ("level", "Level", -24, 24, 0).all });
    {
        List l; l.tempo (0.2f, 3).level ("depth", "Depth", 0.6f).bipolar ("feedback", "Feedback", 0.5f);
        l.add ("phase", "Stereo Phase", 0, 360, 90, Unit::Degrees);
        t.push_back ({ "flanger", "Flanger", mix (0.5f), l.all });
    }
    {
        List l; l.tempo (0.2f, 3).level ("depth", "Depth", 0.6f).bipolar ("feedback", "Feedback", 0.4f);
        l.add ("phase", "Stereo Phase", 0, 360, 90, Unit::Degrees);
        l.hertz ("frequency", "Frequency", 40, 16000, 800).integer ("stages", "Stages", 2, 16, 6);
        t.push_back ({ "phaser", "Phaser", mix (0.5f), l.all });
    }
    t.push_back ({ "chorus", "Chorus", mix (0.5f), List().tempo (0.5f, 3).seconds ("delay1", "Delay 1", 0.0005f, 0.03f, 0.007f).seconds ("delay2", "Delay 2", 0.0005f, 0.03f, 0.011f)
        .level ("depth", "Depth", 0.4f).bipolar ("feedback", "Feedback", 0).hertz ("filter", "Low-pass", 100, 20000, 12000).all });
    {
        const std::vector<std::string> echoes (fxDivisions().begin() + delayDivisions, fxDivisions().end());
        List l; l.toggle ("sync", "Sync", true).seconds ("left", "Left Time", 0.001f, 4, 0.375f).seconds ("right", "Right Time", 0.001f, 4, 0.5f)
            .choice ("division_left", "Left Division", echoes, 7, true).choice ("division_right", "Right Division", echoes, 5, true);
        l.add ("offset_left", "Left Offset", 0.5f, 1.5f, 1, Unit::Percent); l.add ("offset_right", "Right Offset", 0.5f, 1.5f, 1, Unit::Percent);
        l.toggle ("link", "Link", false).level ("feedback", "Feedback", 0.4f).hertz ("frequency", "Frequency", 40, 18000, 1000).q ("q", "Q", 0.3f)
            .choice ("mode", "Mode", { "Normal", "Ping-pong", "Tap then Delay" }, 0).toggle ("hq", "HQ", true);
        t.push_back ({ "delay", "Delay", mix (0.25f), l.all });
    }
    {
        List l; l.decibels ("threshold", "Threshold", -60, 0, -18);
        l.add ("ratio", "Ratio", 1, 100, 4, Unit::Ratio, Curve::Exponential);
        l.seconds ("attack", "Attack", 0.0001f, 1, 0.01f).seconds ("release", "Release", 0.001f, 3, 0.1f).decibels ("gain", "Gain", 0, 30, 0).toggle ("bands", "Three Bands", false)
            .decibels ("low", "Low Gain", -24, 24, 0).decibels ("mid", "Mid Gain", -24, 24, 0).decibels ("high", "High Gain", -24, 24, 0).level ("up", "Upward", 0.5f)
            .hertz ("split1", "Low Split", 40, 1000, 120).hertz ("split2", "High Split", 1000, 12000, 2500);
        t.push_back ({ "compressor", "Compressor", mix (1), l.all });
    }
    t.push_back ({ "reverb", "Reverb", mix (0.25f), List().choice ("kind", "Character", { "Plate", "Hall", "Vintage", "Abyss", "Fog" }, 0).level ("size", "Size", 0.5f).seconds ("decay", "Decay", 0.1f, 30, 2.5f)
        .seconds ("predelay", "Pre-delay", 0, 0.5f, 0.01f).hertz ("low_cut", "Low Cut", 10, 2000, 80).hertz ("high_cut", "High Cut", 500, 20000, 12000).level ("damping", "Damping", 0.4f)
        .level ("width", "Width", 1).level ("depth", "Modulation", 0.3f).hertz ("rate", "Modulation Rate", 0.05f, 5, 0.6f).all });
    t.push_back ({ "eq", "EQ", mix (1), List().choice ("low_kind", "Low Type", { "Shelf", "Bell", "High-pass" }, 0).hertz ("low_frequency", "Low Frequency", 20, 20000, 200).q ("low_q", "Low Q", 0.707f).decibels ("low_gain", "Low Gain", -24, 24, 0)
        .choice ("high_kind", "High Type", { "Shelf", "Bell", "Low-pass" }, 0).hertz ("high_frequency", "High Frequency", 20, 20000, 3000).q ("high_q", "High Q", 0.707f).decibels ("high_gain", "High Gain", -24, 24, 0).all });
    {
        std::vector<std::string> names; for (auto& f : filterTypes()) names.push_back (f.name);
        List l; l.choice ("type", "Type", names, 3); l.add ("cutoff", "Cutoff", 8, 22000, 1000, Unit::Hertz, Curve::Exponential);
        l.level ("resonance", "Resonance", 0.1f).level ("drive", "Drive", 0).toggle ("clean", "Clean Drive", false).level ("var", "Var", 0.25f);
        l.add ("spread", "Stereo Offset", -48, 48, 0, Unit::Semitones); l.add ("level", "Level", 0, 2, 1, Unit::Gain); l.level ("y", "Y", 0.5f);
        t.push_back ({ "filter", "Filter", mix (1), l.all });
    }
    t.push_back ({ "swarm", "Swarm", mix (1), List().integer ("voices", "Voices", 0, 7, 4).hertz ("rate", "Rate", 0.05f, 20, 1).level ("detune", "Detune", 0.25f).toggle ("retrigger", "Retrigger", false).level ("chorus_mix", "Chorus Mix", 0.5f)
        .level ("size", "Widener Size", 0.4f).level ("wide_mix", "Widener Mix", 0).all });
    {
        const std::vector<std::string> echoes (fxDivisions().begin() + delayDivisions, fxDivisions().end());
        List l; l.bipolar ("shift", "Shift", 0.25f).hertz ("range", "Range", 1, 5000, 400).level ("bands", "Down > Up", 1).level ("spread", "Stereo Spread", 0)
            .toggle ("sync", "Sync", false).seconds ("time", "Time", 0.001f, 2, 0.12f).choice ("division", "Division", echoes, 8, true).level ("feedback", "Feedback", 0).toggle ("retrigger", "Retrigger", false).decibels ("level", "Level", -24, 24, 0);
        t.push_back ({ "shifter", "Shifter", mix (1), l.all });
    }
    {
        List l; l.seconds ("predelay", "Pre-delay", 0, 0.5f, 0);
        l.add ("length", "Length", 0.02f, 1, 1, Unit::Percent);
        l.hertz ("low_cut", "Low Cut", 10, 2000, 20).hertz ("high_cut", "High Cut", 500, 20000, 20000).decibels ("gain", "Gain", -36, 24, 0);
        t.push_back ({ "convolution", "Convolution", mix (0.35f), l.all });
    }
    {
        List l; l.fader ("gain", "Gain", 24);
        l.add ("pan", "Pan", -1, 1, 0, Unit::Pan); l.add ("width", "Width", 0, 2, 1, Unit::Percent);
        l.toggle ("mono", "Mono Bass", false).hertz ("mono_frequency", "Mono Below", 40, 1000, 150).toggle ("invert_left", "Invert Left", false).toggle ("invert_right", "Invert Right", false).toggle ("swap", "Swap Sides", false)
            .toggle ("dc", "DC Filter", false).hertz ("low_cut", "Low Cut", 20, 20000, 20).hertz ("high_cut", "High Cut", 20, 20000, 20000);
        t.push_back ({ "utility", "Utility", mix (1), l.all });
    }
    const auto gains = [] (List& l, std::initializer_list<std::array<const char*, 2>> names) -> List& { for (auto& [id, name] : names) l.fader (id, name, 12); return l.decibels ("level", "Level", -24, 24, 0); };
    { List l; l.hertz ("split", "Split", 40, 16000, 300); t.push_back ({ "split_low_high", "Low / High", mix (1), gains (l, { { "low", "Low Gain" }, { "high", "High Gain" } }).all }); }
    { List l; l.hertz ("split1", "Low Split", 40, 16000, 200).hertz ("split2", "High Split", 40, 16000, 2500); t.push_back ({ "split_three", "Low / Mid / High", mix (1), gains (l, { { "low", "Low Gain" }, { "mid", "Mid Gain" }, { "high", "High Gain" } }).all }); }
    { List l; t.push_back ({ "split_mid_side", "Mid / Side", mix (1), gains (l, { { "mid", "Mid Gain" }, { "side", "Side Gain" } }).all }); }
    for (auto& x : t) { assert (int (x.params.size()) <= kFxParams); (void) x; }
    assert (int (t.size()) == FxKind::Count);
    return t;
}
}
const std::vector<FxType>& fxTypes() { static const auto t = build(); return t; }
int findFxType (const std::string& id) { const auto& t = fxTypes(); for (size_t i = 0; i < t.size(); ++i) if (id == t[i].id) return int (i); return -1; }

std::unique_ptr<Effect> makeEffect (int type)
{
    switch (type)
    {
        case FxKind::Drive: return makeDrive();
        case FxKind::Flanger: return makeFlanger();
        case FxKind::Phaser: return makePhaser();
        case FxKind::Chorus: return makeChorus();
        case FxKind::Delay: return makeDelay();
        case FxKind::Compressor: return makeCompressor();
        case FxKind::Reverb: return makeReverb();
        case FxKind::Eq: return makeEq();
        case FxKind::Filter: return makeFxFilter();
        case FxKind::Swarm: return makeSwarm();
        case FxKind::Shifter: return makeShifter();
        case FxKind::Convolution: return makeConvolution();
        case FxKind::Utility: return makeUtility();
        case FxKind::SplitLowHigh: return makeSplitter (2, false);
        case FxKind::SplitThree: return makeSplitter (3, false);
        case FxKind::SplitMidSide: return makeSplitter (2, true);
        default: return {};
    }
}

void Effect::step (const float* p, float mix, int n, const FxClock& c, const FxCurves* curves) noexcept
{
    design (p, mix, n, c, curves);
    if (mixing == Mixing::Linear) { dry.to (1 - mix, n, fresh); wet.to (mix, n, fresh); }
    if (mixing == Mixing::Send) { dry.to (std::min (1.0f, 2 - 2 * mix), n, fresh); wet.to (std::min (1.0f, 2 * mix), n, fresh); }
    fresh = false;
}

const char* fxLaneName (int type, int lane)
{
    static const char* const names[][kLanes] = { { "Low", "High", "" }, { "Low", "Mid", "High" }, { "Mid", "Side", "" } };
    return names[type == FxKind::SplitThree ? 1 : type == FxKind::SplitMidSide ? 2 : 0][clamp (lane, 0, kLanes - 1)];
}

void Effect::split (const float* l, const float* r, Lanes& to, int n) noexcept
{
    float top = 0;
    for (int i = 0; i < n; ++i) top = std::max (top, std::max (std::fabs (l[i]), std::fabs (r[i])));
    loud = top > 1e-6f ? 0 : loud + n;
    divide (l, r, to, n);
}

void Effect::process (float* l, float* r, int n) noexcept
{
    float x[2][kTick], top = 0;
    std::copy (l, l + n, x[0]); std::copy (r, r + n, x[1]);
    for (int i = 0; i < n; ++i) top = std::max (top, std::max (std::fabs (l[i]), std::fabs (r[i])));
    loud = top > 1e-6f ? 0 : loud + n;
    render (l, r, n);
    if (mixing == Mixing::Own) return;
    for (int i = 0; i < n; ++i) { const float a = dry.next(), b = wet.next(); l[i] = x[0][i] * a + l[i] * b; r[i] = x[1][i] * a + r[i] * b; }
}
}
