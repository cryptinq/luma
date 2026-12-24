#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include <functional>
using namespace luma;

static int warpNamed (const std::string& id) { for (int m = 0; m < WarpMode::Count; ++m) if (id == warpInfo (m).id) return m; return -1; }
static void useWarp (Engine& e, const char* osc, int slot, const std::string& mode, float amount)
{
    const std::string i = std::string ("osc_") + osc + "_warp" + std::to_string (slot + 1);
    REQUIRE (warpNamed (mode) >= 0);
    set (e, (i + "_mode").c_str(), float (warpNamed (mode))); set (e, (i + "_amount").c_str(), amount);
}
static void single (Engine& e, float position = 2.0f / 7) { set (e, "osc_a_phase_random", 0); set (e, "osc_a_phase", 0); set (e, "osc_a_position", position); set (e, "osc_a_level", 0.5f); }

TEST_CASE ("alias_warp", "[quick]")
{
    // A saw at 440 Hz, 4x. What lies between the harmonics under 18 kHz, against the fundamental.
    const auto alias = [] (const char* mode, float amount)
    {
        Engine e;
        single (e); set (e, "quality", 2); useWarp (e, "a", 0, mode, amount);
        const auto y = render (e, 48000, 2.0, 512, { { 0, 2, 69 } });
        const auto m = analysis::spectrum (y.l.data() + 24000, 65536);
        return analysis::worstInharmonic (m, 48000, 440, 18000, 12).db;
    };
    const double in = alias ("bend_in", 0.8f), out = alias ("bend_out", 0.8f), up = alias ("asym_up", 0.8f), down = alias ("asym_down", 0.8f);
    CAPTURE (in, out, up, down);
    measure ("alias_warp_bend", std::max (in, out), "<=", -80, "dB");
    // Stairs, whose jumps are rounded; and a jump on top of a filter.
    const double stairs = alias ("quantize", 0.5f);
    CAPTURE (stairs);
    CHECK (stairs < -50);
    measure ("alias_warp_asym", std::max (up, down), "<=", -60, "dB");
}

TEST_CASE ("Warps: every mode sounds, stays bounded, changes the wave and does not depend on the block", "[quick]")
{
    double worst = -300;
    for (int m = 1; m < WarpMode::Count; ++m)
    {
        const auto play = [&] (int mode, int block, float amount, bool rest = true)
        {
            Engine e;
            Patch p;
            p.remaps[0].points = { { 0, 0, 0 }, { 0.3f, 0.8f, 0.2f }, { 1, 1, 0 } };
            e.setPatch (p);
            single (e); set (e, "osc_a_unison", 3); set (e, "osc_a_warp_spread", 0.2f);
            useWarp (e, "a", 0, warpInfo (mode).id, amount);
            for (const char* o : { "osc_b_on", "osc_c_on", "sub_on", "noise_on", "filter1_on", "filter2_on" }) set (e, o, 1);
            set (e, "osc_b_route", 1); set (e, "osc_c_route", 1); set (e, "sub_balance", 0); set (e, "noise_balance", 1); set (e, "osc_a_route", 1);
            set (e, "osc_b_level", 0); set (e, "osc_c_level", 0); set (e, "sub_level", rest ? 0.3f : 0); set (e, "noise_level", rest ? 0.3f : 0);
            return render (e, 48000, 0.25, block, { { 0, 0.2, 57 } });
        };
        if (WarpMode::isSpectral (m)) // for spectra alone, tests/GrainTests.cpp: a wavetable is left as it is
        {
            CHECK (analysis::differenceDb (play (0, 512, 0).l, play (m, 512, 0.85f).l) <= -300);
            continue;
        }
        const auto only = play (m, 512, 0.5f, false);
        const auto alone = analysis::level (only.l.data() + 4800, 4800);
        const auto plain = play (0, 512, 0), y = play (m, 512, 0.85f), z = play (m, 37, 0.85f);
        CAPTURE (warpInfo (m).id);
        CHECK (analysis::level (y.l.data(), y.l.size()).peak < 4);
        CHECK (alone.rms > 0.01);
        CHECK (analysis::differenceDb (plain.l, y.l) > -30);
        worst = std::max (worst, analysis::differenceDb (y.l, z.l));
    }
    measure ("block_invariance", worst, "<=", -100, "dB");
}

