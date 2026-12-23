#include "Helpers.h"
#include "core/Granular.h"
#include "core/Spectral.h"
#include <functional>
#include <random>
using namespace houle;

namespace
{
std::shared_ptr<const Sample> made (double rate, double seconds, const std::function<double (double)>& f)
{
    std::vector<float> x (size_t (rate * seconds));
    for (size_t i = 0; i < x.size(); ++i) x[i] = float (f (double (i) / rate));
    auto y = x;
    return Sample::create ("made", rate, std::move (x), std::move (y));
}
void put (Engine& e, int p, float real) { e.setParam (p, registry()[size_t (p)].toNorm (real)); }
using Setup = std::function<void (Engine&, Patch&)>;
Rendered play (int type, const std::shared_ptr<const Sample>& s, const Setup& how, double seconds, const std::vector<Note>& notes = { { 0, 100, 60 } }, int block = 256)
{
    Engine e; Patch p;
    p.recordings[0].sample = s;
    put (e, P::osc (0, P::OscType), float (type)); put (e, P::osc (0, P::OscLevel), 1); put (e, P::env (0, P::EnvAttack), 0); put (e, P::env (0, P::EnvSustain), 1); put (e, P::env (0, P::EnvRelease), 0.01f);
    put (e, P::osc (0, P::GrnRandPosition), 0);
    how (e, p);
    e.setPatch (p);
    return render (e, 48000, seconds, block, notes);
}
double rms (const Rendered& r, double from, double to) { return analysis::level (r.l.data() + size_t (from * 48000), size_t ((to - from) * 48000)).rms; }
double hertz (const Rendered& r, double at, double near) { return analysis::pitch (r.l.data() + size_t (at * 48000), 32768, 48000, near); }
// How far from the same thing played by the Sample type, which is the reference; the level is left free.
double apart (const Rendered& a, const Rendered& b, double from, double to)
{
    double ab = 0, bb = 0, rest = 0;
    const size_t i0 = size_t (from * 48000), i1 = size_t (to * 48000);
    for (size_t i = i0; i < i1; ++i) { ab += double (a.l[i]) * double (b.l[i]); bb += double (b.l[i]) * double (b.l[i]); }
    const double g = ab / std::max (bb, 1e-12);
    for (size_t i = i0; i < i1; ++i) rest += std::pow (double (a.l[i]) - g * double (b.l[i]), 2);
    CHECK (std::fabs (20 * std::log10 (std::fabs (g))) < 1);
    return 10 * std::log10 (rest / std::max (g * g * bb, 1e-12) + 1e-15);
}
const std::shared_ptr<const Sample>& tune()
{
    static const auto s = made (48000, 3, [] (double t) { const double u = std::fmod (t, 0.5); return 0.25 * std::sin (2 * kPi * 220 * t) + 0.12 * std::sin (2 * kPi * 662 * t + 1) * (1 + 0.5 * std::sin (9 * t)) + 0.05 * std::sin (2 * kPi * 3310 * t) + 0.3 * std::exp (-u * 150) * std::sin (2 * kPi * 1900 * u); });
    return s;
}
}

TEST_CASE ("granular_neutral", "[quick]")
{
    const auto asIs = play (P::TypeSample, tune(), [] (Engine&, Patch&) {}, 2);
    double worst = -300;
    for (float density : { 2.0f, 8.0f, 32.0f }) worst = std::max (worst, apart (play (P::TypeGranular, tune(), [&] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnDensity), density); }, 2), asIs, 0.02, 1.9));
    measure ("granular_neutral", worst, "<=", -50, "dB");
}

TEST_CASE ("spectral_neutral", "[quick]")
{
    const auto asIs = play (P::TypeSample, tune(), [] (Engine&, Patch&) {}, 2);
    measure ("spectral_neutral", apart (play (P::TypeSpectral, tune(), [] (Engine&, Patch&) {}, 2), asIs, 0, 1.9), "<=", -40, "dB");
}

