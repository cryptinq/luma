#include "Helpers.h"
#include "core/TableImport.h"
#include <catch2/catch_approx.hpp>
#include <chrono>
#include <cstring>
#include <functional>
#include <random>

using namespace houle;
using table::Frames;
static constexpr int N = kFrameSize;

static float worst (const float* a, const float* b, size_t n) { float w = 0; for (size_t i = 0; i < n; ++i) w = std::max (w, std::fabs (a[i] - b[i])); return w; }
static Frames sines (std::initializer_list<int> harmonics, float phase = 0)
{
    Frames f;
    for (int h : harmonics) for (int i = 0; i < N; ++i) f.push_back (0.8f * float (std::sin (2 * kPi * h * i / N + double (phase))));
    return f;
}
static double value (const char* t, double x = 0) { const Formula f (t); INFO (t << ": " << f.error); CHECK (f.ok()); return f.eval ({ x, (x + 1) / 2, 0.25, -0.5, 3, 0.1, 0.2, 0.3 }); }

TEST_CASE ("Formulas: values", "[quick]")
{
    const std::pair<const char*, double> all[] = {
        { "1+2*3", 7 }, { "(1+2)*3", 9 }, { "-2^2", -4 }, { "2^3^2", 512 }, { "2^-1", 0.5 }, { "7-2-1", 4 }, { "8/4/2", 1 }, { "1.5e2", 150 }, { ".5", 0.5 }, { "2 - -3", 5 },
        { "3>2 && 1>2", 0 }, { "3>2 || 1>2", 1 }, { "1<=1", 1 }, { "1!=1", 0 }, { "2==2", 1 }, { "!0", 1 }, { "1 ? 2 : 3", 2 }, { "0 ? 2 : 1 ? 4 : 5", 4 }, { "1+1==2 ? 10 : 20", 10 },
        { "sin(pi/2)", 1 }, { "cos(0)", 1 }, { "tan(pi/4)", 1 }, { "asin(1)", kPi / 2 }, { "acos(1)", 0 }, { "atan(1)", kPi / 4 }, { "sinh(0)", 0 }, { "cosh(0)", 1 }, { "tanh(0)", 0 },
        { "asinh(sinh(1))", 1 }, { "acosh(cosh(1))", 1 }, { "atanh(tanh(0.5))", 0.5 }, { "log(1000)", 3 }, { "log10(100)", 2 }, { "log2(8)", 3 }, { "ln(e)", 1 }, { "exp(0)", 1 },
        { "sqrt(9)", 3 }, { "sign(-3)", -1 }, { "rint(2.6)", 3 }, { "abs(-4)", 4 }, { "min(3,1,2)", 1 }, { "max(3,1,2)", 3 }, { "sum(1,2,3,4)", 10 }, { "avg(1,2,3)", 2 }, { "max(5)", 5 },
        { "y", 0.25 }, { "z", -0.5 }, { "q", 3 }, { "in", 0.1 }, { "sel", 0.2 }, { "rand", 0.3 }, { "SIN(0) + X", 0 }, { "z = 2", 2 }, { "1/0", 0 }, { "sqrt(-1)", 0 }, { "ln(0)", 0 } };
    for (auto& [text, wanted] : all) CHECK (value (text) == Catch::Approx (wanted).margin (1e-9));
    CHECK (value ("x*w", 0.5) == Catch::Approx (0.375));
    CHECK (Formula ("z = in").wholeTable()); CHECK (Formula ("y").wholeTable()); CHECK_FALSE (Formula ("x + in").wholeTable());
}

