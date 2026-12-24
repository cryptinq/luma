#include "Helpers.h"
#include "core/Kernels.h"
using namespace luma;

static void saw (Engine& e) { set (e, "osc_a_position", 2.0f / 7); set (e, "osc_a_phase_random", 0); set (e, "polyphony", 8); }

TEST_CASE ("alias_wavetable", "[quick]")
{
    for (int key : { 21, 33, 45, 69, 93, 105 })
    {
        Engine e;
        saw (e);
        const auto out = render (e, 48000, 1.8, 128, { { 0, 1.8, key } });
        const double f0 = 440 * std::exp2 ((key - 69) / 12.0);
        const auto m = analysis::spectrum (out.l.data() + 14400, 65536);
        const auto w = analysis::worstInharmonic (m, 48000, f0, 20000);
        INFO ("key " << key << ", worst at " << w.frequency << " Hz");
        measure ("alias_wavetable", w.db, "<=", -90, "dB");
    }
}

TEST_CASE ("Every audible harmonic of a saw is there, whatever the note", "[quick]")
{
    // Compares with the ideal 1/h spectrum: a level chosen too low would remove the top.
    double worst = 0;
    std::string where;
    for (int key = 24; key <= 108; key += 3)
    {
        Engine e;
        saw (e);
        const auto out = render (e, 48000, 1.0, 128, { { 0, 1.0, key } });
        const double f0 = 440 * std::exp2 ((key - 69) / 12.0), bin = 48000.0 / 32768;
        const auto m = analysis::spectrum (out.l.data() + 9600, 32768);
        const auto at = [&] (double f) { double p = 0; for (int k = -4; k <= 4; ++k) p = std::max (p, m[size_t (f / bin + 0.5) + size_t (k + 4) - 4]); return p; };
        const double first = at (f0);
        for (int h = 2; h * f0 < 19000; ++h)
            if (const double d = std::fabs (analysis::db (at (h * f0) * h / first)); d > worst) { worst = d; where = "key " + std::to_string (key) + " harmonic " + std::to_string (h); }
    
    }
    INFO (where);
    measure ("saw_brightness", worst, "<=", 1.0, "dB"); // scalloping of the window included
}

TEST_CASE ("block_invariance", "[quick]")
{
    for (bool filters : { false, true })
    {
    const auto play = [filters] (int block)
    {
        Engine e;
        set (e, "osc_a_unison", 7); set (e, "osc_a_phase_random", 1); set (e, "osc_a_position", 0.4f); set (e, "osc_a_smooth", 1);
        set (e, "porta_time", 0.05f); set (e, "env1_attack", 0.01f); set (e, "env1_release", 0.2f); set (e, "polyphony", 3);
        Patch p;
        p.routes[0] = { Source::Env1 + 1, Source::None, P::osc (0, P::OscPosition) };
        p.routes[1] = { Source::Lfo1, Source::None, P::osc (0, P::OscCoarse), true, true };
        p.routes[2] = { Source::Random1, Source::None, P::osc (0, P::OscPan), true, true };
        set (e, "matrix1_amount", 0.5f); set (e, "matrix2_amount", 0.1f); set (e, "matrix3_amount", 0.8f);
        set (e, "env2_decay", 0.3f); set (e, "env2_sustain", 0.1f); set (e, "lfo1_mode", 1);
        if (filters)
        {
            p.routes[3] = { Source::Env1 + 1, Source::None, P::filter (0, P::FltCutoff) };
            p.routes[4] = { Source::Lfo1, Source::None, P::filter (1, P::FltCutoff), true, true };
            set (e, "matrix4_amount", 0.5f); set (e, "matrix5_amount", 0.4f); set (e, "filter1_on", 1); set (e, "filter2_on", 1); set (e, "filter_series", 1);
            set (e, "filter1_resonance", 0.6f); set (e, "filter1_drive", 0.5f); set (e, "filter1_cutoff", 300); set (e, "filter1_key_track", 0.5f);
            set (e, "filter2_type", float (findFilterType ("comb_hl"))); set (e, "filter2_resonance", 0.6f); set (e, "osc_a_balance", 0.4f);
        }
        e.setPatch (p);
        Transport t; t.playing = true; t.bpm = 133;
        return render (e, 48000, 2, block, { { 0, 0.5, 45 }, { 0.1003, 0.61, 57 }, { 0.2501, 1.2, 64 }, { 0.7307, 1.1, 69 }, { 0.7307, 1.4, 72 } }, t);
    };
    const auto ref = play (512);
    CHECK (analysis::level (ref.l.data(), ref.l.size()).rms > 0.01);
    for (int block : { 1, 17, 64, 4096 })
    {
        const auto o = play (block);
        INFO ("block " << block);
        measure ("block_invariance", std::max (analysis::differenceDb (ref.l, o.l), analysis::differenceDb (ref.r, o.r)), "<=", -100, "dB");
    }
    }
}