TEST_CASE ("cpu_grains")
{
    // The budget that is announced: 256 grains, a quarter of a recent core.
    Engine e; Patch p; p.recordings[0].sample = tune();
    put (e, P::osc (0, P::OscType), P::TypeGranular); put (e, P::osc (0, P::GrnDensity), 256); put (e, P::osc (0, P::GrnLength), 0.2f); put (e, P::osc (0, P::RecMode), ReadMode::Forward);
    put (e, P::osc (0, P::GrnRandPosition), 0.1f); put (e, P::osc (0, P::GrnRandPitch), 0.2f); put (e, P::osc (0, P::GrnRandPan), 0.5f);
    e.setPatch (p); e.prepare (48000);
    std::vector<float> l (128), r (128);
    const MidiEvent on { 0, 0x90, 60, 100 };
    e.process (l.data(), r.data(), 128, &on, 1, {});
    for (int i = 0; i < 400; ++i) e.process (l.data(), r.data(), 128, nullptr, 0, {});
    float at[64]; CHECK (e.shownGrains (0, at, 64) == 64);
    measure ("cpu_grains", coreCost (1, [&] { for (int i = 0; i < 375; ++i) e.process (l.data(), r.data(), 128, nullptr, 0, {}); }), "<=", 25, "% of a core");
}

TEST_CASE ("cpu_spectral")
{
    Engine e; Patch p; p.recordings[0].sample = tune();
    put (e, P::osc (0, P::OscType), P::TypeSpectral); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::RecSpeed), 0.3f);
    e.setPatch (p); e.prepare (48000);
    std::vector<float> l (128), r (128);
    std::vector<MidiEvent> on; for (int k = 0; k < 8; ++k) on.push_back ({ 0, 0x90, uint8_t (48 + k * 4), 100 });
    // A chord of eight: what costs the most is its first block.
    double worst = 0;
    for (int t = 0; t < 5; ++t) { e.prepare (48000); const double t0 = threadSeconds(); e.process (l.data(), r.data(), 128, on.data(), 8, {}); const double x = threadSeconds() - t0; worst = t ? std::min (worst, x) : x; }
    measure ("cpu_spectral_start", coreShare (worst, 128.0 / 48000), "<=", 100, "% of the time of a block");
    measure ("cpu_spectral", coreCost (1, [&] { for (int i = 0; i < 375; ++i) e.process (l.data(), r.data(), 128, nullptr, 0, {}); }), "<=", 25, "% of a core");
}

TEST_CASE ("Grains and spectra: speed and pitch are apart", "[quick]")
{
    const auto s = made (44100, 2, [] (double t) { return 0.4 * std::sin (2 * kPi * (t < 1 ? 400 : 1000) * t); });
    for (int type : { P::TypeGranular, P::TypeSpectral })
    {
        CAPTURE (type);
        const auto with = [&] (const Setup& how, double seconds, int key = 60) { return play (type, s, [&] (Engine& e, Patch& p) { put (e, P::osc (0, P::GrnLength), 0.15f); how (e, p); }, seconds, { { 0, 100, key } }); };
        // Played an octave higher, it lasts as long.
        const auto up = with ([] (Engine&, Patch&) {}, 2.5, 72);
        CHECK (std::fabs (analysis::cents (hertz (up, 0.15, 800), 800)) < 12); CHECK (std::fabs (analysis::cents (hertz (up, 1.2, 2000), 2000)) < 12); CHECK (rms (up, 2.3, 2.5) < 1e-4);
        // Half as fast, twice as long, at the same pitch.
        const auto slow = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::RecSpeed), 0.5f); }, 3.9);
        CHECK (std::fabs (analysis::cents (hertz (slow, 1, 400), 400)) < 12); CHECK (std::fabs (analysis::cents (hertz (slow, 2.4, 1000), 1000)) < 12);
        // Standing still, for as long as the note is held.
        const auto still = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::RecSpeed), 0); put (e, P::osc (0, P::RecStart), 0.7f); }, 3);
        CHECK (std::fabs (analysis::cents (hertz (still, 2, 1000), 1000)) < 12); CHECK (rms (still, 2.5, 2.9) > 0.1);
        // Backwards: the end is heard first.
        const auto back = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::RecSpeed), -1); }, 2.5);
        CHECK (std::fabs (analysis::cents (hertz (back, 0.15, 1000), 1000)) < 12); CHECK (std::fabs (analysis::cents (hertz (back, 1.2, 400), 400)) < 12);
        // A loop goes on, the end of the recording stops.
        CHECK (rms (with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::RecLoopStart), 0.5f); }, 4), 3.5, 3.9) > 0.1);
    }
}