TEST_CASE ("Formulas: an error says where it is, and nothing takes long", "[quick]")
{
    const std::pair<const char*, int> all[] = { { "", 0 }, { "1 +", 3 }, { "sin(x", 5 }, { "x + foo", 4 }, { "sin x", 4 }, { "(1 + 2", 6 }, { "1 2", 2 }, { "sin(1, 2)", 0 }, { "1 ? 2", 5 }, { "x $ 2", 2 }, { "x = 2", 2 }, { "*3", 0 }, { ".", 0 }, { "min()", 4 } };
    for (auto& [text, at] : all) { const Formula f (text); INFO (text << " -> " << f.error); CHECK_FALSE (f.ok()); CHECK (f.at == at); }
    // Whatever is typed, it stops: brackets, signs, values.
    for (const std::string& t : { std::string (1999, '('), std::string (1999, '-') + "1", std::string (3000, '1') }) CHECK_FALSE (Formula (t).ok());
    std::string many = "max(1"; for (int i = 0; i < 400; ++i) many += ",x"; many += ")";
    CHECK_FALSE (Formula (many).ok());
    std::mt19937 g (3);
    const std::string letters = "xyzqwin sel rand()+-*/^<>=!&|?:,.0123456789episqrtmax";
    for (int i = 0; i < 20000; ++i)
    {
        std::string t; for (size_t n = g() % 24; n > 0; --n) t += letters[g() % letters.size()];
        const Formula f (t);
        if (f.ok()) CHECK (std::isfinite (f.eval ({ 0.3, 0.6, 1, 1, 5, -1, 1, 0.5 }))); else CHECK ((f.at >= 0 && f.at <= int (t.size())));
    }
    // The longest formula on the whole table stays bearable.
    std::string slow = "y"; while (slow.size() < 1980) slow += "+sin(x)";
    Frames table (size_t (N), 0.0f);
    const auto start = std::chrono::steady_clock::now();
    table::apply (table, Formula (slow), 0);
    CHECK (std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() < 20);
    CHECK (table::count (table) == kMaxFrames);
}

TEST_CASE ("Formulas on the table", "[quick]")
{
    auto t = sines ({ 1, 2, 3 });
    const auto old = t;
    table::apply (t, Formula ("in * 0.5"), 1);
    CHECK (worst (table::frame (t, 0), table::frame (old, 0), size_t (N)) == 0);
    CHECK (worst (table::frame (t, 2), table::frame (old, 2), size_t (N)) == 0);
    CHECK (table::frame (t, 1)[100] == Catch::Approx (old[size_t (N) + 100] * 0.5f));
    t = old; table::apply (t, Formula ("y * sel"), 1);
    CHECK (worst (table::frame (t, 2), table::frame (old, 1), size_t (N)) < 1e-6f);
    CHECK (std::fabs (table::frame (t, 0)[77]) < 1e-6f);
    // "sel" is the image as it was, even once it has been rewritten.
    t = old; table::apply (t, Formula ("z = sel * 0.5"), 0);
    CHECK (worst (table::frame (t, 1), table::frame (t, 2), size_t (N)) == 0);
    // By harmonics.
    t = old; table::apply (t, Formula ("z = (q > 1) ? in : 0"), 0);
    CHECK (table::analyse (table::frame (t, 0)).amplitude[1] < 1e-6f);
    CHECK (worst (table::frame (t, 1), table::frame (old, 1), size_t (N)) < 1e-5f);
    t = old; table::apply (t, Formula ("(q == 5) ? 0.5 : 0"), 0);
    const auto s = table::analyse (table::frame (t, 0));
    CHECK (s.amplitude[5] == Catch::Approx (0.5f).margin (1e-4)); CHECK (s.amplitude[1] < 1e-5f);
}

