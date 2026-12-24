#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include <functional>
#include <random>
using namespace luma;
using namespace luma::FxP;
using Values = std::vector<std::pair<int, float>>; // position, real value

// One effect on its own, on a given sound.
static Rendered through (int type, const Values& set, const std::vector<float>& l, const std::vector<float>& r, double rate = 48000, float mix = 1, FxClock clock = {}, const FxCurves* curves = nullptr)
{
    auto fx = makeEffect (type);
    fx->prepare (rate);
    std::array<float, kFxParams> v {};
    const auto& info = fxTypes()[size_t (type)].params;
    for (size_t i = 0; i < info.size(); ++i) v[i] = info[i].def;
    for (auto& [k, x] : set) v[size_t (k)] = x;
    Rendered y { l, r };
    const AudioThreadScope watched;
    for (size_t i = 0; i < l.size(); i += kTick)
    {
        const int n = int (std::min (size_t (kTick), l.size() - i));
        clock.ppq += n / rate * clock.bpm / 60;
        fx->step (v.data(), mix, n, clock, curves);
        if (fx->lanes() == 0) { fx->process (y.l.data() + i, y.r.data() + i, n); continue; }
        Effect::Lanes lanes; // with nothing in them
        fx->split (y.l.data() + i, y.r.data() + i, lanes, n); fx->join (lanes, y.l.data() + i, y.r.data() + i, n);
    }
    return y;
}
static std::vector<float> sine (double hz, double seconds, float level = 0.5f, double rate = 48000)
{
    std::vector<float> x (size_t (seconds * rate));
    for (size_t i = 0; i < x.size(); ++i) x[i] = level * float (std::sin (2 * kPi * hz * double (i) / rate));
    return x;
}
static std::vector<float> impulse (double seconds, double rate = 48000) { std::vector<float> x (size_t (seconds * rate)); x[0] = 1; return x; }
static double gainAt (const std::vector<float>& h, double hz, double rate = 48000)
{
    double a = 0, b = 0;
    for (size_t i = 0; i < h.size(); ++i) { a += double (h[i]) * std::cos (2 * kPi * hz * double (i) / rate); b += double (h[i]) * std::sin (2 * kPi * hz * double (i) / rate); }
    return analysis::db (std::hypot (a, b));
}
// Puts modules in the main rack, with their usual settings.
static void load (Engine& e, Patch& p, const std::vector<int>& types)
{
    p.fx = {};
    for (size_t i = 0; i < types.size(); ++i) { p.fx.slots[i].type = types[i]; p.fx.racks[0].push_back (int (i)); }
    e.setPatch (p);
    for (size_t i = 0; i < types.size(); ++i)
        for (int k = 0; k < P::FxSlotParams; ++k) { const int d = P::fx (int (i), k); e.setParam (d, e.info (d).defaultNorm()); }
}
static void put (Engine& e, int slot, int k, float real) { const int d = P::fx (slot, P::FxFirst + k); e.setParam (d, e.info (d).toNorm (real)); }
static const char* fxName (int t) { return fxTypes()[size_t (t)].id; }

TEST_CASE ("alias_drive", "[quick]")
{
    // tanh, gain 4, a saw at 880 Hz made of its harmonics below 24 kHz.
    std::vector<float> saw (131072);
    for (size_t i = 0; i < saw.size(); ++i)
        for (int h = 1; h * 880 < 24000; ++h) saw[i] += float (std::sin (2 * kPi * std::fmod (880.0 * h * double (i) / 48000, 1.0)) / h * (2 / kPi) * 0.8);
    const auto y = through (FxKind::Drive, { { DriveShape, 1 }, { DriveAmount, 1.0f / 3 } }, saw, saw);
    const auto worst = analysis::worstInharmonic (analysis::spectrum (y.l.data() + 65536, 65536), 48000, 880, 18000);
    CAPTURE (worst.frequency);
    measure ("alias_drive", worst.db, "<=", -60, "dB");
}