TEST_CASE ("Grains and spectra: out of a loop on its way back, on to the end", "[quick]")
{
    const auto s = made (48000, 1, [] (double t) { return 0.4 * std::sin (2 * kPi * (t < 0.5 ? 400 : 1600) * t); });
    for (int type : { P::TypeGranular, P::TypeSpectral })
        for (int mode : { int (ReadMode::Backward), int (ReadMode::PingPong) })
            for (double up : { 0.45, 0.6, 0.75 })
            {
                CAPTURE (type, mode, up);
                const auto r = play (type, s, [&] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnLength), 0.05f); put (e, P::osc (0, P::RecMode), float (mode)); put (e, P::osc (0, P::RecLoopStart), 0.1f); put (e, P::osc (0, P::RecLoopEnd), 0.3f); put (e, P::osc (0, P::RecLeave), 1); put (e, P::env (0, P::EnvRelease), 10); }, 3, { { 0, up, 60 } });
                size_t last = r.l.size(); while (last > 0 && std::fabs (r.l[last - 1]) < 1e-3f) --last;
                REQUIRE (last > 24000); CHECK (last < 120000);
                CHECK (std::fabs (analysis::pitch (r.l.data() + last - 16000, 8192, 48000, 1600) - 1600) < 12);
            }
}

TEST_CASE ("Without key tracking, the pitch wheel acts when it is asked to", "[quick]")
{
    const auto s = made (48000, 3, [] (double t) { return 0.4 * std::sin (2 * kPi * 500 * t); });
    for (int type : { P::TypeSample, P::TypeGranular, P::TypeSpectral })
        for (bool follows : { false, true })
        {
            CAPTURE (type, follows);
            Engine e; Patch p; p.recordings[0].sample = s;
            put (e, P::osc (0, P::OscType), float (type)); put (e, P::osc (0, P::OscKeyTrack), 0); put (e, P::osc (0, P::RecBend), follows ? 1.0f : 0.0f); put (e, P::BendUp, 2); put (e, P::osc (0, P::GrnLength), 0.2f); put (e, P::osc (0, P::GrnRandPosition), 0);
            e.setPatch (p); e.prepare (48000);
            std::vector<float> l (96000), r (96000);
            const MidiEvent on[] = { { 0, 0x90, 72, 100 }, { 0, 0xE0, 127, 127 } };
            for (int pos = 0; pos < 96000; pos += 480) e.process (l.data() + pos, r.data() + pos, 480, on, pos == 0 ? 2 : 0, {});
            const double hz = follows ? 500 * std::exp2 (2.0 / 12) : 500;
            CHECK (std::fabs (analysis::cents (analysis::pitch (l.data() + 24000, 32768, 48000, hz), hz)) < 12);
        }
}