TEST_CASE ("Order of the images", "[quick]")
{
    const auto of = [] (const Frames& f) { std::vector<int> v; for (int k = 0; k < table::count (f); ++k) { const auto s = table::analyse (table::frame (f, k)); v.push_back (int (std::max_element (s.amplitude.begin(), s.amplitude.end()) - s.amplitude.begin())); } return v; };
    const auto five = sines ({ 1, 2, 3, 4, 5 });
    auto t = five;
    table::move (t, { 0, 1 }, 4); CHECK (of (t) == std::vector<int> { 3, 4, 1, 2, 5 });
    table::move (t, { 2, 3 }, 0); CHECK (of (t) == std::vector<int> { 1, 2, 3, 4, 5 });
    table::move (t, { 1, 3 }, 2); CHECK (t == five);
    table::remove (t, { 1, 2 }); CHECK (of (t) == std::vector<int> { 1, 4, 5 });
    table::insert (t, 1, sines ({ 7 })); CHECK (of (t) == std::vector<int> { 1, 7, 4, 5 });
    table::reverse (t); CHECK (of (t) == std::vector<int> { 5, 4, 7, 1 });
    for (auto by : { table::SortBy::PeakHarmonic, table::SortBy::Brightness, table::SortBy::HighestHarmonic }) { auto u = t; table::sort (u, by); CHECK (of (u) == std::vector<int> { 1, 4, 5, 7 }); }
    { auto u = t; for (int i = 0; i < N; ++i) table::frame (u, 0)[i] *= 0.1f; table::sort (u, table::SortBy::PeakAmount); CHECK (of (u)[0] == 5); table::sort (u, table::SortBy::Fundamental); CHECK (of (u).back() == 1); }
    { auto u = t; for (int i = 0; i < N; ++i) table::frame (u, 0)[i] = i < N / 2 ? 0.5f : -0.5f; table::sort (u, table::SortBy::Richness); CHECK (table::frame (u, 3)[10] == 0.5f); }
    { auto u = five; table::sort (u, table::SortBy::Shuffle, 4); auto v = of (u); CHECK (v != of (five)); std::sort (v.begin(), v.end()); CHECK (v == of (five)); }
    t = five; table::reduce (t, 3); CHECK (of (t) == std::vector<int> { 1, 3, 5 });
    table::keep (t, { 1, 1 }); CHECK (of (t) == std::vector<int> { 3 });
    table::remove (t, { 0, 0 }); CHECK (table::count (t) == 1);                           // never none
    Frames full (size_t (kMaxFrames) * N, 0.0f); table::insert (full, 3, five); CHECK (table::count (full) == kMaxFrames);
}

TEST_CASE ("Harmonics of an image", "[quick]")
{
    // There and back changes nothing that can be heard.
    std::mt19937 g (1); Frames x (static_cast<size_t> (N)), y = x;
    for (auto& v : x) v = float (g() % 2001) / 1000 - 1;
    table::synthesise (table::analyse (x.data()), y.data());
    CHECK (worst (x.data(), y.data(), size_t (N)) < 3e-6f);
    const auto after = [&] (table::Harmonics h, int from = 1) { auto z = x; for (auto& v : z) v *= 0.2f; table::change (z.data(), h, from, 3); return table::analyse (z.data()).amplitude; };
    { auto a = after (table::Harmonics::Saw); CHECK (a[1] / a[10] == Catch::Approx (10).epsilon (0.01)); }
    { auto a = after (table::Harmonics::KeepOdd); CHECK (a[4] < 1e-6f); CHECK (a[5] > 1e-5f); }
    { auto a = after (table::Harmonics::KeepEven); CHECK (a[5] < 1e-6f); CHECK (a[4] > 1e-5f); }
    { auto a = after (table::Harmonics::ClearLow, 20); CHECK (a[20] < 1e-6f); CHECK (a[21] > 1e-5f); }
    { auto a = after (table::Harmonics::ClearHigh, 20); CHECK (a[20] < 1e-6f); CHECK (a[19] > 1e-5f); }
    { auto a = after (table::Harmonics::OctaveUp); CHECK (a[7] < 1e-6f); CHECK (a[14] > 1e-5f); }
    { auto a = after (table::Harmonics::Fade), b = after (table::Harmonics::ZeroPhase); CHECK (b[100] > 0); CHECK (a[100] > 0); CHECK (a[100] < a[1]); }
    { auto a = after (table::Harmonics::RandomAmplitude), b = after (table::Harmonics::RandomPhase); CHECK (a[3] > 0); CHECK (b[3] > 0); }
}