TEST_CASE ("Warps: the formulas of the specification", "[quick]")
{
    // A drawn cycle against the formula, away from the edges.
    const auto t = Wavetable::basicShapes();
    std::vector<float> y (2048);
    const auto sine = [] (double x) { return std::sin (2 * kPi * x); };
    const auto R = [] (double u, double s) { return u / (u + (1 - u) * s); };
    const auto check = [&] (const char* id, float a, const std::function<double (double)>& f, double tolerance = 0.004, int second = 0, float b = 0)
    {
        WarpSettings w;
        w.mode[0] = warpNamed (id); w.amount[0] = a; w.mode[1] = second; w.amount[1] = b;
        warpedCycle (*t, 0, false, w, {}, y.data(), 2048);
        double worst = 0; int at = 0;
        for (int i = 8; i < 2040; ++i) if (const double e = std::fabs (double (y[size_t (i)]) - f (i / 2048.0)); e > worst) { worst = e; at = i; }
        CAPTURE (id, a, at, y[size_t (at)], f (at / 2048.0));
        CHECK (worst < tolerance);
    };
    for (float a : { 0.0f, 0.3f, 0.8f })
    {
        const double s = std::pow (8.0, double (a)), r = std::pow (16.0, double (a));
        check ("sync", a, [&] (double x) { return sine (x * r); }, 0.01);
        const auto bent = [&] (double x, double k) { return x < 0.5 ? 0.5 * R (2 * x, k) : 1 - 0.5 * R (2 - 2 * x, k); };
        check ("bend_in", a, [&] (double x) { return sine (bent (x, s)); });
        check ("bend_out", a, [&] (double x) { return sine (bent (x, 1 / s)); });
        check ("bend", 0.5f + a / 2, [&] (double x) { return sine (bent (x, s)); });
        check ("asym_up", a, [&] (double x) { return sine (R (x, s)); });
        check ("asym_down", a, [&] (double x) { return sine (R (x, 1 / s)); });
        check ("asym", 0.5f - a / 2, [&] (double x) { return sine (R (x, 1 / s)); });
        check ("pwm", a, [&] (double x) { return sine (std::min (1.0, x / (1 - double (a)))); });
        check ("mirror", a, [&] (double x) { return sine (R (x < 0.5 ? 2 * x : 2 - 2 * x, s)); });
        check ("odd_even", a, [&] (double x) { return 2 * ((1 - double (a)) * (sine (x) - sine (x + 0.5)) / 2 + double (a) * (sine (x) + sine (x + 0.5)) / 2); });
        // Two in a row: the second bends what the first one has done.
        check ("asym_up", a, [&] (double x) { return sine (R (x / 0.6 < 1 ? x / 0.6 : 1, s)); }, 0.004, WarpMode::Pwm, 0.4f);
    }
}

TEST_CASE ("Warps: the engine plays the curve that is drawn, even when it was never touched", "[quick]")
{
    // Remap 3 follows a cosine: with a straight curve it already bends the wave.
    const auto play = [] (const char* mode, float amount) { Engine e; single (e, 0); useWarp (e, "a", 0, mode, amount); return render (e, 48000, 0.3, 512, { { 0, 0.3, 45 } }).l; };
    const auto plain = play ("off", 0);
    CHECK (analysis::differenceDb (plain, play ("remap3", 1)) > -25);
    for (const char* same : { "remap1", "remap2", "remap4" }) CHECK (analysis::differenceDb (plain, play (same, 1)) < -60);
}

TEST_CASE ("Warps: the distortions keep the level", "[quick]")
{
    for (int m = WarpMode::Tube; m <= WarpMode::Lopsided; ++m)
        for (float amount : { 0.0f, 0.5f, 1.0f })
        {
            const auto level = [&] (const char* mode) { Engine e; single (e, 0); useWarp (e, "a", 0, mode, amount); const auto y = render (e, 48000, 0.5, 512, { { 0, 0.5, 57 } }); return analysis::db (analysis::level (y.l.data() + 4800, 16000).rms); };
            CAPTURE (warpInfo (m).id, amount);
            CHECK (std::fabs (level (warpInfo (m).id) - level ("off")) < 4);
        }
}