TEST_CASE ("click_effects: added, moved, removed and switched while playing", "[quick]")
{
    // Fourth difference: a low sine leaves almost nothing, a click stands out.
    const auto top = [] (const std::function<void (Engine&, Patch&, int)>& at)
    {
        Engine e;
        Patch p;
        set (e, "osc_a_phase_random", 0); set (e, "osc_a_position", 0); set (e, "osc_a_level", 0.4f);
        std::vector<float> l (96000), r (96000);
        e.prepare (48000);
        const MidiEvent on { 0, 0x90, 45, 100 };
        for (int b = 0; b < 750; ++b) { at (e, p, b); { const AudioThreadScope watch; e.process (l.data() + b * 128, r.data() + b * 128, 128, &on, b == 0, {}); } }
        double m = 0;
        for (size_t i = 4804; i < l.size(); ++i) m = std::max (m, std::fabs (double (l[i]) - 4.0 * l[i - 1] + 6.0 * l[i - 2] - 4.0 * l[i - 3] + l[i - 4]));
        return analysis::db (m);
    };
    double worst = -300;
    std::string where;
    const auto look = [&] (const std::string& name, double steady, double moved)
    {
        CAPTURE (name, steady, moved);
        if (std::getenv ("LUMA_VERBOSE")) std::printf ("%-28s %7.1f %7.1f\n", name.c_str(), steady, moved);
        if (steady < -70) { if (moved > worst) { worst = moved; where = name; } }
        else CHECK (moved < steady + 6);
    };
    // Gentle settings, so that what remains is the change itself.
    const auto calm = [] (Engine& e, int slot, int type)
    {
        if (type == FxKind::Drive) { put (e, slot, DriveShape, 1); put (e, slot, DriveAmount, 0.1f); }
        if (type == FxKind::Filter) put (e, slot, FxFltCutoff, 3000);
    };
    for (int t = 0; t < FxKind::Count; ++t)
    {
        const std::string n = fxName (t);
        const double steady = top ([&] (Engine& e, Patch& p, int b) { if (b == 0) { load (e, p, { t }); calm (e, 0, t); } });
        look ("switch " + n, steady, top ([&] (Engine& e, Patch& p, int b) { if (b == 0) { load (e, p, { t }); calm (e, 0, t); } if (b % 40 == 20) e.setParam (P::fx (0, P::FxOn), b % 80 == 20 ? 0.0f : 1.0f); }));
        look ("mix " + n, steady, top ([&] (Engine& e, Patch& p, int b) { if (b == 0) { load (e, p, { t }); calm (e, 0, t); } if (b % 40 == 20) e.setParam (P::fx (0, P::FxMix), b % 80 == 20 ? 0.2f : 0.8f); }));
        look ("add " + n, steady, top ([&] (Engine& e, Patch& p, int b)
        {
            if (b == 0) load (e, p, {});
            if (b % 80 == 20) { load (e, p, { t }); calm (e, 0, t); }
            if (b % 80 == 60) load (e, p, {});
        }));
        look ("replace " + n, steady, top ([&] (Engine& e, Patch& p, int b)
        {
            const int other = t == FxKind::Eq ? FxKind::Compressor : FxKind::Eq;
            if (b % 80 == 0) { load (e, p, { other }); calm (e, 0, other); }
            if (b % 80 == 40) { load (e, p, { t }); calm (e, 0, t); }
        }));
    }
    const std::vector<int> all { FxKind::Drive, FxKind::Chorus, FxKind::Delay, FxKind::Eq, FxKind::Compressor, FxKind::Reverb };
    const auto start = [&] (Engine& e, Patch& p) { load (e, p, all); calm (e, 0, FxKind::Drive); };
    const double steady = top ([&] (Engine& e, Patch& p, int b) { if (b == 0) start (e, p); });
    look ("move", steady, top ([&] (Engine& e, Patch& p, int b)
    {
        if (b == 0) start (e, p);
        if (b % 40 == 20) { auto& r = p.fx.racks[0]; std::rotate (r.begin(), r.begin() + 1 + b / 40 % 5, r.end()); e.setPatch (p); }
    }));
    look ("move quickly", steady, top ([&] (Engine& e, Patch& p, int b) // before the last change is over
    {
        if (b == 0) start (e, p);
        if (b > 20 && b < 600 && b % 2 == 0) { auto& r = p.fx.racks[0]; std::swap (r[size_t (b / 2 % 5)], r[size_t (b / 2 % 5) + 1]); e.setPatch (p); }
    }));
    // Changes of mode inside the modules.
    const auto modes = [&] (int type, int k, float a, float b2, Values more = {})
    {
        const auto play = [&] (float x, float y) { return top ([&] (Engine& e, Patch& p, int b) { if (b == 0) { load (e, p, { type }); calm (e, 0, type); for (auto& [i, v] : more) put (e, 0, i, v); put (e, 0, k, x); } if (b % 40 == 20) put (e, 0, k, b % 80 == 20 ? y : x); }); };
        look (std::string (fxName (type)) + " " + fxTypes()[size_t (type)].params[size_t (k)].id, std::max (play (a, a), play (b2, b2)), play (a, b2));
    };
    modes (FxKind::Drive, DriveShape, 1, 0); modes (FxKind::Drive, DriveFilter, 0, 1); modes (FxKind::Drive, DriveFilter, 1, 2);
    modes (FxKind::Delay, DelayMode, 0, 1); modes (FxKind::Delay, DelayMode, 1, 2); modes (FxKind::Delay, DelayHq, 0, 1);
    modes (FxKind::Compressor, CompBands, 0, 1); modes (FxKind::Phaser, PhaserStages, 4, 7); modes (FxKind::Swarm, SwarmVoices, 2, 6);
    for (int k = 0; k < 4; ++k) modes (FxKind::Reverb, ReverbKind, float (k), float (k + 1));
    for (int k = 0; k < 2; ++k) { modes (FxKind::Eq, EqLowKind, float (k), float (k + 1), { { EqLowGain, 6 } }); modes (FxKind::Eq, EqHighKind, float (k), float (k + 1), { { EqHighGain, 6 } }); }
    // A curve redrawn while it is heard.
    look ("curve", -100, top ([&] (Engine& e, Patch& p, int b)
    {
        if (b == 0) { load (e, p, { FxKind::Drive }); put (e, 0, DriveShape, 14); put (e, 0, DriveAmount, 0); }
        if (b % 40 == 20) { p.fx.slots[0].curves[0].points = b % 80 == 20 ? std::vector<ShapePoint> { { 0, 0.1f, 0 }, { 1, 0.9f, 0 } } : FxPatch::Slot::line().points; e.setPatch (p); }
    }));
    CAPTURE (where);
    measure ("click_effects", worst, "<=", -60, "dB");
}