TEST_CASE ("Grains: what each one draws", "[quick]")
{
    const auto s = made (48000, 2, [] (double t) { return 0.4 * std::sin (2 * kPi * 500 * t); });
    const auto with = [&] (const Setup& how) { return play (P::TypeGranular, s, [&] (Engine& e, Patch& p) { put (e, P::osc (0, P::RecMode), ReadMode::Forward); how (e, p); }, 2); };
    const auto alone = with ([] (Engine&, Patch&) {});
    // Pitches spread around the note, and stay within what is asked.
    const auto spread = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnRandPitch), 5); put (e, P::osc (0, P::GrnLength), 0.3f); });
    const auto m = analysis::spectrum (spread.l.data() + 20000, 65536);
    const auto band = [&] (double a, double b) { double e = 0; for (size_t i = size_t (a * 65536 / 48000); i < size_t (b * 65536 / 48000); ++i) e += m[i] * m[i]; return e; };
    const double inside = band (500 * std::exp2 (-5.0 / 12) - 15, 500 * std::exp2 (5.0 / 12) + 15), all = band (20, 20000);
    CHECK (inside / all > 0.999); CHECK (band (490, 510) / all < 0.6);
    // Sides.
    const auto wide = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnRandPan), 1); put (e, P::osc (0, P::GrnDensity), 3); });
    CHECK (analysis::differenceDb (alone.l, alone.r) < -120); CHECK (analysis::differenceDb (wide.l, wide.r) > -20);
    // Nearly square grains are rougher than soft ones.
    const auto edge = [&] (float amount) { const auto r = with ([&] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnShape), amount); put (e, P::osc (0, P::GrnDensity), 1); put (e, P::osc (0, P::GrnLength), 0.05f); }); const auto x = analysis::spectrum (r.l.data() + 20000, 65536); double e = 0; for (size_t i = 65536 * 1500 / 48000; i < x.size(); ++i) e += x[i] * x[i]; return e; };
    CHECK (edge (1) > 20 * edge (0.5f)); CHECK (edge (0.5f) > edge (0));
    // Never more than what an oscillator can hold, however many are asked for.
    const auto crowd = play (P::TypeGranular, s, [] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnDensity), 256); put (e, P::osc (0, P::OscUnison), 16); put (e, P::osc (0, P::RecMode), ReadMode::Forward); }, 1, { { 0, 0.8, 60 }, { 0.1, 0.8, 64 }, { 0.2, 0.8, 67 } });
    const auto x = analysis::level (crowd.l.data(), crowd.l.size()); CHECK (x.nan == 0); CHECK (x.peak < 4);
}

