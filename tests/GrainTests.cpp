#include "Helpers.h"
#include "core/Granular.h"
#include "core/Spectral.h"
#include "plugin/Processor.h"
#include <chrono>
#include <functional>
#include <random>
using namespace luma;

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
    e.setPatch (p); e.complete();
    return render (e, 48000, seconds, block, notes);
}
double rms (const Rendered& r, double from, double to) { return analysis::level (r.l.data() + size_t (from * 48000), size_t ((to - from) * 48000)).rms; }
double hertz (const Rendered& r, double at, double nearby) { return analysis::pitch (r.l.data() + size_t (at * 48000), 32768, 48000, nearby); }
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

// Formants that stay in place under a note played thirty octaves too high: where they are read is far outside of the spectrum,
// further than an integer goes. It was read before its beginning.
TEST_CASE ("Spectrum: formants sent out of the spectrum are silent", "[quick]")
{
    const auto pool = std::make_unique<SpectralPool>();
    for (const float timbre : { 1e-3f, 1e-7f, 1e-9f, 1e-30f, 0.0f, 1e9f, 1e30f })
    {
        auto& lane = pool->lane (pool->take()); lane.frames = 0;
        SpectralTargets to; to.timbre = timbre;
        for (int f = 0; f < 2; ++f) pool->frame (lane, *tune(), 20000 + f * 1024, to, 1, 48000, nullptr, 1, 1024);
        bool sound = true; for (const auto* c : lane.sound) for (int i = 0; i < kSpectralSize; ++i) sound &= std::isfinite (c[i]);
        INFO ("timbre " << timbre); CHECK (sound);
        lane.used = false;
    }
}

// The last grain of the cloud a note begins with would be born exactly when the first one ends. One bit of the density decided
// whether it was there: every draw after it was another one, and a project did not sound the same on another system.
TEST_CASE ("Grains: the last bit of a density does not change the cloud", "[quick]")
{
    const int density = P::osc (0, P::GrnDensity);
    const auto with = [&] (float norm) { return play (P::TypeGranular, tune(), [&] (Engine& e, Patch&)
    {
        put (e, P::osc (0, P::GrnLength), 0.26f); put (e, P::osc (0, P::GrnRandPosition), 0.2f); put (e, P::osc (0, P::GrnRandPan), 0.6f);
        e.setParam (density, norm);
    }, 1); };
    for (const float many : { 4.0f, 16.0f, 23.0f })
    {
        float norm = registry()[size_t (density)].toNorm (many);
        for (int i = 0; i < 6; ++i) norm = std::nextafter (norm, 0.0f);
        const auto first = with (norm);
        double worst = -300;
        for (int i = 0; i < 12; ++i)
        {
            norm = std::nextafter (norm, 1.0f);
            const auto x = with (norm);
            double d = 0, all = 0;
            for (size_t j = 0; j < 45000; ++j) { d += std::pow (double (x.l[j] - first.l[j]), 2); all += std::pow (double (first.l[j]), 2); }
            worst = std::max (worst, 10 * std::log10 (d / all + 1e-30));
        }
        INFO ("density " << many);
        CHECK (worst < -15); // a grain may begin one sample sooner; other draws would be another sound: 0 dB
    }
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
    { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, &on, 1, {}); }
    for (int i = 0; i < 400; ++i) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); }
    float at[GrainPool::most]; CHECK (e.shownGrains (0, at, GrainPool::most) >= 230); // those that end and begin come and go
    measure ("cpu_grains", coreCost (1, [&] { for (int i = 0; i < 375; ++i) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); } }), "<=", 25, "% of a core");
}