TEST_CASE ("cpu_idle", "[quick]")
{
    Engine e;
    std::vector<float> l (128), r (128);
    const uint8_t key = 60;
    MidiEvent on { 0, 0x90, key, 100 }, off { 0, 0x80, key, 0 };
    e.prepare (48000);
    { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, &on, 1, {}); }
    { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, &off, 1, {}); }
    for (int i = 0; i < 1000; ++i) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); }
    double peak = 0;
    const int blocks = 40000;
    const double t0 = threadSeconds();
    for (int i = 0; i < blocks; ++i) { { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); } for (float x : l) peak = std::max (peak, double (std::fabs (x))); }
    measure ("cpu_idle", coreShare (threadSeconds() - t0, blocks * 128 / 48000.0), "<=", 0.3, "% of a core");
    CHECK (peak == 0);
}

TEST_CASE ("The audio thread neither allocates, frees nor locks", "[quick]")
{
    {   // the instrument that measures must itself be able to see something
        const int before = AudioThreadScope::violations();
        { const AudioThreadScope s; char* volatile p = new char[64]; delete[] p; }
        REQUIRE (AudioThreadScope::violations() > before);
        AudioThreadScope::onPurpose (AudioThreadScope::violations() - before);
       #if defined(__linux__) && ! defined(__SANITIZE_ADDRESS__) && ! defined(__SANITIZE_THREAD__)
        // and what is made on first use, where another thread may have to be waited for
        const int then = AudioThreadScope::violations();
        { const AudioThreadScope s; static const int once = std::rand(); volatile int x = once; (void) x; }
        REQUIRE (AudioThreadScope::violations() > then);
        AudioThreadScope::onPurpose (AudioThreadScope::violations() - then);
        REQUIRE (AudioThreadScope::madeLate()-- > 0); // this one was on purpose
       #endif
    }
    const int before = AudioThreadScope::violations();
    Engine e;
    set (e, "osc_a_unison", 16);
    std::vector<Note> notes;
    for (int i = 0; i < 80; ++i) notes.push_back ({ i * 0.02, i * 0.02 + 0.3, 30 + i });
    for (double sr : { 44100.0, 96000.0, 192000.0 }) render (e, sr, 2, 333, notes);
    measure ("audio_thread_violations", AudioThreadScope::violations() - before, "<=", 0, "");
}