TEST_CASE ("Drawing on an image", "[quick]")
{
    for (int pen = 0; pen < int (table::Pen::Count); ++pen)
    {
        std::vector<float> x (static_cast<size_t> (N)); for (int i = 0; i < N; ++i) x[size_t (i)] = i % 2 ? 0.3f : -0.1f;
        const auto old = x;
        table::draw (x.data(), 256, 512, table::Pen (pen), -0.5f, 0.75f, 2);
        INFO ("pen " << pen);
        CHECK (worst (x.data(), old.data(), 256) == 0); CHECK (worst (x.data() + 512, old.data() + 512, size_t (N) - 512) == 0); // only the cells
        CHECK (worst (x.data(), old.data(), size_t (N)) > 0.05f);
        for (float v : x) CHECK (std::fabs (v) <= 1);
        if (table::Pen (pen) == table::Pen::Line) { CHECK (x[256] == -0.5f); CHECK (x[511] == 0.75f); }
        table::draw (x.data(), 2000, 9000, table::Pen (pen), 1, 1); table::draw (x.data(), 5, 5, table::Pen (pen), 1, 1);
    }
}

TEST_CASE ("Processes on the images", "[quick]")
{
    using table::Process;
    const auto base = sines ({ 1, 3 }, 0.7f);
    for (int p = 0; p < int (Process::Count); ++p) for (int size : { 1, 16, 128, 2048 }) // nothing breaks, whatever the grid
    {
        for (auto t : { base, Frames (size_t (N), 0.0f), Frames (size_t (N) * kMaxFrames, 0.25f) })
        {
            if (table::count (t) == kMaxFrames && size != 128) continue;
            const int n = table::count (t);
            table::apply (t, { 0, n - 1 }, Process (p), size, 0);
            INFO ("process " << p << ", grid " << size);
            CHECK (t.size() % size_t (N) == 0); CHECK (table::count (t) >= 1); CHECK (table::count (t) <= kMaxFrames);
            CHECK ((table::wholeTable (Process (p)) || table::count (t) == n));
            CHECK (std::all_of (t.begin(), t.end(), [] (float v) { return std::isfinite (v) && std::fabs (v) < 4; }));
        }
    }
    const auto one = [&] (Process p, int size = 128) { auto t = base; table::apply (t, { 1, 1 }, p, size, 0); CHECK (worst (t.data(), base.data(), size_t (N)) == 0); return Frames (table::frame (t, 1), table::frame (t, 1) + N); };
    const float* x = table::frame (base, 1);
    { auto y = one (Process::Normalise); CHECK (*std::max_element (y.begin(), y.end()) == Catch::Approx (1).margin (1e-3)); }
    { auto y = one (Process::FlipVertical); CHECK (y[10] == -x[10]); }
    { auto y = one (Process::FlipHorizontal); CHECK (y[10] == x[N - 11]); }
    { auto y = one (Process::ZeroCrossing); CHECK (y[0] >= 0); CHECK (y.back() < 0); CHECK (y[0] < 0.01f); }
    { auto y = one (Process::FadeEdges); CHECK (y[0] == 0); CHECK (y.back() == 0); CHECK (y[1000] == x[1000]); }
    { auto y = one (Process::Reduce, 64); CHECK (y[63] == y[0]); CHECK (y[64] == x[64]); }
    { auto y = one (Process::AlignPhases); CHECK (y[100] == x[100]); }                    // no fundamental: left alone
    { auto t = base; table::apply (t, { 0, 0 }, Process::AlignPhases, 128, 0); CHECK (std::fabs (t[0]) < 1e-4f); CHECK (t[size_t (N) / 4] == Catch::Approx (0.8f).margin (1e-3)); }
    { auto t = base; table::apply (t, { 0, 0 }, Process::RemoveFundamental, 128, 0); CHECK (std::fabs (t[300]) < 1e-5f); }
    { auto t = base; for (auto& v : t) v += 0.1f; table::apply (t, { 0, 1 }, Process::RemoveOffset, 128, 0); CHECK (worst (t.data(), base.data(), t.size()) < 1e-5f); }
    { auto t = base; for (int i = 0; i < N; ++i) t[size_t (i)] = float (i) / N; table::apply (t, { 0, 0 }, Process::CrossfadeEdges, 64, 0); CHECK (std::fabs (t[0] - t[size_t (N) - 1]) < 1e-6f); }
    { auto t = base; for (int i = 0; i < N; ++i) t[size_t (i)] = i < 200 ? 0.5f : -0.5f; table::apply (t, { 0, 0 }, Process::LowPass, 128, 0); const auto a = table::analyse (t.data()).amplitude; CHECK (a[17] < 1e-6f); CHECK (a[15] > 1e-4f); }
    { const auto two = sines ({ 2, 6 }, 0.7f); auto t = two; table::apply (t, {}, Process::Halve, 128, 0); CHECK (table::count (t) == 4); table::apply (t, {}, Process::Double, 128, 0); CHECK (table::count (t) == 2); CHECK (worst (t.data(), two.data(), t.size()) < 0.02f); } // two turns in an image become two images
    { auto t = base; table::apply (t, {}, Process::Pwm, 128, 0); CHECK (table::count (t) == kMaxFrames); CHECK (worst (t.data(), base.data(), size_t (N)) < 1e-6f); }
    { auto t = base; for (auto& v : t) v *= 0.5f; table::apply (t, { 0, 1 }, Process::NormaliseTogether, 128, 0); CHECK (*std::max_element (t.begin(), t.end()) == Catch::Approx (1).margin (1e-3)); }
}