TEST_CASE ("cpu_spectral")
{
    Engine e; Patch p; p.recordings[0].sample = tune();
    put (e, P::osc (0, P::OscType), P::TypeSpectral); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::RecSpeed), 0.3f);
    e.setPatch (p); e.complete(); e.prepare (48000);
    std::vector<float> l (128), r (128);
    std::vector<MidiEvent> on; for (int k = 0; k < 8; ++k) on.push_back ({ 0, 0x90, uint8_t (48 + k * 4), 100 });
    // A chord of eight: what costs the most is its first block.
    // The same with a unison of eight on every note: more of them, not more in one block. Each start is timed at its best of five.
    double worst = 0;
    for (int unison : { 1, 8 })
    {
        put (e, P::osc (0, P::OscUnison), float (unison));
        double block[8]; std::fill (block, block + 8, 1e9);
        for (int t = 0; t < 5; ++t)
        {
            e.prepare (48000);
            for (int b = 0; b < 8; ++b) { const double t0 = threadSeconds(); { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, on.data(), b == 0 ? 8 : 0, {}); } block[b] = std::min (block[b], threadSeconds() - t0); }
        }
        worst = std::max (worst, *std::max_element (block, block + 8));
    }
    put (e, P::osc (0, P::OscUnison), 1); e.prepare (48000); { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, on.data(), 8, {}); }
    // With one oscillator after the other, all three together, and with steps of a single sample.
    for (int way = 0; way < 2; ++way)
    {
        for (int o = 1; o < P::numOscs && way == 0; ++o) { p.recordings[size_t (o)].sample = p.recordings[0].sample; put (e, P::osc (o, P::OscOn), 1); put (e, P::osc (o, P::OscType), P::TypeSpectral); put (e, P::osc (o, P::RecMode), ReadMode::Forward); put (e, P::osc (o, P::RecSpeed), 0.3f); }
        if (way == 1) { for (int o = 1; o < P::numOscs; ++o) put (e, P::osc (o, P::OscOn), 0); p.routes[0] = { Source::Lfo1, Source::None, P::osc (0, P::OscLevel) }; put (e, P::matrixBase, 0.2f); put (e, P::lfo (0, P::LfoSync), 0); put (e, P::lfo (0, P::LfoRate), 50); put (e, P::lfo (0, P::LfoTimesTen), 1); }
        e.setPatch (p); e.complete();
        double block[8]; std::fill (block, block + 8, 1e9);
        for (int t = 0; t < 5; ++t)
        {
            e.prepare (48000);
            for (int b = 0; b < 8; ++b) { const double t0 = threadSeconds(); { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, on.data(), b == 0 ? 8 : 0, {}); } block[b] = std::min (block[b], threadSeconds() - t0); }
        }
        const double most = *std::max_element (block, block + 8);
        WARN ((way ? "one sample at a time: " : "three oscillators: ") << coreShare (most, 128.0 / 48000)); worst = std::max (worst, most);
    }
    p.routes[0] = {}; e.setPatch (p); put (e, P::osc (0, P::OscUnison), 1); e.prepare (48000); { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, on.data(), 8, {}); }
    measure ("cpu_spectral_start", coreShare (worst, 128.0 / 48000), "<=", 100, "% of the time of a block");
    measure ("cpu_spectral", coreCost (1, [&] { for (int i = 0; i < 375; ++i) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); } }), "<=", 25, "% of a core");
}

TEST_CASE ("Grains and spectra: speed and pitch are apart", "[quick]")
{
    const auto s = made (44100, 2, [] (double t) { return 0.4 * std::sin (2 * kPi * (t < 1 ? 400 : 1000) * t); });
    for (int type : { P::TypeGranular, P::TypeSpectral })
    {
        CAPTURE (type);
        const auto with = [&] (const Setup& how, double seconds, int key = 60) { return play (type, s, [&] (Engine& e, Patch& p) { put (e, P::osc (0, P::GrnLength), 0.12f); how (e, p); }, seconds, { { 0, 100, key } }); };
        // Twelve grains at once, one every 10 ms: a whole number of periods of both tones, which do not cancel out.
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
            e.setPatch (p); e.complete(); e.prepare (48000);
            std::vector<float> l (96000), r (96000);
            const MidiEvent on[] = { { 0, 0x90, 72, 100 }, { 0, 0xE0, 127, 127 } };
            for (int pos = 0; pos < 96000; pos += 480) { const AudioThreadScope watch; e.process (l.data() + pos, r.data() + pos, 480, on, pos == 0 ? 2 : 0, {}); }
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
    CHECK (edge (1) > 20 * edge (0.5f)); CHECK (edge (0.75f) > 5 * edge (0.5f)); CHECK (edge (0) < 1e-10); // the soft ones: nothing
    // Never more than what an oscillator can hold, however many are asked for.
    const auto crowd = play (P::TypeGranular, s, [] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnDensity), 256); put (e, P::osc (0, P::OscUnison), 16); put (e, P::osc (0, P::RecMode), ReadMode::Forward); }, 1, { { 0, 0.8, 60 }, { 0.1, 0.8, 64 }, { 0.2, 0.8, 67 } });
    const auto x = analysis::level (crowd.l.data(), crowd.l.size()); CHECK (x.nan == 0); CHECK (x.peak < 4);
}