TEST_CASE ("Effects: every setting is heard", "[quick]")
{
    // A sound with everything in it: a chord, a decay, both sides different.
    std::vector<float> l (48000), r (48000);
    std::mt19937 dice (3);
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = double (i) / 48000, env = std::exp (-4 * std::fmod (t, 0.5));
        for (double f : { 110.0, 277.0, 1320.0, 5100.0 }) { l[i] += float (0.2 * env * std::sin (2 * kPi * f * t)); r[i] += float (0.2 * env * std::sin (2 * kPi * f * 1.003 * t + 1)); }
        l[i] += float (int (dice() % 2001) - 1000) * 2e-5f;
    }
    int silent = 0;
    const auto response = Impulse::of (Sample::room (0), 48000);
    for (int t = 0; t < FxKind::Count; ++t)
    {
        const auto& list = fxTypes()[size_t (t)].params;
        for (int k = 0; k < int (list.size()); ++k)
        {
            Values v;
            float mix = 0.7f;
            // Where the setting matters.
            if (t == FxKind::Drive) { v = { { DriveShape, k == DriveBlend ? 14.0f : 0.0f } }; if (k >= DriveFreq && k <= DriveMode) v.push_back ({ DriveFilter, 2 }); }
            if (t == FxKind::Flanger || t == FxKind::Phaser || t == FxKind::Chorus) v = { { 0, k == 2 ? 1.0f : 0.0f }, { 1, 2 } };
            if (t == FxKind::Delay) { v = { { DelaySync, k == DelayLeft || k == DelayRight ? 0.0f : 1.0f }, { DelayDivLeft, 11 }, { DelayDivRight, 10 } }; if (k == DelayHq) { v = { { DelaySync, 0 }, { DelayLeft, 0.0101f }, { DelayFreq, 8000 } }; } }
            if (t == FxKind::Compressor && k >= CompBands) v = { { CompBands, 1 }, { CompThreshold, -20 } };
            if (t == FxKind::Filter && k == FxFltClean) v = { { FxFltDrive, 0.7f } };
            if (t == FxKind::Eq) v = { { EqLowGain, 9 }, { EqHighGain, -9 } };
            if (t == FxKind::Filter && k == FxFltY) v = { { FxFltType, float (findFilterType ("drawn")) } };
            if (t == FxKind::Shifter) { v = { { ShiftFeedback, 0.4f }, { ShiftSync, k == ShiftDivision ? 1.0f : 0.0f } }; if (k == ShiftSync) v.push_back ({ ShiftTime, 0.2f }); }
            if (t == FxKind::Utility) { if (k == UtilMonoFreq) v = { { UtilMono, 1 } }; if (k == UtilMono) v = { { UtilMonoFreq, 1000 } }; if (k == UtilDc) for (auto* x : { &l, &r }) for (auto& q : *x) q += 0.1f; }
            if (t == FxKind::Swarm) v = { { SwarmWide, 0.5f }, { SwarmRate, 3 } };
            const auto play = [&] (float real)
            {
                auto w = v; w.push_back ({ k, real });
                Shape s; s.points = { { 0, 0, 0 }, { 0.3f, 0.6f, 0 }, { 1, 1, 0 } };
                FxCurves c { ShapeTable (s), ShapeTable(), response, DrawnFilter::usual() };
                s.points = { { 0, 0, 0 }, { 0.5f, 0.9f, 0 }, { 1, 1, 0 } }; c.b = ShapeTable (s);
                if ((t == FxKind::Swarm && k == SwarmRetrigger) || (t == FxKind::Shifter && k == ShiftRetrigger)) // a note in the middle
                {
                    auto fx = makeEffect (t); fx->prepare (48000);
                    std::array<float, kFxParams> a {}; for (size_t i = 0; i < list.size(); ++i) a[i] = list[i].def;
                    for (auto& [i, x] : w) a[size_t (i)] = x;
                    Rendered y { l, r };
                    for (int i = 0; i < 48000; i += 16) { const AudioThreadScope watch; FxClock now; now.notes = i > 20000; fx->step (a.data(), mix, 16, now, nullptr); fx->process (y.l.data() + i, y.r.data() + i, 16); }
                    return y;
                }
                FxClock clock; if (t == FxKind::Delay || t == FxKind::Shifter) clock.bpm = 400;
                return through (t, w, l, r, 48000, mix, clock, &c);
            };
            const auto& info = list[size_t (k)];
            const int choices = info.discrete() ? int (info.max - info.min) + 1 : 4;
            CAPTURE (fxName (t), info.id);
            // Each value differs from the one before: no two choices are the same.
            auto last = play (info.toReal (0));
            for (int i = 1; i < choices; ++i)
            {
                auto now = play (info.toReal (float (i) / float (choices - 1)));
                const double d = std::max (analysis::differenceDb (last.l, now.l), analysis::differenceDb (last.r, now.r));
                CAPTURE (i, d);
                CHECK (d > -50);
                silent += d <= -50;
                CHECK (analysis::level (now.l.data(), now.l.size()).nan == 0);
                last = std::move (now);
            }
        }
        // And the mix, from nothing to everything. Those that saturate turn the phase of the dry sound as well.
        const auto dry = through (t, {}, l, r, 48000, 0);
        CAPTURE (fxName (t));
        if (t != FxKind::Swarm && t != FxKind::Drive && t != FxKind::Filter && t != FxKind::SplitLowHigh && t != FxKind::SplitThree) CHECK (analysis::differenceDb (dry.l, l) < -90); // the crossovers turn the phase, dry sound included
    }
    measure ("effect_settings", silent, "<=", 0, "without effect");
}