TEST_CASE ("Morphing between images", "[quick]")
{
    const auto base = sines ({ 1, 4 }, 1);
    for (int m = 0; m < int (table::Morph::Count); ++m)
    {
        auto t = base; table::morph (t, table::Morph (m));
        INFO ("morph " << m);
        REQUIRE (table::count (t) == kMaxFrames);
        const bool same = m <= int (table::Morph::Spectral);
        if (same) { CHECK (worst (t.data(), base.data(), size_t (N)) < 1e-5f); CHECK (worst (table::frame (t, 255), table::frame (base, 1), size_t (N)) < 1e-5f); }
        const auto s = table::analyse (table::frame (t, 128));
        CHECK (s.amplitude[1] == Catch::Approx (0.4f).margin (0.01)); CHECK (s.amplitude[4] == Catch::Approx (0.4f).margin (0.01));
        if (! same) CHECK (std::fabs (s.phase[1]) < 1e-3f);
    }
    // Opposite phases cancel in a crossfade; the spectral one keeps the level.
    Frames t = sines ({ 2 }), u = sines ({ 2 }, 3);
    t.insert (t.end(), u.begin(), u.end());
    auto a = t, b = t; table::morph (a, table::Morph::Crossfade, 3); table::morph (b, table::Morph::Spectral, 3);
    CHECK (table::analyse (table::frame (a, 1)).amplitude[2] < 0.1f); CHECK (table::analyse (table::frame (b, 1)).amplitude[2] == Catch::Approx (0.8f).margin (0.01));
}

static std::vector<float> tone (double rate, double seconds, const std::function<double (double)>& pitch, int harmonics)
{
    std::vector<float> x; double p = 0;
    for (int i = 0; i < int (rate * seconds); ++i)
    {
        const double f = pitch (i / rate); double v = 0;
        for (int h = 1; h <= harmonics && h * f < rate / 2; ++h) v += std::sin (2 * kPi * p * h) / h;
        x.push_back (float (v * 0.45)); p += f / rate;
    }
    return x;
}