TEST_CASE ("Spectra: bands, formants, strokes, warps", "[quick]")
{
    const double f = 440 * std::exp2 ((55 - 69) / 12.0); // a G: the root is a whole number
    const auto s = made (48000, 2, [f] (double t) { double y = 0; for (int k = 1; k <= 20; ++k) y += std::sin (2 * kPi * f * k * t + k * k) * std::exp (-std::pow ((f * k - 1200) / 500.0, 2)); return 0.2 * y; });
    const auto with = [&] (const Setup& how, const std::shared_ptr<const Sample>& x = nullptr) { return play (P::TypeSpectral, x ? x : s, [&] (Engine& e, Patch& p) { put (e, P::osc (0, P::RecRoot), 55); put (e, P::osc (0, P::OscCoarse), -5); put (e, P::osc (0, P::SpecHits), 0); how (e, p); }, 1.9); }; // what lasts only: strokes have no partials to move
    const auto centre = [] (const Rendered& r) { const auto m = analysis::spectrum (r.l.data() + 14000, 65536); double a = 0, b = 0; for (size_t i = 100; i < 12000; ++i) { a += m[i] * m[i] * double (i); b += m[i] * m[i]; } return a / b * 48000 / 65536; };
    const auto part = [] (const Rendered& r, double hz) { const auto m = analysis::spectrum (r.l.data() + 14000, 65536); double t = 0; for (int d = -8; d <= 8; ++d) t = std::max (t, m[size_t (hz * 65536 / 48000 + 0.5) + size_t (d + 8) - 8]); return analysis::db (t); };
    const auto plain = with ([] (Engine&, Patch&) {});
    CHECK (std::fabs (centre (plain) - 1200) < 60);
    const auto cut = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::SpecLow), 900); put (e, P::osc (0, P::SpecHigh), 1500); });
    CHECK (part (cut, f * 3) < part (plain, f * 3) - 50); CHECK (part (cut, f * 9) < part (plain, f * 9) - 50); CHECK (std::fabs (part (cut, f * 6) - part (plain, f * 6)) < 0.5);
    // The timbre moves, the note does not.
    const auto higher = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::SpecFormant), 7); });
    CHECK (std::fabs (centre (higher) / 1200 - std::exp2 (7.0 / 12)) < 0.15); CHECK (part (higher, f * 9) > part (higher, 1700) + 40);
    const auto kept = with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::OscCoarse), 7 - 5); put (e, P::osc (0, P::SpecKeep), 1); });
    CHECK (std::fabs (centre (kept) - 1200) < 150); CHECK (part (kept, f * std::exp2 (7.0 / 12) * 4) > -60);
    // Warps.
    const auto warped = [&] (int mode, float amount) { return with ([&] (Engine& e, Patch&) { put (e, P::osc (0, P::warp (0, P::WarpKind)), float (mode)); put (e, P::osc (0, P::warp (0, P::WarpAmount)), amount); }); };
    const auto shifted = warped (WarpMode::SpecShift, 0.5f + 0.5f * std::sqrt (0.05f)); // 100 Hz
    CHECK (part (shifted, f * 6 + 100) > part (shifted, f * 6) + 30);
    const auto bent = warped (WarpMode::SpecBend, 0.7f);
    CHECK (part (bent, f * std::pow (6.0, 1 + 0.4 * 0.4)) > part (bent, f * 6) + 25);
    CHECK (part (warped (WarpMode::SpecGate, 0.9f), f * 10) < part (plain, f * 10) - 20);
    CHECK (analysis::differenceDb (warped (WarpMode::SpecSmear, 0.8f).l, plain.l) > -30);
    // Strokes: apart from what lasts.
    std::mt19937 g (2); std::uniform_real_distribution<double> d (-1, 1);
    const auto beats = made (48000, 2, [&] (double t) { return 0.1 * std::sin (2 * kPi * 300 * t) + 0.6 * d (g) * std::exp (-std::fmod (t, 0.4) * 250); });
    const auto peak = [&] (float hits) { const auto r = with ([&] (Engine& e, Patch&) { put (e, P::osc (0, P::SpecHits), hits); put (e, P::osc (0, P::OscCoarse), -5); }, beats); return analysis::level (r.l.data() + 1000, 80000).peak; };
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
        for (int pos = 0; pos < 96000; pos += 480) { if (pos == 24000) put (e, P::osc (0, P::OscType), float (type)); if (pos == 72000) put (e, P::osc (0, P::OscType), P::TypeSample); e.collect(); { const AudioThreadScope watch; e.process (l.data() + pos, r.data() + pos, 480, &on, pos == 0 ? 1 : 0, {}); } }
        const double c = 2 * std::cos (2 * kPi * 500 / 48000); double jump = 0;
        for (size_t i = 4800; i + 1 < l.size(); ++i) jump = std::max (jump, std::fabs (double (l[i + 1]) - c * double (l[i]) + double (l[i - 1])));
        measure (type == P::TypeGranular ? "click_granular" : "click_spectral", analysis::db (jump / 0.5), "<=", -60, "dB");
    }
}