TEST_CASE ("FM: the note stays in tune, through zero, and the modulator keeps its own level", "[quick]")
{
    double worst = 0;
    for (const char* source : { "fm_b", "fm_sub" })
        for (float amount : { 0.3f, 0.6f, 1.0f })
            for (int key : { 45, 69, 88 })
            {
                Engine e;
                single (e, 0); set (e, "osc_b_on", 1); set (e, "osc_b_level", 0); set (e, "osc_b_position", 4.0f / 7); /* a pulse: its mean is not zero */
                set (e, "osc_b_phase_random", 0); set (e, "sub_on", 1); set (e, "sub_level", 0); set (e, "sub_octave", 0); set (e, "sub_shape", 5);
                useWarp (e, "a", 0, source, amount);
                const auto y = render (e, 48000, 2.6, 512, { { 0, 2.6, key } });
                // The spectrum stays on the harmonics of the note: measured on the strongest one.
                const auto m = analysis::spectrum (y.l.data() + 48000, 65536);
                const double note = 440 * std::exp2 ((key - 69) / 12.0), bin = 48000.0 / double (m.size() * 2);
                size_t top = 8; for (size_t i = 8; i < m.size() - 2; ++i) if (m[i] > m[top]) top = i;
                const double f = analysis::peakFrequency (m, 48000, double (top) * bin, 30), h = std::max (1.0, std::round (f / note));
                const double cents = std::fabs (1200 * std::log2 (f / (h * note)));
                CAPTURE (source, amount, key, f, h, cents);
                CHECK (cents < 5);
                worst = std::max (worst, cents);
            }
    measure ("fm_tuning", worst, "<=", 5, "cents");
}

TEST_CASE ("Loops between oscillators: one sample of delay, whatever the block", "[quick]")
{
    const auto play = [] (int block, bool loop)
    {
        Engine e;
        single (e, 0); set (e, "osc_b_on", 1); set (e, "osc_b_phase_random", 0); set (e, "osc_b_position", 0);
        useWarp (e, "a", 0, "pd_b", 0.3f);
        if (loop) useWarp (e, "b", 1, "pd_a", 0.4f);
        set (e, "filter1_on", 1); useWarp (e, "a", 1, loop ? "am_filter1" : "off", 0.5f);
        return render (e, 48000, 0.4, block, { { 0, 0.3, 50 }, { 0.1013, 0.35, 57 } });
    };
    const auto a = play (512, true);
    CHECK (analysis::level (a.l.data(), a.l.size()).peak < 3);
    CHECK (analysis::differenceDb (a.l, play (512, false).l) > -20);
    for (int block : { 1, 17, 64, 4096 }) measure ("block_invariance", analysis::differenceDb (a.l, play (block, true).l), "<=", -100, "dB");
}