TEST_CASE ("Import: a sound of known pitch gives its harmonics back", "[quick]")
{
    using table::Import;
    for (double f : { 41.2, 110.0, 440.0, 1318.5 })
    {
        const auto x = tone (44100, 1, [=] (double) { return f; }, 12);
        CHECK (table::averagePeriod (x, 44100) == Catch::Approx (44100 / f).epsilon (0.002));
        for (auto how : { Import::Average, Import::Follow, Import::FollowZero, Import::Estimate })
        {
            const auto r = table::fromAudio (x, 44100, how);
            INFO (f << " Hz, " << table::name (how) << ": " << r.error);
            REQUIRE (r.error.empty());
            CHECK (table::count (r.frames) > 20);
            const auto a = table::analyse (table::frame (r.frames, table::count (r.frames) / 2)).amplitude;
            CHECK (a[1] == Catch::Approx (0.45).epsilon (0.05));
            for (int h = 2; h <= 12 && h * f < 9000; ++h) CHECK (a[size_t (h)] == Catch::Approx (0.45 / h).epsilon (how == Import::Estimate ? 0.05 : 0.15));
        }
    }
    // A gliding pitch: followed, each turn starts at the same place; without, it drifts.
    const auto x = tone (48000, 1.5, [] (double t) { return 100 * std::exp2 (t / 3); }, 8);
    const auto drift = [] (const Frames& f) { double w = 0; for (int k = 8; k < table::count (f) - 8; ++k) w = std::max (w, std::fabs (std::remainder (double (table::analyse (table::frame (f, k)).phase[1] - table::analyse (table::frame (f, k - 1)).phase[1]), 2 * kPi))); return w; };
    CHECK (drift (table::fromAudio (x, 48000, Import::FollowZero).frames) < 0.1);
    CHECK (drift (table::fromAudio (x, 48000, Import::Follow).frames) < 0.15);
    CHECK (drift (table::fromAudio (x, 48000, Import::Average).frames) > 0.2);
}

TEST_CASE ("Import: sizes, FFT, damaged and silent sounds", "[quick]")
{
    using table::Import;
    // 2048 samples a turn: nothing is touched.
    std::mt19937 g (9); std::vector<float> x; for (int i = 0; i < 5 * N; ++i) x.push_back (float (g() % 2001) / 1000 - 1);
    CHECK (table::fromAudio (x, 44100, Import::Fixed, N).frames == x);
    CHECK (table::count (table::fromAudio (x, 44100, Import::Fixed, 1024).frames) == 10);
    CHECK (table::count (table::fromAudio (x, 44100, Import::Fixed, 2).frames) == kMaxFrames);
    CHECK (table::sizeFromText ("2048") == 2048); CHECK (table::sizeFromText ("600.5") == Catch::Approx (600.5)); CHECK (table::sizeFromText ("A3") == Catch::Approx (44100.0 / 440)); CHECK (table::sizeFromText ("c#1", 48000) == Catch::Approx (48000 / 69.2957).epsilon (1e-4));
    for (const char* t : { "", "x", "A", "H2", "1", "12a", "sin(x)", "C12", "-5" }) CHECK (table::sizeFromText (t) == 0);
    // FFT: a sine on band 20 of 1024 becomes harmonic 20.
    std::vector<float> s; for (int i = 0; i < 20000; ++i) s.push_back (0.5f * float (std::sin (2 * kPi * 20 * i / 1024)));
    const auto r = table::fromAudio (s, 44100, Import::Fft1024);
    const auto a = table::analyse (table::frame (r.frames, 10)).amplitude;
    CHECK (a[20] == Catch::Approx (0.5f).margin (0.01)); CHECK (a[25] < 0.001f);
    for (int how = 0; how < int (Import::Count); ++how) for (int kind = 0; kind < 5; ++kind)
    {
        std::vector<float> y (kind == 0 ? 0u : kind == 1 ? 40u : 30000u, 0.0f);
        if (kind == 3) for (auto& v : y) v = float (g() % 2001) / 1000 - 1;
        if (kind == 4) { y = tone (44100, 0.6, [] (double) { return 200.0; }, 5); y[100] = std::numeric_limits<float>::quiet_NaN(); y[5000] = std::numeric_limits<float>::infinity(); }
        const auto q = table::fromAudio (y, 44100, Import (how));
        INFO ("mode " << how << ", sound " << kind << ": " << q.error);
        CHECK (q.error.empty() == ! q.frames.empty());
        CHECK (table::count (q.frames) <= kMaxFrames);
        CHECK (std::all_of (q.frames.begin(), q.frames.end(), [] (float v) { return std::isfinite (v); }));
    }
    // Single turns of any length, and pictures.
    std::vector<std::vector<float>> turns; for (int n : { 600, 2048, 5000 }) { turns.emplace_back(); for (int i = 0; i < n; ++i) turns.back().push_back (0.7f * float (std::sin (2 * kPi * 3 * i / n))); }
    const auto c = table::fromCycles (turns);
    REQUIRE (table::count (c.frames) == 3);
    for (int k = 0; k < 3; ++k) CHECK (table::analyse (table::frame (c.frames, k)).amplitude[3] == Catch::Approx (0.7f).margin (0.005));
    std::vector<float> picture (64 * 300, 0.0f); for (int i = 32; i < 64; ++i) picture[size_t (64 * 299 + i)] = 1;
    const auto p = table::fromPicture (picture, 64, 300);
    CHECK (table::count (p) == kMaxFrames); CHECK (p[100] == 0); CHECK (table::frame (p, 255)[10] == Catch::Approx (-0.5f).margin (1e-3)); CHECK (table::frame (p, 255)[2000] == Catch::Approx (0.5f).margin (1e-3));
}