// What a review of these oscillators found.
namespace { std::shared_ptr<const Sample> sines (double hz, double seconds) { return made (48000, seconds, [=] (double t) { return 0.4 * std::sin (2 * kPi * hz * t); }); } }

TEST_CASE ("Grains: their warps know the rate, whatever the quality", "[quick]")
{
    std::mt19937 g (3); std::uniform_real_distribution<double> d (-0.3, 0.3);
    const auto noise = made (48000, 2, [&] (double) { return d (g); });
    const auto above = [&] (int quality)
    {
        const auto r = play (P::TypeGranular, noise, [&] (Engine& e, Patch&) { put (e, P::Quality, float (quality)); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::warp (0, P::WarpKind)), WarpMode::LowPass); put (e, P::osc (0, P::warp (0, P::WarpAmount)), 0.5f); }, 1.6);
        const auto m = analysis::spectrum (r.l.data() + 8000, 65536);
        double low = 0, high = 0; for (size_t i = 100; i < 27000; ++i) (i < 4000 ? low : high) += m[i] * m[i];
        return analysis::db (std::sqrt (high / low));
    };
    const double two = above (1);
    CHECK (std::fabs (above (0) - two) < 1.5); CHECK (std::fabs (above (2) - two) < 1.5);
}

TEST_CASE ("Grains and spectra: another quality during notes loses nothing", "[quick]")
{
    for (int type : { P::TypeGranular, P::TypeSpectral })
    {
        CAPTURE (type);
        Engine e; Patch p; p.recordings[0].sample = sines (500, 1);
        put (e, P::osc (0, P::OscType), float (type)); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::OscUnison), 4); put (e, P::osc (0, P::OscDetune), 0); put (e, P::osc (0, P::GrnDensity), 30); put (e, P::env (0, P::EnvRelease), 0.005f);
        e.setPatch (p); e.complete(); e.prepare (48000);
        std::vector<float> l (480), r (480);
        const auto chord = [&] (int status) { MidiEvent on[3]; for (int k = 0; k < 3; ++k) on[k] = { 0, uint8_t (status), uint8_t (55 + 5 * k), 100 }; { const AudioThreadScope watch; e.process (l.data(), r.data(), 480, on, 3, {}); } };
        const auto level = [&] { double s = 0; for (int i = 0; i < 100; ++i) { { const AudioThreadScope watch; e.process (l.data(), r.data(), 480, nullptr, 0, {}); } if (i >= 50) for (float x : l) s += double (x) * double (x); } return std::sqrt (s / 24000); };
        chord (0x90); const double first = level();
        for (int k = 0; k < 20; ++k) { put (e, P::Quality, float (k % 3)); { const AudioThreadScope watch; e.process (l.data(), r.data(), 480, nullptr, 0, {}); } }
        CHECK (std::fabs (analysis::db (level() / first)) < 2); // those that are held go on
        chord (0x80); level(); put (e, P::Quality, 1); level();
        chord (0x90); CHECK (std::fabs (analysis::db (level() / first)) < 2);
    }
}