TEST_CASE ("Spectra: bands, formants, strokes, warps", "[quick]")
{
    const auto s = made (48000, 2, [] (double t) { double y = 0; for (int k = 1; k <= 20; ++k) y += std::sin (2 * kPi * 200 * k * t + k * k) * std::exp (-std::pow ((200 * k - 1200) / 500.0, 2)); return 0.2 * y; });
    const auto with = [&] (const Setup& how, const std::shared_ptr<const Sample>& x = nullptr) { return play (P::TypeSpectral, x ? x : s, [&] (Engine& e, Patch& p) { put (e, P::osc (0, P::RecRoot), 55.35f); put (e, P::osc (0, P::OscCoarse), -4.65f); how (e, p); }, 1.9); };
    const auto centre = [] (const Rendered& r) { const auto m = analysis::spectrum (r.l.data() + 14000, 65536); double a = 0, b = 0; for (size_t i = 100; i < 12000; ++i) { a += m[i] * m[i] * double (i); b += m[i] * m[i]; } return a / b * 48000 / 65536; };
    const auto part = [] (const Rendered& r, double hz) { const auto m = analysis::spectrum (r.l.data() + 14000, 65536); double t = 0; for (int d = -8; d <= 8; ++d) t = std::max (t, m[size_t (hz * 65536 / 48000 + 0.5) + size_t (d + 8) - 8]); return analysis::db (t); };
    const auto plain = with ([] (Engine&, Patch&) {});
    CHECK (std::fabs (centre (plain) - 1200) < 60);
    const auto cut = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::SpecLow), 900); put (e, P::osc (0, P::SpecHigh), 1500); });
    CHECK (part (cut, 600) < part (plain, 600) - 50); CHECK (part (cut, 1800) < part (plain, 1800) - 50); CHECK (std::fabs (part (cut, 1200) - part (plain, 1200)) < 0.5);
    // The timbre moves, the note does not.
    const auto higher = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::SpecFormant), 7); });
    CHECK (std::fabs (centre (higher) / 1200 - std::exp2 (7.0 / 12)) < 0.15); CHECK (part (higher, 1800) > part (higher, 1700) + 40);
    const auto kept = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::OscCoarse), 7 - 4.65f); put (e, P::osc (0, P::SpecKeep), 1); });
    CHECK (std::fabs (centre (kept) - 1200) < 150); CHECK (part (kept, 200 * std::exp2 (7.0 / 12) * 4) > -60);
    // Warps.
    const auto warped = [&] (int mode, float amount) { return with ([&] (Engine& e, Patch&) { put (e, P::osc (0, P::warp (0, P::WarpKind)), float (mode)); put (e, P::osc (0, P::warp (0, P::WarpAmount)), amount); }); };
    const auto shifted = warped (WarpMode::SpecShift, 0.5f + 0.5f * std::sqrt (0.05f)); // 100 Hz
    CHECK (part (shifted, 1300) > part (shifted, 1200) + 30);
    const auto bent = warped (WarpMode::SpecBend, 0.7f);
    CHECK (part (bent, 200 * std::pow (6.0, 1 + 0.4 * 0.4)) > part (bent, 1200) + 25);
    CHECK (part (warped (WarpMode::SpecGate, 0.8f), 200 * 10) < part (plain, 200 * 10) - 20);
    CHECK (analysis::differenceDb (warped (WarpMode::SpecSmear, 0.8f).l, plain.l) > -30);
    // Strokes: apart from what lasts.
    std::mt19937 g (2); std::uniform_real_distribution<double> d (-1, 1);
    const auto beats = made (48000, 2, [&] (double t) { return 0.1 * std::sin (2 * kPi * 300 * t) + 0.6 * d (g) * std::exp (-std::fmod (t, 0.4) * 250); });
    const auto peak = [&] (float hits) { const auto r = with ([&] (Engine& e, Patch&) { put (e, P::osc (0, P::SpecHits), hits); put (e, P::osc (0, P::OscCoarse), -4.65f); }, beats); return analysis::level (r.l.data() + 1000, 80000).peak; };
    CHECK (peak (0) < 0.6 * peak (1)); CHECK (peak (2) > 1.4 * peak (1));
    // Both parts are the whole.
    const auto parts = Spectrum::of (beats);
    double off = 0; for (int i = 0; i < beats->length(); ++i) off = std::max (off, std::fabs (double (parts->tone->channel (0)[i]) + double (parts->hits->channel (0)[i]) - double (beats->channel (0)[i])));
    CHECK (off < 1e-6); CHECK (parts->onsets.size() == 5); CHECK (Spectrum::of (beats) == parts);
}

TEST_CASE ("A picture becomes a sound", "[quick]")
{
    Spectrogram g; g.columns = 40; g.rows = 60; g.level.assign (2400, 0.0f);
    for (int c = 0; c < 40; ++c) g.level[size_t (c) * 60 + size_t (c < 20 ? 20 : 40)] = 1;
    const auto s = soundOf (g, "drawn", 2);
    REQUIRE (s); CHECK (s->length() == 96000);
    const auto at = [&] (int from) { const auto m = analysis::spectrum (s->channel (0) + from, 32768); return analysis::peakFrequency (m, 48000); };
    const auto row = [] (double r) { return 30 * std::pow (16000.0 / 30, (r + 0.5) / 60); };
    CHECK (std::fabs (std::log2 (at (5000) / row (20))) < 0.15); CHECK (std::fabs (std::log2 (at (58000) / row (40))) < 0.15);
    // And the display of that sound shows the same picture.
    const auto seen = spectrogram (*s, 0, 1, 40, 60, 30, 16000);
    for (int c : { 6, 12, 27, 34 }) { int best = 0; for (int r = 0; r < 60; ++r) if (seen.level[size_t (c * 60 + r)] > seen.level[size_t (c * 60 + best)]) best = r; CHECK (std::abs (best - (c < 20 ? 20 : 40)) <= 1); }
    CHECK_FALSE (soundOf ({}, "nothing", 1));
}