TEST_CASE ("Export then import again without loss", "[quick]")
{
    std::mt19937 g (2); Frames f; for (int i = 0; i < 7 * N; ++i) f.push_back (float (int (g()) / 2147483648.0));
    const auto w = table::toWav (f);
    CHECK (table::frameSizeIn (w.data(), w.size()) == 2048);
    CHECK (w.size() % 2 == 0);
    CHECK (std::memcmp (w.data() + w.size() - f.size() * 4, f.data(), f.size() * 4) == 0);
    uint32_t riff; std::memcpy (&riff, w.data() + 4, 4); CHECK (riff + 8 == w.size());
    for (size_t cut = 0; cut < 120; ++cut) CHECK (table::frameSizeIn (w.data(), cut) >= 0);
    auto bad = w; for (int i = 0; i < 2000; ++i) { bad[g() % 100] = (unsigned char) g(); CHECK (table::frameSizeIn (bad.data(), bad.size()) >= 0); }
}

TEST_CASE ("A table shares its images with the one before", "[quick]")
{
    std::vector<float> s; Random r; for (int i = 0; i < 256 * kFrameSize; ++i) s.push_back (r.bi());
    const auto clock = [] { return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count(); };
    double t = clock(); const auto a = Wavetable::create ("a", s); const double whole = clock() - t;
    CHECK (a->source() == s);
    auto u = s; u[5000] = 0.5f; table::move (u, { 10, 20 }, 100);
    t = clock(); const auto b = Wavetable::create ("b", u, a.get()); const double part = clock() - t;
    CAPTURE (whole, part);
    CHECK (part < whole / 4);
    CHECK (b->source() == u);
    int same = 0; for (int k = 0; k < 256; ++k) for (int j = 0; j < 256; ++j) same += b->row (k, 0) == a->row (j, 0);
    CHECK (same == 255);
    const auto fresh = Wavetable::create ("b", u);
    for (int k : { 0, 2, 50, 89, 95, 255 }) for (int l = 0; l < Wavetable::levels; ++l) CHECK (std::equal (b->row (k, l) - 1, b->row (k, l) + (1 << Wavetable::bits (l)) + 3, fresh->row (k, l) - 1));
    // Packed for undo, and back.
    const auto p = a->packed(); CHECK_FALSE (p->playable()); CHECK (p->source() == s); CHECK (p->name() == "a");
    const auto back = Wavetable::unpacked (p, b.get()); CHECK (back->playable()); CHECK (back->row (0, 3) == a->row (0, 3));
    CHECK (std::equal (back->row (2, 0), back->row (2, 0) + 8192, a->row (2, 0)));
    CHECK (Wavetable::unpacked (a, nullptr) == a);
    if (std::getenv ("HOULE_VERBOSE")) std::printf ("whole table %.0f ms, one image %.1f ms\n", whole, part);
}