TEST_CASE ("click_warps: modes and amounts changed while playing", "[quick]")
{
    // Fourth difference, as for the filters: a low sine leaves almost nothing, a click stands out.
    const auto top = [] (const std::function<void (Engine&, int)>& at, bool again = false)
    {
        Engine e;
        single (e, 0);
        std::vector<float> l (96000), r (96000);
        e.prepare (48000);
        const MidiEvent on { 0, 0x90, 45, 100 };
        for (int b = 0; b < 750; ++b) { at (e, b); { const AudioThreadScope watch; e.process (l.data() + b * 128, r.data() + b * 128, 128, &on, b == 0 || (again && b % 40 == 20), {}); } }
        double m = 0;
        for (size_t i = 4804; i < l.size(); ++i) m = std::max (m, std::fabs (double (l[i]) - 4.0 * l[i - 1] + 6.0 * l[i - 2] - 4.0 * l[i - 3] + l[i - 4]));
        return analysis::db (m);
    };
    const double still = top ([] (Engine&, int) {});
    double worst = -300;
    std::string where;
    const auto look = [&] (const std::string& name, double v) { if (v > worst) { worst = v; where = name; } };
    for (const char* mode : { "bend_in", "asym", "mirror", "odd_even", "low_pass", "high_pass", "soft", "sine_fold", "pd_a", "rm_sub" })
    {
        const auto play = [&] (bool moves) { return top ([&] (Engine& e, int b) { if (b == 0) { set (e, "sub_on", 1); set (e, "sub_level", 0.2f); useWarp (e, "a", 0, mode, 0.3f); } if (moves && b % 40 == 20) set (e, "osc_a_warp1_mode", b % 80 == 20 ? 0.0f : float (warpNamed (mode))); }); };
        const double steady = play (false), moved = play (true);
        CAPTURE (mode, steady, moved);
        if (steady < -70) look (std::string ("mode ") + mode, moved);
        else CHECK (moved < steady + 6); // rich by itself: a click may not stand out from it
    }
    for (const char* mode : { "bend_in", "asym", "low_pass", "soft", "odd_even" })
    {
        const auto play = [&] (int from, int to) { return top ([&] (Engine& e, int b) { if (b == 0) useWarp (e, "a", 0, mode, 0.1f * float (from)); if (b % 40 == 20) set (e, "osc_a_warp1_amount", 0.1f * float (b % 80 == 20 ? to : from)); }); };
        const double steady = std::max (play (3, 3), play (6, 6)), moved = play (3, 6);
        CAPTURE (mode, steady, moved);
        if (steady < -70) look (std::string ("amount ") + mode, moved);
        else CHECK (moved < steady + 6);
    }
    // A low sine as the noise: where it starts, and when it stops, must not be heard.
    std::vector<float> low;
    for (int i = 0; i < 48000; ++i) low.push_back (0.5f * float (std::sin (2 * kPi * 100 * i / 48000)));
    const auto one = Sample::create ("low", 48000, low, low), two = Sample::create ("low too", 44100, low, low);
    const auto withNoise = [&] (Engine& e) { Patch p; p.noise = one; e.setPatch (p); set (e, "noise_on", 1); set (e, "osc_a_on", 0); };
    look ("noise", top ([&] (Engine& e, int b) { if (b == 0) withNoise (e); if (b % 40 == 20) set (e, "noise_on", b % 80 == 20 ? 0.0f : 1.0f); }));
    look ("noise replaced", top ([&] (Engine& e, int b) { if (b == 0) withNoise (e); if (b % 40 == 20) { Patch p; p.noise = b % 80 == 20 ? two : one; e.setPatch (p); } }));
    look ("noise retriggered", top ([&] (Engine& e, int b) { if (b == 0) { withNoise (e); set (e, "mono", 1); } }, true));
    look ("curve", top ([&] (Engine& e, int b)
    {
        if (b == 0) useWarp (e, "a", 0, "remap1", 0.5f);
        if (b % 40 == 0) { Patch p; p.remaps[0].points = b % 80 == 0 ? Route::straight().points : std::vector<ShapePoint> { { 0, 0, 0 }, { 0.5f, 0.6f, 0 }, { 1, 1, 0 } }; e.setPatch (p); }
    }));
    look ("sub", top ([] (Engine& e, int b) { if (b % 40 == 20) set (e, "sub_on", b % 80 == 20 ? 1.0f : 0.0f); }));
    look ("route", top ([] (Engine& e, int b) { if (b == 0) { set (e, "sub_on", 1); set (e, "filter1_on", 1); } if (b % 40 == 20) set (e, "sub_route", b % 80 == 20 ? 1.0f : 0.0f); }));
    CAPTURE (still, where);
    measure ("click_warps", worst, "<=", -60, "dB");
}

TEST_CASE ("Tuning by harmonics and by ratio; sub and its octave", "[quick]")
{
    const auto pitch = [] (const std::function<void (Engine&)>& f, double guess)
    {
        Engine e;
        single (e, 0);
        f (e);
        const auto y = render (e, 48000, 1.6, 512, { { 0, 1.6, 57 } });
        return analysis::peakFrequency (analysis::spectrum (y.l.data() + 9600, 65536), 48000, guess, 80);
    };
    CHECK (pitch ([] (Engine& e) { set (e, "osc_a_tuning", 1); set (e, "osc_a_harmonic", 5); }, 1100) == Catch::Approx (1100).margin (0.05));
    CHECK (pitch ([] (Engine& e) { set (e, "osc_a_tuning", 2); set (e, "osc_a_ratio_up", 3); set (e, "osc_a_ratio_down", 2); }, 330) == Catch::Approx (330).margin (0.05));
    CHECK (pitch ([] (Engine& e) { set (e, "osc_a_on", 0); set (e, "sub_on", 1); }, 110) == Catch::Approx (110).margin (0.05));
}