TEST_CASE ("Spectra: a stroke at the edge of a loop is as strong at each pass", "[quick]")
{
    std::mt19937 g (5); std::uniform_real_distribution<double> d (-1, 1);
    std::vector<double> burst (4800); for (auto& x : burst) x = d (g);
    const auto beat = made (48000, 1, [&] (double t) { const double u = std::fmod (t, 0.25); return 0.05 * std::sin (2 * kPi * 300 * t) + (u < 0.1 ? 0.6 * burst[size_t (u * 48000)] * std::exp (-u * 150) : 0); });
    for (float in : { 0.0f, 0.25f })
    {
        CAPTURE (in);
        const auto r = play (P::TypeSpectral, beat, [&] (Engine& e, Patch&) { put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::RecStart), in); put (e, P::osc (0, P::RecLoopStart), in); }, 4);
        const auto peak = [&] (double at) { return analysis::level (r.l.data() + size_t (std::max (0.0, at - 0.004) * 48000), 1440).peak; };
        const double turn = 1 - double (in), first = peak (0);
        for (int pass = 1; pass < 4; ++pass) CHECK (std::fabs (analysis::db (peak (pass * turn) / first)) < 1.5);
    }
}

TEST_CASE ("Spectra: the strokes of a loop are all heard backwards and to and fro", "[quick]")
{
    // A beat every quarter of a second, the first one at the very beginning. The rate and the speed do not fall on the steps.
    std::mt19937 g (5); std::uniform_real_distribution<double> d (-1, 1);
    std::vector<double> burst (4410); for (auto& x : burst) x = d (g);
    const auto beat = made (44100, 1, [&] (double t) { const double u = std::fmod (t, 0.25); return 0.05 * std::sin (2 * kPi * 300 * t) + (u < 0.1 ? 0.6 * burst[size_t (u * 44100)] * std::exp (-u * 150) : 0); });
    struct Case { float mode, speed; std::vector<double> beats; };
    for (const auto& c : { Case { ReadMode::Backward, 0.9f, { 0.25, 0.5, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 2.75, 3, 4, 5 } }, Case { ReadMode::PingPong, 0.9f, { 0.25, 0.5, 1.25, 1.5, 1.75, 2, 2.25, 2.75, 3.25, 4, 4.25, 6 } },
                           Case { ReadMode::Forward, -0.9f, { 0.25, 0.5, 0.75, 1, 1.25, 1.5, 2, 3, 4 } } })
    {
        const auto r = play (P::TypeSpectral, beat, [&] (Engine& e, Patch&) { put (e, P::osc (0, P::RecMode), c.mode); put (e, P::osc (0, P::RecSpeed), c.speed); }, 7);
        const auto peak = [&] (double at) { return analysis::level (r.l.data() + size_t (at * 48000) - 480, 1920).peak; };
        const double usual = peak (c.beats[1] / 0.9);
        CHECK (usual > 0.05);
        for (double b : c.beats) { CAPTURE (c.mode, c.speed, b, peak (b / 0.9), usual); CHECK (std::fabs (analysis::db (peak (b / 0.9) / usual)) < 3); }
    }
}