TEST_CASE ("SIMD versions agree", "[quick]")
{
    const auto t = Wavetable::basicShapes();
    std::vector<uint32_t> ph (99);
    for (size_t i = 0; i < ph.size(); ++i) ph[i] = uint32_t (i * 0x12345679u);
    std::vector<float> a (99), b (99);
    kernels().readRow (t->row (2, 1), Wavetable::bits (1), ph.data(), 0.3f, 0.01f, a.data(), 99);
    baseKernels().readRow (t->row (2, 1), Wavetable::bits (1), ph.data(), 0.3f, 0.01f, b.data(), 99);
    CHECK (analysis::differenceDb (a, b) < -115);

    // A recording, both sides at once: sums of 8 products, against the same thing written plainly.
    alignas (32) float curves[6 * 8]; std::vector<float> x (80), y (80);
    for (int i = 0; i < 48; ++i) curves[i] = float (std::sin (i * 1.7)); for (size_t i = 0; i < 80; ++i) { x[i] = float (std::sin (double (i))); y[i] = float (std::cos (double (i) * 0.7)); }
    std::vector<float> l (60), r (60), l2 (60), r2 (60), l3 (60), r3 (60);
    for (const double from : { -3.3, 1.3, 57.0 }) // out at both ends, always inside, backwards
    {
    double at = from, step = from < 0 ? 1.3 : from < 2 ? 0.8 : -0.9;
    const auto read = [&] (const Kernels& k, std::vector<float>& u, std::vector<float>& v) { k.readPair (curves, 4, x.data() + 8, y.data() + 8, 60, 1, at, step, 0.001, nullptr, 0, u.data(), v.data(), 59); };
    for (auto* v : { &l, &r, &l2, &r2, &l3, &r3 }) std::fill (v->begin(), v->end(), 0.0f);
    read (kernels(), l, r); read (baseKernels(), l2, r2);
    for (size_t j = 0; j < 59; ++j, at += step, step += 0.001)
    {
        if (at < 0 || at > 60) continue;
        const int i = int (at); const double f = (at - i) * 4; const int q = int (f);
        double s = 0, z = 0;
        for (int k = 0; k < 8; ++k) { const double w = double (curves[q * 8 + k]) + (double (curves[q * 8 + 8 + k]) - double (curves[q * 8 + k])) * (f - q); s += w * double (x[size_t (8 + i - 3 + k)]); z += w * double (y[size_t (8 + i - 3 + k)]); }
        l3[j] = float (s); r3[j] = float (z);
    }
    for (const auto* one : { &l, &l2 }) CHECK (analysis::differenceDb (*one, l3) < -110);
    for (const auto* one : { &r, &r2 }) CHECK (analysis::differenceDb (*one, r3) < -110);
    }
}

TEST_CASE ("Notes start and stop on their sample", "[quick]")
{
    for (int at : { 0, 1, 15, 16, 77, 1000 })
    {
        Engine e;
        saw (e);
        set (e, "osc_a_phase", 90);
        set (e, "quality", 0);
        e.prepare (48000);
        std::vector<float> l (2048), r (2048);
        MidiEvent on { at, 0x90, 69, 127 };
        { const AudioThreadScope watch; e.process (l.data(), r.data(), 2048, &on, 1, {}); }
        int first = 0;
        while (first < 2048 && l[size_t (first)] == 0) ++first;
        CHECK (first == at);
    }
}

TEST_CASE ("The quality changes in the middle of a step: nothing glides past its goal", "[quick]")
{
    // The step was prepared for one sample per sample: with four, its gains and its pitch went on four times too far.
    const auto loudest = [] (bool change)
    {
        Engine e;
        saw (e);
        set (e, "quality", 0); set (e, "env1_attack", 0);
        e.prepare (48000);
        std::vector<float> l (64), r (64);
        const MidiEvent on { 0, 0x90, 93, 127 };
        float top = 0;
        { const AudioThreadScope watch; e.process (l.data(), r.data(), 64, nullptr, 0, {}); }
        for (int k = 0; k < 40; ++k)
        {
            { const AudioThreadScope watch; e.process (l.data(), r.data(), k == 0 ? 2 : 15, &on, k == 0 ? 1 : 0, {}); }
            if (k == 0 && change) set (e, "quality", 2);
            for (int i = 0; i < 15; ++i) top = std::max (top, std::fabs (l[size_t (i)]));
            std::fill (l.begin(), l.end(), 0.0f);
        }
        return top;
    };
    const float still = loudest (false), changed = loudest (true);
    CAPTURE (still, changed);
    CHECK (still > 0.01f);
    CHECK (changed < still * 1.5f);
}

