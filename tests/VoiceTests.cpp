#include "Helpers.h"
#include "engine/Patch.h"
#include <catch2/catch_approx.hpp>
using namespace luma;

// An engine played by hand, block after block.
struct Hands
{
    Engine e;
    std::vector<float> l = std::vector<float> (256), r = std::vector<float> (256), all;
    Transport t;
    void run (std::vector<MidiEvent> ev = {}, int blocks = 1)
    {
        for (int i = 0; i < blocks; ++i)
        {
            { const AudioThreadScope watch; e.process (l.data(), r.data(), 256, ev.data(), int (ev.size()), t); }
            all.insert (all.end(), l.begin(), l.end());
            ev.clear();
        }
    }
};
static MidiEvent on (int key, int channel = 0, int at = 0, int vel = 100) { return { at, uint8_t (0x90 | channel), uint8_t (key), uint8_t (vel) }; }
static MidiEvent off (int key, int channel = 0, int at = 0) { return { at, uint8_t (0x80 | channel), uint8_t (key), 0 }; }
static MidiEvent cc (int n, int v, int at = 0) { return { at, 0xB0, uint8_t (n), uint8_t (v) }; }

TEST_CASE ("A chord played over sustained notes keeps all its notes", "[quick]")
{
    Hands h;
    set (h.e, "polyphony", 8); set (h.e, "env1_attack", 0.3f);
    Patch p; // the level of each voice says which keys are there
    h.e.setPatch (p);
    h.run ({ cc (64, 127) });
    for (int k = 0; k < 8; ++k) h.run ({ on (36 + k), off (36 + k, 0, 100) }, 100);
    h.run ({ on (72), on (76), on (79) }, 200);
    const auto m = analysis::spectrum (h.all.data() + h.all.size() - 32768, 32768);
    const auto at = [&] (int key) { const double f = 440 * std::exp2 ((key - 69) / 12.0); double x = 0; const int b = int (f * 32768 / 48000 + 0.5); for (int k = b - 3; k <= b + 3; ++k) x = std::max (x, m[size_t (k)]); return analysis::db (x); };
    for (int key : { 72, 76, 79 }) { CAPTURE (key); CHECK (at (key) > -40); }
    CHECK (h.e.activeVoices() == 8);
}

TEST_CASE ("No note stays stuck in mono", "[quick]")
{
    SECTION ("Mono switched on while a chord is held")
    {
        for (const auto& order : { std::vector<int> { 48, 52, 55 }, { 55, 52, 48 }, { 52, 55, 48 } })
        {
            Hands h;
            h.run ({ on (48), on (52), on (55) }, 20);
            set (h.e, "mono", 1);
            h.run ({}, 5);
            for (int k : order) h.run ({ off (k) }, 20);
            CHECK (h.e.activeVoices() == 0);
        }
    }
    SECTION ("Keys of several channels")
    {
        Hands h;
        set (h.e, "mono", 1);
        h.run ({ on (48, 0) }, 10); h.run ({ on (52, 1) }, 10); h.run ({ off (52, 1) }, 10);
        CHECK (h.e.activeVoices() == 1);
        h.run ({ off (48, 0) }, 30);
        CHECK (h.e.activeVoices() == 0);
    }
    SECTION ("Reset all controllers releases the pedal")
    {
        Hands h;
        h.run ({ cc (64, 127), on (60), off (60, 0, 50) }, 20);
        CHECK (h.e.activeVoices() == 1);
        h.run ({ cc (121, 0) }, 30);
        CHECK (h.e.activeVoices() == 0);
    }
}

TEST_CASE ("Legato inverted never leaves a new note silent", "[quick]")
{
    Hands h;
    set (h.e, "mono", 1); set (h.e, "env1_legato_inverted", 1); set (h.e, "env1_release", 1);
    h.run ({ on (60) }, 20); h.run ({ off (60) }, 20); h.run ({ on (62) }, 300);
    CHECK (h.e.activeVoices() == 1);
    CHECK (analysis::level (h.l.data(), 256).peak > 0.05);
}

TEST_CASE ("A modulated attack starts from silence", "[quick]")
{
    Hands h;
    Patch p;
    p.routes[0] = { Source::Velocity, Source::None, P::env (0, P::EnvAttack) };
    h.e.setPatch (p);
    set (h.e, "matrix1_amount", 0.5f); set (h.e, "osc_a_phase", 90); set (h.e, "osc_a_phase_random", 0);
    h.run ({ on (60, 0, 0, 127) }, 4);
    CHECK (analysis::level (h.all.data(), 256).peak < 0.02);
    CHECK (analysis::level (h.all.data(), 1024).peak > 0);
}