TEST_CASE ("Grains: the end of the recording is as loud as the rest when the head turns there", "[quick]")
{
    std::mt19937 g (3); std::uniform_real_distribution<double> d (-0.4, 0.4);
    const auto noise = made (48000, 1, [&] (double) { return d (g); });
    struct Case { float mode, speed; };
    for (const auto& c : { Case { ReadMode::PingPong, 1 }, Case { ReadMode::Backward, 1 }, Case { ReadMode::OneShot, -0.3f } })
        for (float length : { 0.05f, 0.2f })
        {
            const auto r = play (P::TypeGranular, noise, [&] (Engine& e, Patch&) { put (e, P::osc (0, P::RecMode), c.mode); put (e, P::osc (0, P::RecSpeed), c.speed); put (e, P::osc (0, P::GrnLength), length); put (e, P::osc (0, P::GrnDensity), 16); }, 3);
            const double usual = rms (r, 0.4, 0.8);
            for (double t = 0.02; t < 2.9; t += 0.1) { CAPTURE (c.mode, length, t, usual); CHECK (std::fabs (analysis::db (rms (r, t, t + 0.1) / usual)) < 3); }
        }
}

TEST_CASE ("Spectra: however many notes there are, each of them has its sound", "[quick]")
{
    // Twelve notes with a unison of sixteen ask for three times the lanes. Then a chord over the release of another.
    const auto s = sines (500, 1);
    const auto wide = [] (Engine& e, Patch&) { put (e, P::Polyphony, 16); put (e, P::osc (0, P::OscUnison), 16); put (e, P::osc (0, P::OscDetune), 0.1f); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::env (0, P::EnvRelease), 2); };
    const auto heard = [] (const Rendered& r, double from, int key) { const auto c = analysis::spectrum (r.l.data() + size_t (from * 48000), 32768); const int at = int (500 * std::exp2 ((key - 60) / 12.0) * 32768 / 48000); double t = 0; for (int i = at - 12; i < at + 12; ++i) t += c[size_t (i)] * c[size_t (i)]; return 10 * std::log10 (t); };
    std::vector<Note> notes; for (int k = 0; k < 12; ++k) notes.push_back ({ 0.01 * k, 100, 40 + 4 * k });
    const auto r = play (P::TypeSpectral, s, wide, 2, notes);
    double least = 1e9, most = -1e9; for (auto& n : notes) { const double x = heard (r, 0.6, n.key); CAPTURE (n.key, x); least = std::min (least, x); most = std::max (most, x); }
    CHECK (most - least < 12);
    std::vector<Note> two; for (int k = 0; k < 8; ++k) { two.push_back ({ 0, 0.5, 40 + 4 * k }); two.push_back ({ 0.6, 100, 72 + 2 * k }); }
    const auto after = play (P::TypeSpectral, s, wide, 2, two);
    least = 1e9; most = -1e9; for (int k = 0; k < 8; ++k) { const double x = heard (after, 0.8, 72 + 2 * k); least = std::min (least, x); most = std::max (most, x); }
    CHECK (most - least < 12);
}

TEST_CASE ("Grains and spectra: a note struck again in mono does not click", "[quick]")
{
    for (int type : { P::TypeGranular, P::TypeSpectral })
        for (bool legato : { false, true })
        {
            CAPTURE (type, legato);
            const auto r = play (type, sines (500, 2), [&] (Engine& e, Patch&) { put (e, P::Mono, 1); put (e, P::Legato, legato ? 1.0f : 0.0f); put (e, P::osc (0, P::OscKeyTrack), 0); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::GrnLength), 0.2f); put (e, P::env (0, P::EnvAttack), 0.005f); }, 1.5, { { 0, 1.4, 60 }, { 0.5123, 1.4, 62 }, { 0.9, 1.4, 64 } });
            const double c = 2 * std::cos (2 * kPi * 500 / 48000); double jump = 0;
            for (size_t i = 4800; i < 66000; ++i) jump = std::max (jump, std::fabs (double (r.l[i + 1]) - c * double (r.l[i]) + double (r.l[i - 1])));
            CHECK (analysis::db (jump / 0.5) < -50);
        }
}