TEST_CASE ("Held at every rate and size, changed on the fly: in tune and never stuck")
{
    Engine e;
    saw (e);
    double worst = 0;
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (int block : { 1, 128, 8192 })
        {
            const auto o = render (e, sr, 1.0, block, { { 0, 0.6, 57 } });
            const auto m = analysis::spectrum (o.l.data() + 4000, 16384);
            worst = std::max (worst, std::fabs (1200 * std::log2 (analysis::peakFrequency (m, sr, 220) / 220)));
            CHECK (analysis::level (o.l.data() + size_t (sr * 0.8), size_t (sr * 0.2)).peak == 0);
        }
    measure ("tuning", worst, "<=", 1, "cents");
}

TEST_CASE ("Unison keeps its level and stays centred")
{
    for (int law = 0; law < 5; ++law)
        for (int stack = 0; stack < 7; ++stack)
            for (int n = 1; n <= 16; ++n)
            {
                const auto u = layoutUnison ({ n, 0.5f, 2, 0.75f, 1, Detune (law), Stack (stack) });
                float p = 0, l = 0, r = 0;
                for (int i = 0; i < n; ++i) { p += u.gain[i] * u.gain[i]; (u.pan[i] < 0 ? l : r) += std::fabs (u.pan[i]) * u.gain[i]; }
                CAPTURE (law, stack, n);
                CHECK (std::fabs (p - 1) < 1e-4f);
                CHECK (std::fabs (l - r) <= 0.34f * std::max (l, r) + 1e-5f);
            }
}

TEST_CASE ("A stolen voice, a new table and moving knobs do not click")
{
    // A 200 Hz sine has no content above 6 kHz: whatever appears there is a click.
    const auto loudestTop = [] (auto&& change)
    {
        Engine e;
        set (e, "osc_a_phase_random", 0); set (e, "osc_a_phase", 0); set (e, "env1_attack", 0.02f); set (e, "env1_release", 0.05f);
        e.prepare (48000);
        std::vector<float> l, r (64), x (64);
        for (int b = 0; b < 1500; ++b)
        {
            std::vector<MidiEvent> ev;
            if (b == 0) ev.push_back ({ 0, 0x90, 55, 100 });
            change (e, b, ev);
            { const AudioThreadScope watch; e.process (x.data(), r.data(), 64, ev.data(), int (ev.size()), {}); }
            l.insert (l.end(), x.begin(), x.end());
        }
        // Fourth difference: about 96 dB of slope, enough to leave only the clicks.
        double top = 0;
        for (size_t i = 4; i < l.size(); ++i) top = std::max (top, std::fabs (double (l[i]) - 4.0 * l[i - 1] + 6.0 * l[i - 2] - 4.0 * l[i - 3] + l[i - 4]));
        return analysis::db (top);
    };
    const double quiet = loudestTop ([] (auto&, int, auto&) {});
    INFO ("without any change: " << quiet << " dB");
    const double knobs = loudestTop ([] (Engine& e, int b, auto&) { if (b % 100 == 50) { set (e, "osc_a_level", b % 200 == 50 ? 0.1f : 1.0f); set (e, "master_volume", b % 200 == 50 ? 1.0f : 0.2f); } });
    const double steal = loudestTop ([] (Engine& e, int b, auto& ev) { if (b == 0) set (e, "polyphony", 1); if (b % 150 == 149) ev.push_back ({ 5, 0x90, uint8_t (55 + b / 150), 100 }); });
    const double table = loudestTop ([] (Engine& e, int b, auto&) { if (b % 200 == 100) { Patch p; p.tables[0] = Wavetable::create ("other", std::vector<float> (Wavetable::basicShapes()->frame (0), Wavetable::basicShapes()->frame (0) + 2048)); e.setPatch (p); } });
    measure ("click_knobs", knobs, "<=", -60, "dB");
    measure ("click_voice_stealing", steal, "<=", -60, "dB");
    measure ("click_table_change", table, "<=", -60, "dB");
}