TEST_CASE ("Noise: colours, loop, one shot, key tracking", "[quick]")
{
    const auto play = [] (const std::shared_ptr<const Sample>& s, const std::function<void (Engine&)>& f, double seconds = 2)
    {
        Engine e;
        Patch p; p.noise = s;
        e.setPatch (p);
        set (e, "osc_a_on", 0); set (e, "noise_on", 1);
        f (e);
        return render (e, 48000, seconds, 512, { { 0, seconds, 72 } });
    };
    // Level in each octave: the slope of the colours.
    const auto slope = [&] (int colour)
    {
        const auto y = play (Sample::noise (colour), [] (Engine&) {});
        const auto m = analysis::spectrum (y.l.data() + 9600, 65536);
        const auto band = [&] (double lo, double hi) { double s = 0; int n = 0; for (size_t i = 1; i < m.size(); ++i) if (const double f = double (i) * 24000 / double (m.size()); f > lo && f < hi) { s += m[i] * m[i]; ++n; } return 10 * std::log10 (s / n); };
        return (band (6400, 12800) - band (200, 400)) / 5;
    };
    CHECK (slope (0) == Catch::Approx (0).margin (0.4));
    CHECK (slope (1) == Catch::Approx (-3).margin (0.4));
    CHECK (slope (2) == Catch::Approx (-6).margin (0.4));
    const auto geiger = play (Sample::noise (3), [] (Engine&) {});
    const auto g = analysis::level (geiger.l.data(), geiger.l.size());
    CHECK (g.peak > g.rms * 8); // clicks, with silence between them

    // A recording of a tone, 0.5 s long.
    std::vector<float> tone;
    for (int i = 0; i < 22050; ++i) tone.push_back (0.5f * float (std::sin (2 * kPi * 1000 * i / 44100)));
    const auto file = Sample::create ("tone", 44100, tone, tone);
    const auto start = [] (Engine& e) { set (e, "noise_start_random", 0); };
    const auto once = play (file, [&] (Engine& e) { start (e); set (e, "noise_loop", 0); });
    CHECK (analysis::level (once.l.data() + 4800, 12000).rms > 0.02);
    CHECK (analysis::level (once.l.data() + 28800, 48000).peak < 1e-6);
    // The very end is a place to start from too: nothing is left to play there.
    const auto last = play (file, [&] (Engine& e) { start (e); set (e, "noise_loop", 0); set (e, "noise_start", 1); });
    CHECK (analysis::level (last.l.data() + 480, 48000).peak < 1e-4);
    const auto looped = play (file, start);
    CHECK (analysis::level (looped.l.data() + 48000, 40000).rms > 0.02);
    CHECK (analysis::peakFrequency (analysis::spectrum (looped.l.data() + 2400, 16384), 48000, 1000, 100) == Catch::Approx (1000).margin (0.3));
    const auto tracked = play (file, [&] (Engine& e) { start (e); set (e, "noise_key_track", 1); });
    CHECK (analysis::peakFrequency (analysis::spectrum (tracked.l.data() + 1200, 8192), 48000, 2000, 100) == Catch::Approx (2000).margin (0.6));
    // Read four octaves up, it does not fold.
    const auto high = play (file, [&] (Engine& e) { start (e); set (e, "noise_coarse", 52); });
    CHECK (analysis::level (high.l.data(), high.l.size()).peak < 0.4);
}

TEST_CASE ("Audio sources of the matrix are heard", "[quick]")
{
    const auto play = [] (int source, float amount, int block)
    {
        Engine e;
        Patch p; p.routes[0] = { source, Source::None, P::osc (0, P::OscCoarse), true, true };
        e.setPatch (p);
        single (e, 0); set (e, "matrix1_amount", amount); set (e, "sub_on", 1); set (e, "sub_level", 0); set (e, "noise_on", 1); set (e, "noise_level", 0.01f);
        set (e, "filter1_on", 1); set (e, "filter2_on", 1); set (e, "osc_b_on", 1); set (e, "osc_b_level", 0.6f); set (e, "osc_c_on", 1); set (e, "osc_c_level", 0.1f); set (e, "osc_b_balance", 1);
        return render (e, 48000, 0.3, block, { { 0, 0.3, 57 } }).l;
    };
    for (int s = Source::OscB; s <= Source::Filter2; ++s)
    {
        const auto y = play (s, 0.3f, 256);
        CAPTURE (sourceInfo (s).id);
        CHECK (analysis::differenceDb (play (s, 0, 256), y) > -30);
        CHECK (analysis::differenceDb (play (s, 0.3f, 31), y) < -100);
    }
}