TEST_CASE ("Grains: a crowd is shared between the notes and the voices", "[quick]")
{
    const auto s = sines (500, 1);
    const auto r = play (P::TypeGranular, s, [] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnDensity), 256); put (e, P::osc (0, P::GrnLength), 0.2f); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::GrnRandPosition), 0.02f); }, 2, { { 0, 100, 60 }, { 0, 100, 65 }, { 0.6, 100, 69 } });
    const auto m = analysis::spectrum (r.l.data() + 48000 - 8000, 32768);
    double level[3]; for (int k = 0; k < 3; ++k) { const double hz = 500 * std::exp2 (std::array { 0, 5, 9 }[size_t (k)] / 12.0); double t = 0; for (int i = int (hz * 32768 / 48000) - 12; i < int (hz * 32768 / 48000) + 12; ++i) t += m[size_t (i)] * m[size_t (i)]; level[k] = analysis::db (std::sqrt (t)); }
    CHECK (std::fabs (level[1] - level[0]) < 3); CHECK (std::fabs (level[2] - level[0]) < 3);
    const auto wide = play (P::TypeGranular, s, [] (Engine& e, Patch&) { put (e, P::osc (0, P::GrnDensity), 200); put (e, P::osc (0, P::OscUnison), 4); put (e, P::osc (0, P::OscWidth), 1); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::GrnRandPosition), 0.02f); }, 1);
    CHECK (std::fabs (analysis::db (analysis::level (wide.l.data() + 2000, 40000).rms / analysis::level (wide.r.data() + 2000, 40000).rms)) < 2);
    // As many spectral notes with a wide unison: all of them are heard.
    std::vector<Note> notes; for (int k = 0; k < 6; ++k) notes.push_back ({ 0.01 * k, 100, 48 + 5 * k });
    const auto chord = play (P::TypeSpectral, s, [] (Engine& e, Patch&) { put (e, P::osc (0, P::OscUnison), 16); put (e, P::osc (0, P::OscDetune), 0.3f); put (e, P::osc (0, P::RecMode), ReadMode::Forward); }, 2, notes);
    const auto c = analysis::spectrum (chord.l.data() + 24000, 65536);
    double least = 1e9, most = 0; for (int k = 0; k < 6; ++k) { const int at = int (500 * std::exp2 ((5 * k - 12) / 12.0) * 65536 / 48000); double t = 0; for (int i = at - 40; i < at + 40; ++i) t += c[size_t (i)] * c[size_t (i)]; least = std::min (least, t); most = std::max (most, t); }
    CHECK (10 * std::log10 (most / least) < 9);
}

TEST_CASE ("Spectra: a note that glides far keeps its detail", "[quick]")
{
    std::mt19937 g (7); std::uniform_real_distribution<double> d (-0.3, 0.3);
    const auto bright = made (48000, 2, [&] (double) { return d (g); });
    const auto high = [&] (bool glide)
    {
        const auto r = play (P::TypeSpectral, bright, [&] (Engine& e, Patch&) { put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::Mono, 1); put (e, P::Legato, 1); put (e, P::PortaTime, 0.1f); }, 2, glide ? std::vector<Note> { { 0, 1.95, 108 }, { 0.2, 1.95, 60 } } : std::vector<Note> { { 0, 1.95, 62 }, { 0.2, 1.95, 60 } }); // a small glide: the phases leave the recording there too
        const auto m = analysis::spectrum (r.l.data() + 28000, 65536); double t = 0; for (size_t i = 65536 / 12; i < 65536 / 4; ++i) t += m[i] * m[i]; return 10 * std::log10 (t);
    };
    CHECK (std::fabs (high (true) - high (false)) < 1.5);
    const auto up = play (P::TypeSpectral, sines (100, 2), [&] (Engine& e, Patch&) { put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::Mono, 1); put (e, P::Legato, 1); put (e, P::PortaTime, 0.1f); }, 2, { { 0, 1.95, 60 }, { 0.2, 1.95, 108 } });
    CHECK (std::fabs (analysis::cents (hertz (up, 1, 1600), 1600)) < 12);
}