TEST_CASE ("Smaller table under a held note: never reads outside", "[quick]")
{
    Hands h;
    std::vector<float> big (size_t (256 * kFrameSize));
    for (size_t i = 0; i < big.size(); ++i) big[i] = std::sin (float (i % 2048) * 0.0030679616f) * 0.8f;
    Patch p;
    p.tables[0] = Wavetable::create ("big", big);
    h.e.setPatch (p);
    set (h.e, "osc_a_position", 1); set (h.e, "osc_a_smooth", 1);
    h.run ({ on (50) }, 40);
    p.tables[0] = Wavetable::create ("small", std::vector<float> (big.begin(), big.begin() + kFrameSize));
    h.e.setPatch (p);
    const size_t from = h.all.size();
    h.run ({}, 40);
    double top = 0;
    for (size_t i = from; i < h.all.size(); ++i) { REQUIRE (std::isfinite (h.all[i])); top = std::max (top, double (std::fabs (h.all[i]))); }
    CHECK (top < 1);
    CHECK (analysis::level (h.l.data(), 256).peak > 0.1);
}

TEST_CASE ("A stream of controllers changes neither the LFOs, the glide nor the fades", "[quick]")
{
    const auto play = [] (bool stream)
    {
        Hands h;
        Patch p;
        p.routes[0] = { Source::Lfo1, Source::None, P::osc (0, P::OscCoarse) };
        p.routes[1] = { Source::Lfo1 + 1, Source::None, P::osc (0, P::OscLevel) };
        h.e.setPatch (p);
        set (h.e, "matrix1_amount", 0.1f); set (h.e, "matrix2_amount", -0.4f); set (h.e, "osc_a_phase_random", 0);
        set (h.e, "lfo1_host", 0); set (h.e, "lfo2_mode", 1); set (h.e, "lfo2_mono", 1); set (h.e, "porta_time", 0.2f); set (h.e, "porta_always", 1);
        for (int b = 0; b < 200; ++b)
        {
            std::vector<MidiEvent> ev;
            if (b == 0) ev.push_back (on (45));
            if (b == 60) ev.push_back (on (57));
            if (stream) for (int i = 3; i < 256; i += 7) ev.push_back (cc (30, i & 127, i));
            h.run (ev);
        }
        return h.all;
    };
    // Pitch at the end says how far the LFO and the glide have gone; phases may differ a little.
    const auto a = play (false), b = play (true);
    CHECK (analysis::differenceDb (a, b) < -20);
}

TEST_CASE ("The pitch bend source stays where the wheel is, even after the last note has ended", "[quick]")
{
    Hands h;
    Patch p;
    const int d = P::MasterVolume;
    p.routes[0] = { Source::PitchBend, Source::None, d };
    h.e.setPatch (p);
    set (h.e, "matrix1_amount", 1); set (h.e, "master_volume", 0);
    h.run ({ on (48) }, 5); h.run ({ on (52) }, 5); h.run ({ off (52) }, 30);
    h.run ({ { 0, 0xE0, 127, 127 } }, 40);
    CHECK (registry()[size_t (d)].toNorm (h.e.shownValue (d)) == Catch::Approx (1).margin (1e-3));
}

TEST_CASE ("Voice index goes through all its values", "[quick]")
{
    Hands h;
    Patch p;
    const int d = P::osc (0, P::OscPosition);
    p.routes[0] = { Source::VoiceIndex, Source::None, d };
    h.e.setPatch (p);
    set (h.e, "matrix1_amount", 1); set (h.e, "osc_a_position", 0);
    for (int i = 0; i < 10; ++i)
    {
        h.run ({ on (60) }, 3);
        CHECK (h.e.shownValue (d) == Catch::Approx (float (i % 8) / 7).margin (1e-3));
        h.run ({ off (60) }, 20);
    }
}

TEST_CASE ("An LFO pushed above 100 Hz by modulation is computed on every sample", "[quick]")
{
    // The same LFO, fast by itself or made fast by the matrix.
    const auto play = [] (bool modulated)
    {
        Hands h;
        Patch p;
        p.routes[0] = { Source::Lfo1, Source::None, P::osc (0, P::OscLevel) };
        p.routes[1] = { Source::Constant, Source::None, P::lfo (0, P::LfoRate) };
        h.e.setPatch (p);
        const auto& rate = registry()[size_t (P::lfo (0, P::LfoRate))];
        set (h.e, "lfo1_sync", 0); set (h.e, "lfo1_times_ten", 1); set (h.e, "lfo1_mode", 1); set (h.e, "osc_a_level", 0); set (h.e, "matrix1_amount", 1);
        set (h.e, "osc_a_phase_random", 0);
        h.e.setParam (P::lfo (0, P::LfoRate), modulated ? rate.toNorm (5) : rate.toNorm (50));
        set (h.e, "matrix2_amount", modulated ? rate.toNorm (50) - rate.toNorm (5) : 0);
        h.run ({ on (45) }, 100);
        return h.all;
    };
    CHECK (analysis::differenceDb (play (false), play (true)) < -50);
}