TEST_CASE ("cpu_heavy")
{
    // 8 notes, 3 oscillators, 7 voices of unison, 2 filters, 6 effects.
    Engine e;
    Patch p;
    const int effects[] = { FxKind::Drive, FxKind::Chorus, FxKind::Delay, FxKind::Eq, FxKind::Compressor, FxKind::Reverb };
    for (int i = 0; i < 6; ++i) { p.fx.slots[size_t (i)].type = effects[i]; p.fx.racks[0].push_back (i); }
    e.setPatch (p);
    for (int i = 0; i < 6 * P::FxSlotParams; ++i) e.setParam (P::fxBase + i, e.info (P::fxBase + i).defaultNorm());
    for (const char* o : { "osc_a_", "osc_b_", "osc_c_" }) { const std::string i (o); set (e, (i + "on").c_str(), 1); set (e, (i + "unison").c_str(), 7); set (e, (i + "position").c_str(), 2.0f / 7); }
    set (e, "filter1_on", 1); set (e, "filter2_on", 1); set (e, "filter_series", 1);
    e.prepare (48000);
    std::vector<float> l (128), r (128);
    std::vector<MidiEvent> on;
    for (int k = 0; k < 8; ++k) on.push_back ({ 0, 0x90, uint8_t (40 + 4 * k), 100 });
    { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, on.data(), 8, {}); }
    measure ("cpu_heavy", coreCost (500 * 128 / 48000.0, [&] { for (int b = 0; b < 500; ++b) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); } }), "<=", 25, "% of a core");
}

TEST_CASE ("Warps, loops and noise on the audio thread")
{
    const int before = AudioThreadScope::violations();
    for (int m = 0; m < WarpMode::Count; ++m)
    {
        Engine e;
        for (const char* o : { "osc_b_on", "sub_on", "noise_on", "filter1_on" }) set (e, o, 1);
        useWarp (e, "a", 0, warpInfo (m).id, 0.5f); useWarp (e, "b", 1, "fm_a", 0.4f);
        std::vector<float> l (300), r (300);
        const MidiEvent on { 3, 0x90, 50, 100 };
        e.prepare (48000);
        Patch other;
        for (auto& c : other.remaps) c.points = { { 0, 0, 0 }, { 0.5f, 0.7f, 0 }, { 1, 1, 0 } };
        other.noise = Sample::noise (1);
        for (int b = 0; b < 40; ++b)
        {
            if (b == 25) e.setPatch (other); // the noise and the curves are replaced while they are heard
            const AudioThreadScope watched;
            if (b == 15) set (e, "osc_a_warp2_mode", float (m)); { const AudioThreadScope watch; e.process (l.data(), r.data(), 300, &on, b % 10 == 0, {}); }
        }
    }
    measure ("audio_thread_violations", AudioThreadScope::violations() - before, "<=", 0, "");
}

// The display goes through a wavetable oscillator, whatever the slot holds: pluginval found one that was made for spectra.
TEST_CASE ("Warps: every mode can be drawn, those of the spectra change nothing", "[quick]")
{
    const auto t = Wavetable::basicShapes();
    std::vector<float> plain (512), y (512);
    warpedCycle (*t, 0.5f, true, {}, {}, plain.data(), 512);
    for (int slot = 0; slot < 2; ++slot)
        for (int m = 0; m < WarpMode::Count; ++m)
        {
            CAPTURE (slot, m);
            WarpSettings w; w.mode[slot] = m; w.amount[slot] = 0.7f; w.mode[1 - slot] = WarpMode::SpecBend;
            warpedCycle (*t, 0.5f, true, w, {}, y.data(), 512);
            for (float v : y) REQUIRE (std::isfinite (v));
            if (WarpMode::isSpectral (m)) CHECK (y == plain);
        }
}