TEST_CASE ("Grains and spectra: whatever the block, never an allocation, never a click", "[quick]")
{
    for (int type : { P::TypeGranular, P::TypeSpectral })
    {
        CAPTURE (type);
        const Setup rich = [&] (Engine& e, Patch& p)
        {
            for (int o = 0; o < 3; ++o)
            {
                p.recordings[size_t (o)].sample = tune(); p.recordings[size_t (o)].slices = { 0, 0.3f, 0.6f };
                put (e, P::osc (o, P::OscOn), 1); put (e, P::osc (o, P::OscType), float (type)); put (e, P::osc (o, P::OscUnison), float (1 + 2 * o)); put (e, P::osc (o, P::RecMode), float (1 + o)); put (e, P::osc (o, P::OscLevel), 0.5f);
                put (e, P::osc (o, P::RecSpeed), 0.3f + 0.7f * float (o)); put (e, P::osc (o, P::RecRandom), 0.2f); put (e, P::osc (o, P::RecLoopEnd), 0.4f);
                put (e, P::osc (o, P::GrnRandPosition), 0.1f); put (e, P::osc (o, P::GrnRandLength), 0.5f); put (e, P::osc (o, P::GrnBackwards), 0.3f); put (e, P::osc (o, P::GrnRandWarp), 0.4f); put (e, P::osc (o, P::GrnRandPan), 0.5f);
                put (e, P::osc (o, P::warp (0, P::WarpKind)), float (type == P::TypeSpectral ? int (WarpMode::SpecBend) + o : o == 0 ? int (WarpMode::LowPass) : o == 1 ? int (WarpMode::Fm) + int (NodeC) : int (WarpMode::Tube)));
                put (e, P::osc (o, P::warp (0, P::WarpAmount)), 0.6f);
            }
            for (int r = 0; r < 4; ++r) { p.routes[size_t (r)].source = Source::Lfo1 + r % 2; p.routes[size_t (r)].dest = P::osc (r % 3, std::array { int (P::GrnDensity), int (P::RecSpeed), int (P::SpecFormant), int (P::GrnPosition) }[size_t (r)]); put (e, P::matrix (r), 0.2f); }
        };
        const std::vector<Note> notes { { 0, 0.5, 48 }, { 0.1234, 0.8, 60 }, { 0.3, 0.31, 63 }, { 0.6, 1.2, 55 } };
        const int before = AudioThreadScope::violations();
        const auto a = play (type, tune(), rich, 1.5, notes, 512);
        CHECK (rms (a, 0.1, 1) > 0.01); CHECK (analysis::level (a.l.data(), a.l.size()).nan == 0);
        double worst = -300;
        for (int block : { 1, 37, 1024 }) { const auto b = play (type, tune(), rich, 1.5, notes, block); worst = std::max ({ worst, analysis::differenceDb (a.l, b.l), analysis::differenceDb (a.r, b.r) }); }
        CHECK (AudioThreadScope::violations() == before);
        measure (type == P::TypeGranular ? "granular_blocks" : "spectral_blocks", worst, "<=", -100, "dB");
        // Changing the type during a held note: down, then up again.
        Engine e; Patch p; p.recordings[0].sample = made (48000, 2, [] (double t) { return 0.4 * std::sin (2 * kPi * 500 * t); });
        put (e, P::osc (0, P::OscType), P::TypeSample); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::RecLoopStart), 0.5f); put (e, P::osc (0, P::RecFade), 0);
        e.setPatch (p); e.prepare (48000);
        std::vector<float> l (96000), r (96000);
        const MidiEvent on { 0, 0x90, 60, 100 };
        for (int pos = 0; pos < 96000; pos += 480) { if (pos == 24000) put (e, P::osc (0, P::OscType), float (type)); if (pos == 72000) put (e, P::osc (0, P::OscType), P::TypeSample); e.collect(); e.process (l.data() + pos, r.data() + pos, 480, &on, pos == 0 ? 1 : 0, {}); }
        const double c = 2 * std::cos (2 * kPi * 500 / 48000); double jump = 0;
        for (size_t i = 4800; i + 1 < l.size(); ++i) jump = std::max (jump, std::fabs (double (l[i + 1]) - c * double (l[i]) + double (l[i - 1])));
        measure (type == P::TypeGranular ? "click_granular" : "click_spectral", analysis::db (jump / 0.5), "<=", -60, "dB");
    }
}