TEST_CASE ("A free LFO with smoothing does not depend on the block, silence included", "[quick]")
{
    const auto play = [] (int block)
    {
        Engine e;
        Patch p;
        p.routes[0] = { Source::Lfo1, Source::None, P::osc (0, P::OscCoarse) };
        p.routes[1] = { Source::Lfo1, Source::None, P::MasterVolume };
        e.setPatch (p);
        set (e, "matrix1_amount", 0.2f); set (e, "matrix2_amount", -0.3f); set (e, "lfo1_smooth", 0.03f); set (e, "lfo1_sync", 0); set (e, "lfo1_rate", 3.3f); set (e, "osc_a_phase_random", 0);
        return render (e, 44100, 2, block, { { 0.1, 0.3, 45 }, { 1.0003, 1.4, 57 } }).l;
    };
    const auto ref = play (512);
    for (int block : { 1, 64, 4096 }) measure ("block_invariance", analysis::differenceDb (ref, play (block)), "<=", -100, "dB");
}

TEST_CASE ("Switching an oscillator or changing the unison does not click")
{
    const auto top = [] (auto&& change)
    {
        Hands h;
        set (h.e, "osc_a_phase_random", 0); set (h.e, "osc_a_phase", 0); set (h.e, "osc_a_detune", 0.02f); set (h.e, "env1_attack", 0.02f); set (h.e, "osc_b_phase_random", 0); set (h.e, "osc_b_phase", 0);
        for (int b = 0; b < 400; ++b) { change (h, b); h.run (b == 0 ? std::vector<MidiEvent> { on (55) } : std::vector<MidiEvent>()); }
        double t = 0;
        const auto& x = h.all;
        for (size_t i = 4; i < x.size(); ++i) t = std::max (t, std::fabs (double (x[i]) - 4.0 * x[i - 1] + 6.0 * x[i - 2] - 4.0 * x[i - 3] + x[i - 4]));
        return analysis::db (t);
    };
    measure ("click_osc_switch", top ([] (Hands& h, int b) { if (b % 50 == 20) set (h.e, "osc_b_on", b % 100 == 20 ? 1.0f : 0.0f); }), "<=", -60, "dB");
    measure ("click_unison", top ([] (Hands& h, int b) { if (b % 50 == 20) set (h.e, "osc_a_unison", float (1 + b / 50 * 5 % 16)); }), "<=", -60, "dB");
    measure ("click_mod_wheel", top ([] (Hands& h, int b)
    {
        if (b == 0) { Patch p; p.routes[0] = { Source::ModWheel, Source::None, P::osc (0, P::OscLevel) }; h.e.setPatch (p); set (h.e, "matrix1_amount", -0.6f); }
        if (b % 50 == 20) h.run ({ cc (1, b % 100 == 20 ? 127 : 0, 9) });
    }), "<=", -60, "dB");
}

TEST_CASE ("Variation by voice: each note takes the next step", "[quick]")
{
    Engine e;
    set (e, "osc_a_position", 0); set (e, "osc_a_phase_random", 0); set (e, "vary_steps", 3);
    set (e, "vary1_pan", -1); set (e, "vary2_pan", 1); set (e, "vary2_tune", 50); set (e, "vary4_pan", 1); // the fourth is beyond the cycle
    set (e, "env1_sustain", 0); set (e, "env1_decay", 0.1f); set (e, "vary3_time", 1);
    std::vector<Note> notes;
    for (int i = 0; i < 6; ++i) notes.push_back ({ i * 0.5, 0.45, 69 });
    const auto o = render (e, 48000, 3, 256, notes);
    const auto rms = [&] (const std::vector<float>& x, double at, double len) { return analysis::level (x.data() + size_t (at * 48000), size_t (len * 48000)).rms; };
    for (int i = 0; i < 6; ++i)
    {
        const double at = i * 0.5, l = rms (o.l, at + 0.01, 0.05), r = rms (o.r, at + 0.01, 0.05);
        CAPTURE (i, l, r);
        CHECK ((i % 3 == 0 ? l > 0.05 && r < 1e-4 : i % 3 == 1 ? r > 0.05 && l < 1e-4 : std::fabs (l - r) < 1e-4 && l > 0.05));
        // The third step has envelopes four times longer.
        CHECK ((rms (i % 3 == 1 ? o.r : o.l, at + 0.2, 0.05) > 0.01) == (i % 3 == 2));
    }
    // Zero crossings of the second note: a quarter tone above A 440.
    int n = 0;
    double first = 0, end = 0;
    for (size_t k = 24200; k < 28000; ++k)
        if (o.r[k - 1] <= 0 && o.r[k] > 0) { const double t = double (k - 1) + double (o.r[k - 1] / (o.r[k - 1] - o.r[k])); if (! n++) first = t; end = t; }
    CHECK (std::fabs (1200 * std::log2 ((n - 1) / (end - first) * 48000 / 440) - 50) < 1);
}