TEST_CASE ("Effects: stable with any setting, at any rate, and silent in the end", "[quick]")
{
    std::mt19937 dice (11);
    const auto uni = [&] { return float (dice() % 10001) / 10000; };
    for (int t = 0; t < FxKind::Count; ++t)
        for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int pass = 0; pass < 6; ++pass)
            {
                auto fx = makeEffect (t);
                fx->prepare (rate);
                const auto& list = fxTypes()[size_t (t)].params;
                std::array<float, kFxParams> v {};
                float x[2][kTick], top = 0;
                bool finite = true;
                int64_t at = 0;
                const auto run = [&] (int steps, bool sound, bool moves)
                {
                    for (int s = 0; s < steps; ++s)
                    {
                        if (s == 0 || (moves && s % 40 == 0)) for (size_t i = 0; i < list.size(); ++i) v[i] = list[i].toReal (list[i].snap (dice() % 4 == 0 ? float (dice() % 2) : uni()));
                        for (int i = 0; i < kTick; ++i, ++at) { x[0][i] = sound ? float (std::sin (double (at) * 0.03)) : 0; x[1][i] = sound ? (at / 50 % 2 ? 0.7f : -0.7f) : 0; }
                        const float mix = uni();
                        { const AudioThreadScope watch; fx->step (v.data(), mix, kTick, {}, nullptr); fx->process (x[0], x[1], kTick); }
                        for (auto& c : x) for (float y : c) { finite &= std::isfinite (y); top = std::max (top, std::fabs (y)); }
                    }
                };
                run (int (rate * 0.6) / kTick, true, true);
                CAPTURE (fxName (t), rate, pass, top);
                CHECK (finite);
                CHECK (top < (t == FxKind::Compressor ? 10000 : 400)); // 54 dB of gain on purpose, and as much again from below
                // Back to usual settings: what is left dies, and the effect says so.
                for (size_t i = 0; i < list.size(); ++i) v[i] = list[i].def;
                bool quiet = false;
                for (int s = 0; s < int (rate * 40) / kTick && ! quiet; ++s)
                {
                    for (auto& c : x) for (float& y : c) y = 0;
                    { const AudioThreadScope watch; fx->step (v.data(), 1, kTick, {}, nullptr); fx->process (x[0], x[1], kTick); }
                    quiet = fx->silent();
                }
                CHECK (quiet);
                float left = 0; for (auto& c : x) for (float y : c) left = std::max (left, std::fabs (y));
                CHECK (left < 2e-5f);
            }
}

TEST_CASE ("Delay: echoes on their sample, in time, in the three modes", "[quick]")
{
    const Values open { { DelayFreq, 1000 }, { DelayQ, 0.1f }, { DelayFeedback, 0.5f }, { DelaySync, 0 }, { DelayLeft, 0.1f }, { DelayRight, 0.15f } };
    const auto x = impulse (0.7);
    const auto first = [] (const std::vector<float>& y, size_t from) { size_t b = from; for (size_t i = from; i < std::min (y.size(), from + 2000); ++i) if (std::fabs (y[i]) > std::fabs (y[b])) b = i; return double (b); };
    auto y = through (FxKind::Delay, open, x, x);
    CHECK (first (y.l, 3800) == Catch::Approx (4800).margin (2)); CHECK (first (y.r, 6200) == Catch::Approx (7200).margin (2));
    CHECK (first (y.l, 8600) == Catch::Approx (9600).margin (4)); // the repeat
    CHECK (analysis::level (y.l.data(), 4700).peak < 1e-4);
    // In tempo: a dotted eighth at 100 is 0.45 s.
    auto v = open; v.push_back ({ DelaySync, 1 }); v.push_back ({ DelayDivLeft, 7 });
    FxClock slow; slow.bpm = 100;
    CHECK (first (through (FxKind::Delay, v, x, x, 48000, 1, slow).l, 20600) == Catch::Approx (21600).margin (2));
    // Ping-pong: left, then right, then left.
    v = open; v.push_back ({ DelayMode, 1 }); v.push_back ({ DelayLink, 1 });
    y = through (FxKind::Delay, v, x, x);
    const auto at = [] (const std::vector<float>& s, int i) { return analysis::level (s.data() + i - 100, 400).peak; };
    CHECK (at (y.l, 4800) > 10 * at (y.r, 4800)); CHECK (at (y.r, 9600) > 10 * at (y.l, 9600)); CHECK (at (y.l, 14400) > 10 * at (y.r, 14400));
    // Tap then delay: once after the left time, then every right time.
    v = open; v.push_back ({ DelayMode, 2 });
    y = through (FxKind::Delay, v, x, x);
    CHECK (at (y.l, 4800) > 0.3); CHECK (at (y.l, 4800 + 7200) > 0.1); CHECK (at (y.l, 4800 + 14400) > 0.03); CHECK (at (y.l, 9600) < 0.02);
}