TEST_CASE ("Grains: what reads elsewhere stays in what is read", "[quick]")
{
    const auto r = play (P::TypeGranular, sines (500, 1), [] (Engine& e, Patch&) { put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::GrnPosition), 0.5f); put (e, P::osc (0, P::RecRandom), 1); put (e, P::osc (0, P::GrnDensity), 32); }, 4);
    double least = 1e9, most = 0;
    for (double t = 0.2; t < 3.8; t += 0.1) { const double x = rms (r, t, t + 0.1); least = std::min (least, x); most = std::max (most, x); }
    CHECK (analysis::db (most / least) < 2);
}

TEST_CASE ("Spectra: strokes that are turned off do not modulate either", "[quick]")
{
    const auto beat = [] (double bang) { return made (48000, 1, [=] (double t) { return 0.2 * std::sin (2 * kPi * 300 * t) + (t > 0.5 && t < 0.501 ? bang : 0); }); };
    const auto s = beat (0.8);
    const auto with = [&] (float hits, float level)
    {
        return play (P::TypeSpectral, s, [&] (Engine& e, Patch&) { put (e, P::osc (0, P::SpecHits), hits); put (e, P::osc (0, P::OscLevel), level); put (e, P::osc (1, P::OscOn), 1); put (e, P::osc (1, P::OscPhaseRandom), 0); put (e, P::osc (1, P::warp (0, P::WarpKind)), float (int (WarpMode::Fm) + int (NodeA))); put (e, P::osc (1, P::warp (0, P::WarpAmount)), 0.3f); }, 0.9);
    };
    const auto off = with (0, 0.5f), on = with (1, 0.5f);
    const auto rough = [] (const Rendered& r) { double t = 0; for (size_t i = 23800; i < 24600; ++i) t += std::pow (double (r.l[i + 1]) - 2 * double (r.l[i]) + double (r.l[i - 1]), 2); return t; };
    CHECK (rough (on) > 1.5 * rough (off));
}

TEST_CASE ("Spectra: a state that is restored is complete at once, an edit does not wait", "[quick]")
{
    Processor a;
    a.edit ([] (Patch& p) { p.recordings[0].sample = tune(); });
    a.setParam (P::osc (0, P::OscType), registry()[size_t (P::osc (0, P::OscType))].toNorm (P::TypeSpectral));
    a.setParam (P::osc (0, P::SpecHits), 0);
    juce::MemoryBlock m; a.getStateInformation (m);
    const auto play2 = [] (Processor& p)
    {
        p.setPlayConfigDetails (0, 2, 48000, 512); p.prepareToPlay (48000, 512);
        std::vector<float> all; juce::AudioBuffer<float> x (2, 512);
        for (int i = 0; i < 60; ++i) { juce::MidiBuffer n; if (i == 0) n.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0); { const AudioThreadScope watch; p.processBlock (x, n); } all.insert (all.end(), x.getReadPointer (0), x.getReadPointer (0) + 512); }
        return all;
    };
    Processor b, c;
    b.setStateInformation (m.getData(), int (m.getSize())); c.setStateInformation (m.getData(), int (m.getSize())); c.engine.complete(); c.engine.collect();
    CHECK (analysis::differenceDb (play2 (b), play2 (c)) < -100);
    CHECK (Spectrum::ready (b.patch().recordings[0].sample));
    // A long recording put there by hand: analysed meanwhile.
    std::mt19937 g (1); const auto long1 = made (48000, 60, [&] (double) { return 0.1 * double (g() % 1000) / 1000; });
    const auto t0 = std::chrono::steady_clock::now();
    b.edit ([&] (Patch& p) { p.recordings[0].sample = long1; });
    CHECK (std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() < 0.25);
    b.engine.collect(); // begins; the engine goes away without waiting for the end
}