TEST_CASE ("Effects fall silent whatever their settings, without being cut short", "[quick]")
{
    // A burst, then nothing: when the effect says it is silent, so must it be, and that must come.
    const auto check = [] (int type, const Values& set, float mix, double hz, double most)
    {
        auto fx = makeEffect (type); fx->prepare (48000);
        std::array<float, kFxParams> v {};
        const auto& info = fxTypes()[size_t (type)].params;
        for (size_t i = 0; i < info.size(); ++i) v[i] = info[i].def;
        for (auto& [k, x] : set) v[size_t (k)] = x;
        float x[2][kTick], last = 0, top = 0;
        const auto go = [&] (int64_t at, bool sound)
        {
            for (int i = 0; i < kTick; ++i) x[0][i] = x[1][i] = sound ? 0.5f * float (std::sin (2 * kPi * hz * double (at + i) / 48000)) : 0;
            { const AudioThreadScope watch; fx->step (v.data(), mix, kTick, {}, nullptr); fx->process (x[0], x[1], kTick); }
            last = 0; for (int i = 0; i < kTick; ++i) last = std::max (last, std::fabs (x[0][i]));
            top = std::max (top, last);
        };
        for (int64_t at = 0; at < 48000; at += kTick) go (at, true);
        double seconds = 0;
        while (! fx->silent() && seconds < most) { go (0, false); seconds += kTick / 48000.0; }
        float after = 0; for (int i = 0; i < 3000; ++i) { go (0, false); after = std::max (after, last); }
        CAPTURE (fxName (type), set, mix, top, seconds);
        CHECK (seconds < most);
        CHECK (after < 1e-5f);
    };
    for (int shape = 0; shape < 15; ++shape) for (float offset : { 0.0f, 0.5f }) for (float mix : { 0.5f, 1.0f }) check (FxKind::Drive, { { DriveShape, float (shape) }, { DriveOffset, offset }, { DriveAmount, 0.3f } }, mix, 200, 5);
    for (auto [hz, q, db] : { std::tuple { 50.0f, 10.0f, 12.0f }, { 60.0f, 8.0f, 18.0f }, { 40.0f, 10.0f, 24.0f } }) check (FxKind::Eq, { { EqLowKind, 1 }, { EqLowFreq, hz }, { EqLowQ, q }, { EqLowGain, db } }, 1, double (hz), 40);
    for (float mode : { 0.0f, 1.0f, 2.0f }) check (FxKind::Delay, { { DelayFeedback, 0 }, { DelayFreq, 100 }, { DelayQ, 10 }, { DelayMode, mode } }, 0.5f, 100, 20);
    check (FxKind::Phaser, { { PhaserFeedback, 0 }, { PhaserStages, 16 }, { PhaserFreq, 40 }, { PhaserDepth, 1 } }, 1, 60, 5);
    for (int f = 0; f < int (filterTypes().size()); ++f) for (float drive : { 0.0f, 0.6f }) for (float cut : { 100.0f, 2000.0f })
        check (FxKind::Filter, { { FxFltType, float (f) }, { FxFltRes, 1 }, { FxFltDrive, drive }, { FxFltCutoff, cut } }, 1, double (cut), 30);
}

TEST_CASE ("Distortion: the offset of the sound itself is kept, whatever the mix", "[quick]")
{
    auto x = sine (200, 2, 0.3f); for (auto& v : x) v += 0.1f;
    const auto y = through (FxKind::Drive, { { DriveShape, 9 }, { DriveAmount, 0.3f } }, x, x, 48000, 0.0f);
    double m = 0; for (size_t i = x.size() - 24000; i < x.size(); ++i) m += double (y.l[i]) / 24000;
    CHECK (m == Catch::Approx (0.1).margin (1e-3));
}

TEST_CASE ("A new effect starts on its own settings", "[quick]")
{
    // The slot still holds those of the module that was there: a wide open equaliser becomes a compressor.
    Engine e; Patch p;
    set (e, "osc_a_phase_random", 0); set (e, "osc_a_level", 0.4f);
    e.prepare (48000);
    std::vector<float> l (512), r (512);
    const MidiEvent on { 0, 0x90, 45, 100 };
    const auto play = [&] (int blocks, const MidiEvent* ev = nullptr) { float top = 0; for (int i = 0; i < blocks; ++i) { { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, i == 0 ? ev : nullptr, i == 0 && ev, {}); } for (int k = 0; k < 128; ++k) top = std::max (top, std::fabs (l[size_t (k)])); } return top; };
    const float usual = (play (100, &on), play (100));
    load (e, p, { FxKind::Eq }); for (int k = 0; k < kFxParams; ++k) e.setParam (P::fx (0, P::FxFirst + k), 1);
    put (e, 0, EqLowGain, 0); play (200);
    load (e, p, {}); play (200);
    load (e, p, { FxKind::Compressor }); CHECK (play (100) < usual * 1.1f);
    load (e, p, { FxKind::Eq }); for (int k = 0; k < kFxParams; ++k) e.setParam (P::fx (0, P::FxFirst + k), 1); // without a pause between the two
    play (3); load (e, p, { FxKind::Compressor }); play (4); CHECK (play (100) < usual * 1.1f);

    // While it is being prepared, nothing changes.
    e.holdEffects (true); load (e, p, { FxKind::Reverb }); put (e, 0, ReverbSize, 0.9f); const auto before = e.info (P::fx (0, P::FxFirst)).id;
    CHECK (play (100) < usual * 1.1f); CHECK (before == "kind"); e.holdEffects (false); play (100);
}

TEST_CASE ("Drawn curves replaced while another shape is heard", "[quick]")
{
    // The old curve is released 20 ms later: nothing may still point at it (ASan sees it).
    Engine e; Patch p; load (e, p, { FxKind::Drive }); put (e, 0, DriveShape, 13);
    p.fx.slots[0].curves[0].points = { { 0, 0.2f, 0 }, { 1, 1, 0 } }; e.setPatch (p);
    e.prepare (48000);
    std::vector<float> l (128), r (128); const MidiEvent on { 0, 0x90, 45, 100 };
    const auto play = [&] (int blocks) { for (int i = 0; i < blocks; ++i) { { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); } e.collect(); CHECK (std::isfinite (l[5])); } };
    { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, &on, 1, {}); }
    for (int i = 0; i < 6; ++i)
    {
        play (50); p.fx.slots[0].curves[0].points[0].y = 0.05f * float (i); e.setPatch (p); put (e, 0, DriveShape, 0);
        play (60); put (e, 0, DriveShape, 13);
    }
    play (20);
}

TEST_CASE ("Reverb: lasts as long as it says, starts after the pre-delay, wide or not", "[quick]")
{
    std::mt19937 dice (5);
    std::vector<float> burst (48000 * 4); // the band where the walls take nothing
    for (int i = 0; i < 4800; ++i) burst[size_t (i)] = float (int (dice() % 2001) - 1000) * 5e-4f;
    for (int kind = 0; kind < 5; ++kind)
        for (float decay : { 1.0f, 3.0f })
        {
            const auto y = through (FxKind::Reverb, { { ReverbKind, float (kind) }, { ReverbDecay, decay }, { ReverbDamp, 0 }, { ReverbDepth, 0.1f } }, burst, burst);
            // Slope of the level between 0.2 and 0.2 + half the decay.
            const int a = 9600 + 4800, b = a + int (decay * 24000);
            const double fall = analysis::db (analysis::level (y.l.data() + a, 4800).rms) - analysis::db (analysis::level (y.l.data() + b, 4800).rms);
            const double seconds = 60 / fall * decay * 0.5;
            CAPTURE (kind, decay, seconds);
            if (kind != 3) CHECK (seconds == Catch::Approx (double (decay)).epsilon (0.25)); // Abyss feeds itself an octave higher: it lasts longer
            else CHECK (seconds > double (decay) * 0.75);
            CHECK (analysis::differenceDb (y.l, y.r) > analysis::db (analysis::level (y.l.data(), y.l.size()).peak) - 3); // both sides differ
        }
    {
        // The same low down, at any rate.
        double times[2];
        for (int k = 0; k < 2; ++k)
        {
            const double rate = k ? 192000 : 48000;
            auto x = sine (70, 3, 0.5f, rate); for (size_t i = size_t (rate); i < x.size(); ++i) x[i] = 0;
            const auto y = through (FxKind::Reverb, { { ReverbDecay, 2.5f }, { ReverbDamp, 0 }, { ReverbLowCut, 20 }, { ReverbDepth, 0.1f } }, x, x, rate);
            const int a = int (rate * 1.2), w = int (rate * 0.3);
            times[k] = 60 / (analysis::db (analysis::level (y.l.data() + a, w).rms) - analysis::db (analysis::level (y.l.data() + a + int (rate), w).rms));
        }
        CHECK (times[1] == Catch::Approx (times[0]).epsilon (0.12));
    }
    const auto late = through (FxKind::Reverb, { { ReverbPre, 0.2f } }, impulse (0.5), impulse (0.5));
    CHECK (analysis::level (late.l.data(), 9500).peak < 1e-5); CHECK (analysis::level (late.l.data() + 9600, 9600).peak > 1e-3);
    const auto narrow = through (FxKind::Reverb, { { ReverbWidth, 0 } }, burst, burst);
    CHECK (analysis::differenceDb (narrow.l, narrow.r) < -80);
}

TEST_CASE ("Compressor: ratio, limiter, times, three bands", "[quick]")
{
    const auto settled = [] (const Values& v, float level, double hz = 1000) { const auto x = sine (hz, 1, level); const auto y = through (FxKind::Compressor, v, x, x); return analysis::db (analysis::level (y.l.data() + 38400, 9600).rms * std::sqrt (2.0)); };
    const Values base { { CompThreshold, -30 }, { CompRatio, 4 }, { CompAttack, 0.0001f }, { CompRelease, 0.5f } };
    // -10 dB is 20 above: it comes out 5 above.
    CHECK (settled (base, 0.3162f) == Catch::Approx (-25).margin (0.7));
    CHECK (settled (base, 0.01f) == Catch::Approx (-40).margin (0.1)); // under: untouched
    auto v = base; v.push_back ({ CompRatio, 100 });
    CHECK (settled (v, 0.3162f) == Catch::Approx (-30).margin (0.7)); CHECK (settled (v, 0.9f) == Catch::Approx (-30).margin (0.7));
    v = base; v.push_back ({ CompGain, 12 });
    CHECK (settled (v, 0.3162f) == Catch::Approx (-13).margin (0.7));
    // Three bands: what is quiet is lifted, and each band has its own gain.
    v = base; v.push_back ({ CompBands, 1 }); v.push_back ({ CompUp, 1 });
    CHECK (settled (v, 0.01f) > -36);
    v.push_back ({ CompUp, 0 }); v.push_back ({ CompLow, -12 });
    CHECK (settled (v, 0.01f, 45) == Catch::Approx (-52).margin (1.5)); CHECK (settled (v, 0.01f, 600) == Catch::Approx (-40).margin (1));
    // At rest the three bands add up to the original, but for the phase.
    const auto h = through (FxKind::Compressor, { { CompBands, 1 }, { CompUp, 0 }, { CompThreshold, 0 } }, impulse (0.5), impulse (0.5));
    for (double f : { 30.0, 90.0, 120.0, 300.0, 1000.0, 2500.0, 6000.0, 15000.0 }) { CAPTURE (f); CHECK (std::fabs (gainAt (h.l, f)) < 0.1); }
}

TEST_CASE ("EQ and filter: what is drawn is what is heard", "[quick]")
{
    for (int low = 0; low < 3; ++low)
        for (int high = 0; high < 3; ++high)
        {
            const Values v { { EqLowKind, float (low) }, { EqLowFreq, 200 }, { EqLowQ, 1.5f }, { EqLowGain, 9 }, { EqHighKind, float (high) }, { EqHighFreq, 4000 }, { EqHighQ, 0.6f }, { EqHighGain, -7 } };
            const auto h = through (FxKind::Eq, v, impulse (0.5), impulse (0.5)).l;
            std::array<float, 8> values {}; for (auto& [k, x] : v) values[size_t (k)] = x;
            for (float f : { 40.0f, 120.0f, 200.0f, 500.0f, 1500.0f, 4000.0f, 9000.0f, 16000.0f })
            {
                float shown = 0; eqResponse (values.data(), 48000, &f, &shown, 1);
                CAPTURE (low, high, f);
                CHECK (gainAt (h, double (f)) == Catch::Approx (double (shown)).margin (0.05));
            }
        }
    // Shelves and bells reach the gain they announce.
    float at[] = { 20, 200, 20000 }, db[3];
    const float shelf[] = { 0, 200, 0.707f, 9, 0, 3000, 0.707f, 0 }, bell[] = { 1, 200, 2, 9, 0, 3000, 0.707f, 0 };
    eqResponse (shelf, 48000, at, db, 3); CHECK (db[0] == Catch::Approx (9).margin (0.1)); CHECK (db[2] == Catch::Approx (0).margin (0.1));
    eqResponse (bell, 48000, at, db, 3); CHECK (db[1] == Catch::Approx (9).margin (0.05)); CHECK (db[0] == Catch::Approx (0).margin (0.1));

    for (int type : { 1, 3, 6 })
    {
        FilterSettings s; s.type = type; s.cutoff = 1000; s.resonance = 0.3f; s.var = filterTypes()[size_t (type)].varDefault;
        const auto h = through (FxKind::Filter, { { FxFltType, float (type) }, { FxFltRes, 0.3f }, { FxFltVar, s.var } }, [] { auto x = impulse (0.5); x[0] = 0.1f; return x; }(), std::vector<float> (24000)).l; // small, but above what an oscillation starts from
        for (float f : { 200.0f, 1000.0f, 3000.0f }) { float want = 0; filterResponse (s, 192000, &f, &want, 1); CAPTURE (type, f); CHECK (gainAt (h, double (f)) + 20 == Catch::Approx (double (want)).margin (0.5)); }
    }
}

TEST_CASE ("Distortion: level kept, drawn curves followed, offset removed", "[quick]")
{
    const auto x = sine (220, 0.5, 0.7f);
    for (int s = 0; s < 14; ++s)
        for (float a : { 0.0f, 0.5f, 1.0f })
        {
            const auto y = through (FxKind::Drive, { { DriveShape, float (s) }, { DriveAmount, a }, { DriveOffset, 0.3f } }, x, x);
            const auto lv = analysis::level (y.l.data() + 14400, 9600);
            CAPTURE (s, a, lv.rms, lv.dc);
            CHECK (std::fabs (analysis::db (lv.rms) - analysis::db (0.7 / std::sqrt (2.0))) < 4);
            CHECK (std::fabs (lv.dc) < 0.02);
        }
    Shape s; s.points = { { 0, 0.5f, 0 }, { 0.5f, 0.5f, 0 }, { 1, 1, 0 } }; // one half of the wave only
    FxCurves c { ShapeTable (s), ShapeTable (FxPatch::Slot::line()) };
    const auto half = through (FxKind::Drive, { { DriveShape, 14 }, { DriveAmount, 0 } }, x, x, 48000, 1, {}, &c);
    const auto lv = analysis::level (half.l.data() + 14400, 9600);
    double up = 0, down = 0; for (int i = 14400; i < 24000; ++i) { up = std::max (up, double (half.l[size_t (i)])); down = std::min (down, double (half.l[size_t (i)])); }
    CHECK (up > -1.8 * down); CHECK (lv.rms > 0.2);
}

TEST_CASE ("Modulated effects follow the tempo and the place in the song", "[quick]")
{
    std::vector<float> x (96000); std::mt19937 dice (2); for (auto& v : x) v = float (int (dice() % 2001) - 1000) * 3e-4f;
    for (int t : { int (FxKind::Flanger), int (FxKind::Phaser), int (FxKind::Chorus) })
    {
        // The same bar of the song, reached from the start or after a jump, ends up the same.
        FxClock a; a.playing = true; a.bpm = 120;
        FxClock b = a; b.ppq = 16;
        const auto y = through (t, { { 0, 1 }, { 2, 5 }, { 3, 1 } }, x, x, 48000, 1, a), z = through (t, { { 0, 1 }, { 2, 5 }, { 3, 1 } }, x, x, 48000, 1, b);
        CAPTURE (fxName (t));
        CHECK (analysis::differenceDb ({ y.l.begin() + 48000, y.l.end() }, { z.l.begin() + 48000, z.l.end() }) < -60);
        FxClock c = a; c.ppq = 1;
        const auto w = through (t, { { 0, 1 }, { 2, 5 }, { 3, 1 } }, x, x, 48000, 1, c);
        CHECK (analysis::differenceDb ({ y.l.begin() + 48000, y.l.end() }, { w.l.begin() + 48000, w.l.end() }) > -30);
    }
    // The widener vanishes in mono.
    const auto wide = through (FxKind::Swarm, { { SwarmVoices, 0 }, { SwarmMix, 0 }, { SwarmWide, 1 } }, x, x);
    std::vector<float> mono (x.size()); for (size_t i = 0; i < x.size(); ++i) mono[i] = (wide.l[i] + wide.r[i]) * 0.5f;
    CHECK (analysis::differenceDb (x, mono) < -90); CHECK (analysis::differenceDb (wide.l, wide.r) > -6);
}

static void everything (Engine& e, Patch& p)
{
    std::vector<int> all; for (int t = 0; t < FxKind::Count; ++t) all.push_back (t);
    load (e, p, all);
}
TEST_CASE ("Effects in the engine: whatever the block, even when they are all there", "[quick]")
{
    const auto play = [] (int block)
    {
        Engine e; Patch p; everything (e, p);
        p.routes[0] = { Source::Lfo1, Source::None, P::fx (FxKind::Filter, P::FxFirst + FxFltCutoff) }; e.setPatch (p); set (e, "matrix1_amount", 0.3f);
        set (e, "osc_a_phase_random", 0);
        Transport t; t.playing = true;
        return render (e, 48000, 0.6, block, { { 0.01, 0.2, 50 }, { 0.1013, 0.35, 57 } }, t);
    };
    const auto a = play (512);
    for (int block : { 1, 17, 64, 4096 }) measure ("block_invariance", std::max (analysis::differenceDb (a.l, play (block).l), analysis::differenceDb (a.r, play (block).r)), "<=", -100, "dB");

}

// Apart: the sanitizers do not measure time.
TEST_CASE ("cpu_idle, effects loaded", "[quick]")
{
    Engine e; Patch p; everything (e, p);
    put (e, FxKind::Reverb, ReverbDecay, 1);
    e.prepare (48000);
    std::vector<float> l (128), r (128);
    const MidiEvent on { 0, 0x90, 60, 100 }, off { 0, 0x80, 60, 0 };
    { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, &on, 1, {}); } for (int i = 0; i < 100; ++i) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); }
    { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, &off, 1, {}); }
    for (int i = 0; i < 375 * 20; ++i) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); }
    double peak = 0;
    const double t0 = threadSeconds();
    for (int i = 0; i < 20000; ++i) { { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); } for (float x : l) peak = std::max (peak, double (std::fabs (x))); }
    measure ("cpu_idle", coreShare (threadSeconds() - t0, 20000 * 128 / 48000.0), "<=", 0.3, "% of a core");
    CHECK (peak == 0);
}

TEST_CASE ("A modulated setting of an effect: right depth, and shown as it sounds", "[quick]")
{
    Engine e; Patch p; load (e, p, { FxKind::Filter });
    const int cut = P::fx (0, P::FxFirst + FxFltCutoff);
    p.routes[0] = { Source::Constant, Source::None, cut }; e.setPatch (p); set (e, "matrix1_amount", 0.25f);
    e.setParam (cut, 0.4f);
    render (e, 48000, 0.2, 512, { { 0, 0.2, 60 } });
    CHECK (e.info (cut).toNorm (e.shownValue (cut)) == Catch::Approx (0.65f).margin (1e-3));
}

TEST_CASE ("Effects on the audio thread", "[quick]")
{
    const int before = AudioThreadScope::violations();
    Engine e; Patch p; everything (e, p);
    e.prepare (48000);
    std::vector<float> l (300), r (300);
    const MidiEvent on { 3, 0x90, 50, 100 };
    std::mt19937 dice (9);
    for (int b = 0; b < 400; ++b)
    {
        if (b % 5 == 0) { std::shuffle (p.fx.racks[0].begin(), p.fx.racks[0].end(), dice); p.fx.slots[0].curves[0].points[0].y = float (b) / 400; e.setPatch (p); }
        if (b % 50 == 30) { p.fx.slots[size_t (b / 50)].type = int (dice() % FxKind::Count); e.setPatch (p); e.collect(); }
        const AudioThreadScope watched;
        for (int i = 0; i < 4; ++i) e.setParam (P::fx (int (dice() % FxKind::Count), int (dice() % P::FxSlotParams)), float (dice() % 101) / 100);
        { const AudioThreadScope watch; e.process (l.data(), r.data(), 300, &on, b % 20 == 0, {}); }
        for (float x : l) if (! std::isfinite (x)) FAIL ("not finite");
    }
    measure ("audio_thread_violations", AudioThreadScope::violations() - before, "<=", 0, "");
}

TEST_CASE ("Modulated effects that feed themselves die out", "[quick]")
{
    // Found by the fuzz test: at most, the two delays of the chorus added up to more than was sent back.
    std::mt19937 dice (1); std::uniform_real_distribution<float> any (-0.5f, 0.5f);
    std::vector<float> x (48000 * 20); for (size_t i = 0; i < 9600; ++i) x[i] = any (dice);
    for (int type : { int (FxKind::Flanger), int (FxKind::Phaser), int (FxKind::Chorus) })
        for (float feedback : { -1.0f, 1.0f })
            for (float depth : { 0.0f, 1.0f })
            {
                CAPTURE (type, feedback, depth);
                const auto& info = fxTypes()[size_t (type)].params;
                Values v;
                for (size_t i = 0; i < info.size(); ++i)
                {
                    if (info[i].id == "feedback") v.push_back ({ int (i), feedback });
                    if (info[i].id == "depth") v.push_back ({ int (i), depth });
                    if (info[i].id == "delay1" || info[i].id == "delay2") v.push_back ({ int (i), 0.0005f });
                    if (info[i].id == "filter") v.push_back ({ int (i), 20000 });
                }
                REQUIRE (v.size() >= 2);
                const auto y = through (type, v, x, x);
                float top = 0, end = 0;
                for (size_t i = 0; i < y.l.size(); ++i) { const float a = std::max (std::fabs (y.l[i]), std::fabs (y.r[i])); top = std::max (top, a); if (i > 48000 * 19) end = std::max (end, a); }
                CHECK (top < 20); CHECK (end < 1e-4f);
            }
}
