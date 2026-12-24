#include "Helpers.h"
#include "Sounds.h"
#include "plugin/Modules.h"
#include <functional>
#include <random>
using namespace luma;
using namespace luma::FxP;
using Setup = std::function<void (Engine&, Patch&)>;

static void put (Engine& e, int i, float real) { e.setParam (i, e.info (i).toNorm (real)); }
static Rendered play (const Setup& how, double seconds = 1, int block = 256, const std::vector<Note>& notes = { { 0, 0.7, 45 }, { 0.1, 0.8, 57 } })
{
    Engine e;
    Patch p;
    how (e, p);
    e.setPatch (p);
    return render (e, 48000, seconds, block, notes);
}
static void add (Engine& e, Patch& p, std::vector<int>& list, int slot, int type)
{
    p.fx.slots[size_t (slot)].type = type; list.push_back (slot);
    e.setPatch (p);
    for (int k = 0; k < P::FxSlotParams; ++k) e.setParam (P::fx (slot, k), e.info (P::fx (slot, k)).defaultNorm());
}
static double apart (const Rendered& a, const Rendered& b) { return std::max (analysis::differenceDb (a.l, b.l), analysis::differenceDb (a.r, b.r)); }
static Rendered sum (Rendered a, const Rendered& b, float k = 1) { for (size_t i = 0; i < a.l.size(); ++i) { a.l[i] += b.l[i] * k; a.r[i] += b.r[i] * k; } return a; }
static double loud (const Rendered& a) { return analysis::db (std::max (analysis::level (a.l.data(), a.l.size()).rms, analysis::level (a.r.data(), a.r.size()).rms)); }

// Level of one partial, over a whole number of its periods and of those of the others.
static double partial (const float* x, int n, double hz)
{
    double a = 0, b = 0;
    for (int i = 0; i < n; ++i) { const double t = 2 * kPi * hz * i / 48000; a += double (x[i]) * std::cos (t); b += double (x[i]) * std::sin (t); }
    return analysis::db (2 * std::hypot (a, b) / n);
}

// The case of SPEC 7.11: A and B in filter 1 towards Main, C in filter 2 towards Bus 1, Noise towards Bus 2 without effect.
static Setup routing (std::initializer_list<int> parts, const Setup& more = {})
{
    return [parts = std::vector<int> (parts), more] (Engine& e, Patch& p)
    {
        const auto has = [&] (int k) { return std::find (parts.begin(), parts.end(), k) != parts.end() ? 1.0f : 0.0f; };
        for (int o = 0; o < 3; ++o) { put (e, P::osc (o, P::OscOn), o < 2 ? has (0) : has (1)); put (e, P::osc (o, P::OscPhaseRandom), 0); put (e, P::osc (o, P::OscPosition), 0.3f); put (e, P::osc (o, P::OscSemi), float (o * 5)); put (e, P::osc (o, P::OscLevel), 0.5f); }
        put (e, P::noise (P::NoiseOn), has (2)); put (e, P::noise (P::NoiseStartRandom), 0); put (e, P::noise (P::NoiseLevel), 0.3f);
        put (e, P::filter (0, P::FltOn), has (0)); put (e, P::filter (0, P::FltCutoff), 700); put (e, P::filter (0, P::FltRes), 0.4f);
        put (e, P::filter (1, P::FltOn), has (1)); put (e, P::filter (1, P::FltCutoff), 1900);
        put (e, P::osc (2, P::OscBalance), 1); put (e, P::noise (P::NoiseRoute), 1);
        put (e, P::strip (P::numSources + 1, P::StripOut), P::ToBus1); put (e, P::strip (P::SourceNoise, P::StripOut), P::ToBus2);
        if (more) more (e, p);
    };
}

TEST_CASE ("mixer_routing", "[quick]")
{
    const auto all = play (routing ({ 0, 1, 2 })), ab = play (routing ({ 0 })), c = play (routing ({ 1 })), noise = play (routing ({ 2 }));
    for (auto* r : { &ab, &c, &noise }) CHECK (loud (*r) > -50);
    double worst = apart (all, sum (sum (ab, c), noise));
    // And each by its own way: what acts on one leaves the others exactly as they were.
    const auto without = [&] (const Rendered& part, float gain, const Setup& change) { worst = std::max (worst, apart (play (routing ({ 0, 1, 2 }, change)), sum (all, part, gain))); };
    without (c, -1, [] (Engine& e, Patch&) { put (e, P::mixStrip (P::ToBus1, P::MixMute), 1); });
    without (noise, -1, [] (Engine& e, Patch&) { put (e, P::mixStrip (P::ToBus2, P::MixMute), 1); });
    without (ab, -1, [] (Engine& e, Patch&) { put (e, P::strip (P::numSources, P::StripMute), 1); });
    without (c, -1, [] (Engine& e, Patch&) { put (e, P::strip (2, P::StripMute), 1); });
    without (c, -2, [] (Engine& e, Patch& p) { add (e, p, p.fx.racks[1], 0, FxKind::Utility); put (e, P::fx (0, P::FxFirst + int (UtilInvertLeft)), 1); put (e, P::fx (0, P::FxFirst + int (UtilInvertRight)), 1); });
    without (ab, -2, [] (Engine& e, Patch& p) { add (e, p, p.fx.racks[0], 0, FxKind::Utility); put (e, P::fx (0, P::FxFirst + int (UtilInvertLeft)), 1); put (e, P::fx (0, P::FxFirst + int (UtilInvertRight)), 1); });
    measure ("mixer_routing", worst, "<=", -100, "dB");
}

TEST_CASE ("Mixer: sends, direct, and buses that feed each other", "[quick]")
{
    const Setup base = [] (Engine& e, Patch&) { put (e, P::osc (0, P::OscPhaseRandom), 0); put (e, P::osc (0, P::OscLevel), 0.5f); };
    const auto with = [&] (const Setup& more) { return play ([&] (Engine& e, Patch& p) { base (e, p); more (e, p); }); };
    const auto dry = play (base), nothing = Rendered { std::vector<float> (dry.l.size()), std::vector<float> (dry.r.size()) };
    const auto invert = [] (Engine& e, Patch& p, int rack, int slot) { add (e, p, p.fx.racks[size_t (rack)], slot, FxKind::Utility); for (int k : { UtilInvertLeft, UtilInvertRight }) put (e, P::fx (slot, P::FxFirst + k), 1); };
    // Nowhere: nothing. To a bus or direct: the same as before.
    CHECK (apart (with ([] (Engine& e, Patch&) { put (e, P::strip (0, P::StripOut), P::Nowhere); }), nothing) < -200);
    for (int to : { P::ToBus1, P::ToBus2, P::ToDirect }) CHECK (apart (with ([to] (Engine& e, Patch&) { put (e, P::strip (0, P::StripOut), float (to)); }), dry) < -120);
    // Direct does not go through the effects of Main, a bus only when it is asked to.
    CHECK (apart (with ([&] (Engine& e, Patch& p) { invert (e, p, 0, 0); put (e, P::strip (0, P::StripOut), P::ToDirect); }), dry) < -120);
    CHECK (apart (with ([&] (Engine& e, Patch& p) { invert (e, p, 0, 0); put (e, P::strip (0, P::StripOut), P::ToBus1); }), dry) < -120);
    CHECK (apart (sum (with ([&] (Engine& e, Patch& p) { invert (e, p, 0, 0); put (e, P::strip (0, P::StripOut), P::ToBus1); put (e, P::busOut (0), P::BusToMainEffects); }), dry), nothing) < -100);
    // Inside out: what is sent to an inverted bus takes away as much as it was sent.
    // Amounts: 40 % to the main mix, 70 % past the effects.
    CHECK (apart (with ([&] (Engine& e, Patch& p) { invert (e, p, 0, 0); put (e, P::strip (0, P::StripAmount), 0.4f); put (e, P::strip (0, P::StripDirect), 0.7f); }), sum (nothing, dry, 0.49f - 0.16f)) < -100);
    // The first filter silenced in series: nothing goes on to the second one, which gives what it gives without any source.
    const auto series = [] (float level) { return [level] (Engine& e, Patch&) { put (e, P::osc (0, P::OscLevel), level); put (e, P::filter (0, P::FltOn), 1); put (e, P::filter (1, P::FltOn), 1); put (e, P::FilterSeries, 1); put (e, P::strip (P::numSources, P::StripMute), 1); }; };
    CHECK (apart (with (series (0.5f)), with (series (0))) < -200);
    const auto sent = with ([&] (Engine& e, Patch& p) { invert (e, p, 1, 0); put (e, P::strip (0, P::StripBus1), 1); });
    CHECK (apart (sent, nothing) < -100);
    // One bus into the other, both ways; and both at once does not go round.
    for (int b = 0; b < 2; ++b)
        CHECK (apart (sum (with ([&] (Engine& e, Patch& p) { invert (e, p, 2 - b, 0); put (e, P::strip (0, P::StripOut), float (P::ToBus1 + b)); put (e, P::busOut (b), P::BusToOther); }), dry), nothing) < -100);
    const auto round = with ([] (Engine& e, Patch&) { put (e, P::strip (0, P::StripOut), P::ToBus1); put (e, P::busOut (0), P::BusToOther); put (e, P::busOut (1), P::BusToOther); });
    CHECK (apart (round, dry) < -120);
    // Balance, as everywhere.
    const auto left = with ([] (Engine& e, Patch&) { put (e, P::mixStrip (P::ToMain, P::MixPan), -1); });
    CHECK (analysis::differenceDb (left.l, dry.l) < -100); CHECK (analysis::differenceDb (left.r, nothing.r) < -120);
}

TEST_CASE ("Mixer: a bus rings on after its notes, then costs nothing", "[quick]")
{
    Engine e;
    Patch p;
    put (e, P::strip (0, P::StripOut), P::ToBus1); put (e, P::env (0, P::EnvRelease), 0.01f);
    add (e, p, p.fx.racks[1], 0, FxKind::Reverb);
    const auto y = render (e, 48000, 14, 512, { { 0, 0.2, 50 } });
    CHECK (analysis::level (y.l.data() + 24000, 4800).peak > 1e-4);
    CHECK (analysis::level (y.l.data() + 48000 * 13, 48000).peak == 0);
}

TEST_CASE ("splitters", "[quick]")
{
    // Nothing in the lanes: the original, but for the phase.
    double worst = 0;
    std::vector<float> l (65536), r (65536);
    l[100] = 1; r[300] = 0.7f;
    for (int type : { int (FxKind::SplitLowHigh), int (FxKind::SplitThree), int (FxKind::SplitMidSide) })
        for (double rate : { 44100.0, 96000.0 })
        {
            auto fx = makeEffect (type);
            fx->prepare (rate);
            std::array<float, kFxParams> v {};
            const auto& list = fxTypes()[size_t (type)].params;
            for (size_t i = 0; i < list.size(); ++i) v[i] = list[i].def;
            auto a = l, b = r;
            for (size_t i = 0; i < l.size(); i += kTick)
            {
                Effect::Lanes lanes;
                fx->step (v.data(), 1, kTick, {}, nullptr);
                fx->split (a.data() + i, b.data() + i, lanes, kTick);
                fx->join (lanes, a.data() + i, b.data() + i, kTick);
            }
            if (type == FxKind::SplitMidSide) { measure ("splitter_mid_side", std::max (analysis::differenceDb (a, l), analysis::differenceDb (b, r)), "<=", -120, "dB"); continue; }
            const auto gain = [&] (const std::vector<float>& x) { std::vector<std::complex<double>> s (x.begin(), x.end()); Fft (65536).forward (s.data()); return s; };
            const auto g = gain (a), h = gain (b);
            for (int k = 1; k < 32768; ++k)
                if (const double hz = k * rate / 65536; hz >= 20 && hz <= 20000) worst = std::max ({ worst, std::fabs (analysis::db (std::abs (g[size_t (k)]))), std::fabs (analysis::db (std::abs (h[size_t (k)]) / 0.7)) });
        }
    measure ("splitters", worst, "<=", 0.1, "dB");
}

TEST_CASE ("Splitters: an effect works in its lane only", "[quick]")
{
    // Two sines, one on each side of the crossover; the low lane is silenced.
    for (int kind = 0; kind < 2; ++kind)
    {
        const int type = kind == 0 ? FxKind::SplitLowHigh : FxKind::SplitMidSide;
        Racks racks;
        racks.prepare (48000);
        FxPatch p;
        p.slots[0].type = type; p.slots[1].type = FxKind::Utility; p.racks[0] = { 0 }; p.slots[0].lanes[0] = { 1 };
        racks.setPatch (p);
        std::vector<float> values (static_cast<size_t> (P::Count));
        for (int s = 0; s < 2; ++s) for (int k = 0; k < P::FxSlotParams; ++k) if (const auto* m = fxMeaning (P::fx (s, k), p.slots[size_t (s)].type)) values[size_t (P::fx (s, k))] = m->toNorm (m->def);
        values[size_t (P::fx (1, P::FxFirst + int (UtilGain)))] = -96;
        values[size_t (P::fx (0, P::FxOn))] = values[size_t (P::fx (1, P::FxOn))] = 1;
        if (type == FxKind::SplitLowHigh) values[size_t (P::fx (0, P::FxFirst))] = fxTypes()[size_t (type)].params[0].toNorm (1000); // between the two tones
        std::vector<float> l (48000), r (48000);
        for (size_t i = 0; i < l.size(); ++i) { const double t = double (i) / 48000; l[i] = float (0.4 * std::sin (2 * kPi * 50 * t) + 0.3 * std::sin (2 * kPi * 5000 * t)); r[i] = kind == 0 ? l[i] : float (0.4 * std::sin (2 * kPi * 50 * t) - 0.3 * std::sin (2 * kPi * 5000 * t)); }
        racks.reset();
        for (size_t i = 0; i < l.size(); i += kTick) { const AudioThreadScope watched; racks.look(); racks.step (values.data() + P::fxBase, kTick, {}); racks.render (0, l.data() + i, r.data() + i, kTick); }
        const auto at = [&] (double hz) { return partial (l.data() + 24000, 24000, hz); };
        CAPTURE (kind, at (50), at (5000));
        CHECK (at (50) < -80);
        CHECK (std::fabs (at (5000) - analysis::db (0.3)) < 0.1);
    }
}

TEST_CASE ("convolution", "[quick]")
{
    // Against the sum, sample by sample; from the first one on, at any size of block.
    std::mt19937 dice (5);
    std::uniform_real_distribution<float> any (-1, 1);
    std::vector<float> h[2] { std::vector<float> (30000), std::vector<float> (30000) }, x[2] { std::vector<float> (60000), std::vector<float> (60000) };
    for (int c = 0; c < 2; ++c) { for (size_t i = 0; i < h[c].size(); ++i) h[c][i] = any (dice) * std::exp (-float (i) / 9000); for (auto& v : x[c]) v = any (dice) * 0.2f; }
    const auto s = Sample::create ("Noise", 48000, h[0], h[1]);
    const auto ir = Impulse::of (s, 48000);
    double energy = 0;
    for (int c = 0; c < 2; ++c) for (float v : h[c]) energy += double (v) * double (v);
    double worst = -300;
    for (int block : { 16, 7 })
    {
        Convolver engine;
        engine.prepare (48000); engine.clear();
        auto y = std::array { x[0], x[1] };
        for (int i = 0; i < 60000; i += block) { const AudioThreadScope watched; engine.process (*ir, y[0].data() + i, y[1].data() + i, std::min (block, 60000 - i)); }
        for (int c = 0; c < 2; ++c)
        {
            // The scale is that of the response, whatever it is: it is measured on the way.
            std::vector<double> want (60000);
            for (size_t i = 0; i < want.size(); i += 13) for (size_t k = 0; k <= std::min (i, h[c].size() - 1); ++k) want[i] += double (h[c][k]) * double (x[c][i - k]);
            double a = 0, b = 0;
            for (size_t i = 0; i < want.size(); i += 13) { a += want[i] * double (y[size_t (c)][i]); b += want[i] * want[i]; }
            const double k = a / b;
            double off = 0, top = 0;
            for (size_t i = 0; i < want.size(); i += 13) { off = std::max (off, std::fabs (double (y[size_t (c)][i]) - k * want[i])); top = std::max (top, std::fabs (k * want[i])); }
            worst = std::max (worst, analysis::db (off / top));
            CHECK (std::fabs (analysis::db (k * std::sqrt (energy / 2))) < 1);
        }
    }
    measure ("convolution", worst, "<=", -90, "dB");
}

TEST_CASE ("Frequency shifter: every partial moves by as much, on one side only", "[quick]")
{
    for (float balance : { 0.0f, 1.0f })
        for (double hz : { 60.0, 1000.0, 9000.0 })
        {
            auto fx = makeEffect (FxKind::Shifter);
            fx->prepare (48000);
            std::array<float, kFxParams> v {};
            const auto& list = fxTypes()[size_t (FxKind::Shifter)].params;
            for (size_t i = 0; i < list.size(); ++i) v[i] = list[i].def;
            v[ShiftAmount] = 0.5f; v[ShiftRange] = 100; v[ShiftBalance] = balance;
            std::vector<float> l (96000), r (96000);
            for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.5f * float (std::sin (2 * kPi * hz * double (i) / 48000));
            for (size_t i = 0; i < l.size(); i += kTick) { const AudioThreadScope watched; fx->step (v.data(), 1, kTick, {}, nullptr); fx->process (l.data() + i, r.data() + i, kTick); }
            const auto at = [&] (double f) { return partial (l.data() + 48000, 48000, std::fabs (f)); };
            CAPTURE (balance, hz, at (hz - 50), at (hz), at (hz + 50));
            const double wanted = at (balance > 0.5f ? hz + 50 : hz - 50), other = at (balance > 0.5f ? hz - 50 : hz + 50);
            CHECK (std::fabs (wanted - analysis::db (0.5)) < 0.2);
            CHECK (other < -70); CHECK (at (hz) < -70);
        }
}

TEST_CASE ("The shifter that feeds itself never grows, and dies out", "[quick]")
{
    for (float balance : { 0.0f, 0.3f, 0.5f, 1.0f })
        for (float shift : { 0.0f, 0.2f })
            for (float spread : { 0.0f, 0.5f })
            {
                CAPTURE (balance, shift, spread);
                auto fx = makeEffect (FxKind::Shifter);
                fx->prepare (48000);
                std::array<float, kFxParams> v {};
                const auto& list = fxTypes()[size_t (FxKind::Shifter)].params;
                for (size_t i = 0; i < list.size(); ++i) v[i] = list[i].def;
                v[ShiftAmount] = shift; v[ShiftBalance] = balance; v[ShiftSpread] = spread; v[ShiftFeedback] = 1; v[ShiftTime] = 0.01f;
                std::mt19937 dice (1); std::uniform_real_distribution<float> any (-0.5f, 0.5f);
                float top = 0, end = 0;
                for (int k = 0; k < 48000 * 30 / kTick; ++k)
                {
                    float l[kTick], r[kTick];
                    for (int i = 0; i < kTick; ++i) l[i] = r[i] = k < 480 ? any (dice) : 0;
                    { const AudioThreadScope watch; fx->step (v.data(), 1, kTick, {}, nullptr); fx->process (l, r, kTick); }
                    for (int i = 0; i < kTick; ++i) { const float x = std::max (std::fabs (l[i]), std::fabs (r[i])); top = std::max (top, x); if (k > 48000 * 29 / kTick) end = std::max (end, x); if (! std::isfinite (x)) top = 1e9f; }
                }
                CHECK (top < 20); CHECK (end < 1e-3f);
            }
}

TEST_CASE ("The first note through a convolution keeps its attack", "[quick]")
{
    auto fx = makeEffect (FxKind::Convolution);
    fx->prepare (48000);
    std::vector<float> one (64, 0.0f); one[0] = 1; auto two = one;
    FxCurves c { ShapeTable(), ShapeTable(), Impulse::of (Sample::create ("one", 48000, std::move (one), std::move (two)), 48000), DrawnFilter::usual() };
    std::array<float, kFxParams> v {};
    const auto& list = fxTypes()[size_t (FxKind::Convolution)].params;
    for (size_t i = 0; i < list.size(); ++i) v[i] = list[i].def;
    for (int again = 0; again < 2; ++again)
    {
        if (again) fx->reset();
        std::vector<float> l (480), r (480), was;
        for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.5f * std::sin (float (i) * 0.13f + 1);
        was = l;
        for (size_t i = 0; i < l.size(); i += kTick) { const AudioThreadScope watch; fx->step (v.data(), 1, kTick, {}, &c); fx->process (l.data() + i, r.data() + i, kTick); }
        CHECK (analysis::level (l.data(), 48).peak > 0.9 * analysis::level (was.data(), 48).peak);
    }
}

TEST_CASE ("click_mixer", "[quick]")
{
    const auto top = [] (const std::function<void (Engine&, Patch&, int)>& at)
    {
        Engine e;
        Patch p;
        put (e, P::osc (0, P::OscPhaseRandom), 0); put (e, P::osc (0, P::OscPosition), 0); put (e, P::osc (0, P::OscLevel), 0.4f);
        std::vector<float> l (96000), r (96000);
        e.prepare (48000);
        const MidiEvent on { 0, 0x90, 45, 100 };
        for (int b = 0; b < 750; ++b) { at (e, p, b); const AudioThreadScope watched; e.process (l.data() + b * 128, r.data() + b * 128, 128, &on, b == 0, {}); }
        double m = 0;
        for (auto* x : { &l, &r }) for (size_t i = 4804; i < x->size(); ++i) m = std::max (m, std::fabs (double ((*x)[i]) - 4.0 * (*x)[i - 1] + 6.0 * (*x)[i - 2] - 4.0 * (*x)[i - 3] + (*x)[i - 4]));
        return analysis::db (m);
    };
    double worst = -300;
    std::string where;
    const auto look = [&] (const std::string& name, const std::function<void (Engine&, Patch&, int)>& f) { const double d = top (f); if (std::getenv ("LUMA_VERBOSE")) std::printf ("%-28s %7.1f\n", name.c_str(), d); if (d > worst) { worst = d; where = name; } };
    const auto flip = [&] (int param, float a, float b, const Setup& start = {}) { look (registry()[size_t (param)].id, [=] (Engine& e, Patch& p, int i) { if (i == 0) { if (start) start (e, p); put (e, param, a); } if (i % 40 == 20) put (e, param, i % 80 == 20 ? b : a); }); };
    for (int to = P::ToBus1; to <= P::Nowhere; ++to) flip (P::strip (0, P::StripOut), 0, float (to));
    flip (P::strip (0, P::StripAmount), 1, 0.3f); flip (P::strip (0, P::StripDirect), 0, 1);
    flip (P::strip (P::numSources, P::StripMute), 0, 1, [] (Engine& e, Patch&) { for (int f = 0; f < 2; ++f) { put (e, P::filter (f, P::FltOn), 1); put (e, P::filter (f, P::FltCutoff), 4000); } put (e, P::FilterSeries, 1); });
    flip (P::strip (0, P::StripMute), 0, 1); flip (P::strip (0, P::StripBus1), 0, 1); flip (P::strip (0, P::StripBus2), 0, 1);
    flip (P::mixStrip (0, P::MixMute), 0, 1); flip (P::mixStrip (0, P::MixLevel), 1, 0.2f); flip (P::mixStrip (0, P::MixPan), 0, 1);
    const Setup bus = [] (Engine& e, Patch&) { put (e, P::strip (0, P::StripOut), P::ToBus1); };
    for (int to = 1; to < P::busPlaces; ++to) flip (P::busOut (0), 0, float (to), bus);
    flip (P::mixStrip (1, P::MixMute), 0, 1, bus); flip (P::mixStrip (1, P::MixPan), 0, -1, bus);
    // The two buses exchange who feeds whom.
    look ("round", [&] (Engine& e, Patch& p, int i) { if (i == 0) bus (e, p); if (i % 40 == 20) { put (e, P::busOut (0), i % 80 == 20 ? 2.0f : 0.0f); put (e, P::busOut (1), i % 80 == 20 ? 0.0f : 2.0f); } });
    // Filters towards a bus.
    const Setup filter = [] (Engine& e, Patch&) { put (e, P::filter (0, P::FltOn), 1); put (e, P::filter (0, P::FltCutoff), 4000); };
    flip (P::strip (P::numSources, P::StripOut), 0, 1, filter); flip (P::strip (P::numSources, P::StripMute), 0, 1, filter); flip (P::filterPan (0), 0, 1, filter);
    // A module goes in a lane, then out of it; and the splitter comes and goes with what it holds.
    look ("lanes", [] (Engine& e, Patch& p, int i)
    {
        if (i == 0) { add (e, p, p.fx.racks[0], 0, FxKind::SplitLowHigh); add (e, p, p.fx.racks[0], 1, FxKind::Chorus); }
        if (i % 40 == 20) { const bool in = i % 80 == 20; p.fx.racks[0] = in ? std::vector<int> { 0 } : std::vector<int> { 0, 1 }; p.fx.slots[0].lanes[0] = in ? std::vector<int> { 1 } : std::vector<int>(); e.setPatch (p); }
    });
    look ("splitter off", [] (Engine& e, Patch& p, int i)
    {
        if (i == 0) { add (e, p, p.fx.racks[0], 0, FxKind::SplitLowHigh); add (e, p, p.fx.slots[0].lanes[0], 1, FxKind::Chorus); }
        if (i % 40 == 20) put (e, P::fx (0, P::FxOn), i % 80 == 20 ? 0.0f : 1.0f);
    });
    // Another response, and another length.
    look ("impulse", [] (Engine& e, Patch& p, int i) { if (i == 0) add (e, p, p.fx.racks[0], 0, FxKind::Convolution); if (i % 40 == 20) { p.fx.slots[0].impulse = Sample::room (i % 80 == 20 ? 1 : 0); e.setPatch (p); } });
    look ("impulse length", [] (Engine& e, Patch& p, int i) { if (i == 0) add (e, p, p.fx.racks[0], 0, FxKind::Convolution); if (i % 40 == 20) put (e, P::fx (0, P::FxFirst + int (ConvLength)), i % 80 == 20 ? 0.1f : 1.0f); });
    CAPTURE (where);
    measure ("click_mixer", worst, "<=", -60, "dB");
}

TEST_CASE ("lfo_kinds", "[quick]")
{
    // Each kind moves its two outputs, apart from each other, and gives the same render at any size of block.
    double worst = -300;
    for (int kind = LfoKind::Path; kind < LfoKind::Count; ++kind)
        for (int mode = 0; mode < 3; ++mode)
        {
            const auto with = [&] (int source, int block)
            {
                return play ([&] (Engine& e, Patch& p)
                {
                    put (e, P::osc (0, P::OscPhaseRandom), 0); put (e, P::lfo (0, P::LfoType), float (kind)); put (e, P::lfo (0, P::LfoMode), float (mode)); put (e, P::lfo (0, P::LfoSync), 0); put (e, P::lfo (0, P::LfoRate), 5);
                    if (source) { p.routes[0] = { source, Source::None, P::osc (0, P::OscLevel) }; put (e, P::osc (0, P::OscLevel), 0.2f); put (e, P::matrix (0), 0.6f); }
                }, 1, block);
            };
            const auto x = with (Source::Lfo1, 256), y = with (Source::LfoY1, 256), none = with (0, 256);
            CAPTURE (kind, mode);
            CHECK (apart (x, none) > -40); CHECK (apart (y, none) > -40); CHECK (apart (x, y) > -40);
            CHECK (analysis::level (x.l.data(), x.l.size()).nan == 0);
            worst = std::max ({ worst, apart (x, with (Source::Lfo1, 37)), apart (y, with (Source::LfoY1, 1000)) });
        }
    measure ("lfo_kinds", worst, "<=", -100, "dB");

    // Always between 0 and 1, never the same turn twice in a row, and no jump where the course starts again.
    for (int kind : { int (LfoKind::Lorenz), int (LfoKind::Rossler) })
    {
        double low[2] { 1, 1 }, high[2] {}, jump = 0;
        float px = -1, py = -1;
        for (int i = 0; i < 520 * 200; ++i)
        {
            float x, y;
            chaosAt (kind, i / 200.0, x, y);
            low[0] = std::min (low[0], double (x)); high[0] = std::max (high[0], double (x)); low[1] = std::min (low[1], double (y)); high[1] = std::max (high[1], double (y));
            if (px >= 0) jump = std::max ({ jump, double (std::fabs (x - px)), double (std::fabs (y - py)) });
            px = x; py = y;
        }
        CAPTURE (kind, low[0], high[0], low[1], high[1], jump);
        for (int k = 0; k < 2; ++k) { CHECK (low[k] >= 0); CHECK (low[k] < 0.02); CHECK (high[k] <= 1); CHECK (high[k] > 0.98); }
        CHECK (jump < 0.12);
    }
}

TEST_CASE ("filter_drawn", "[quick]")
{
    // At the corners, the filters that were drawn, against the theory of each element; between them, stable.
    const double rate = 96000;
    const auto d = DrawnFilter::make ({ std::vector<DrawnElement> { { DrawnElement::Low, 800, 1.5f } }, { { DrawnElement::High, 300, 0.7f }, { DrawnElement::Bell, 2000, 4, 15 } },
                                        { { DrawnElement::Band, 1200, 3 } }, { { DrawnElement::Notch, 900, 2 }, { DrawnElement::Bell, 5000, 1, -12 }, { DrawnElement::Low, 9000, 0.6f } } });
    std::vector<float> f, got;
    for (double hz = 30; hz < 18000; hz *= 1.09) f.push_back (float (hz));
    got.resize (f.size());
    double worst = 0;
    for (int c = 0; c < 4; ++c)
        for (double move : { 1.0, 0.5 })
        {
            FilterSettings s;
            s.type = findFilterType ("drawn"); s.cutoff = float (1000 * move); s.resonance = 0; s.var = float (c & 1); s.y = float (c >> 1); s.drawn = d.get();
            filterResponse (s, rate, f.data(), got.data(), int (f.size()));
            for (size_t i = 0; i < f.size(); ++i)
            {
                std::complex<double> h = 1;
                for (auto& e : d->states[size_t (c)])
                {
                    const double A = e.kind == DrawnElement::Bell ? std::pow (10.0, double (e.gain) / 40) : 1, k = 1 / (double (e.q) * A);
                    const std::complex<double> w (0, std::tan (kPi * double (f[i]) / rate) / std::tan (kPi * double (e.hz) * move / rate)), den = w * w + k * w + 1.0;
                    h *= (e.kind == DrawnElement::Low ? 1.0 : e.kind == DrawnElement::High ? w * w : e.kind == DrawnElement::Band ? k * w : e.kind == DrawnElement::Notch ? w * w + 1.0 : w * w + k * A * A * w + 1.0) / den;
                }
                if (const double want = analysis::db (std::abs (h)); want > -60) worst = std::max (worst, std::fabs (want - double (got[i])));
            }
        }
    measure ("filter_drawn", worst, "<=", 0.5, "dB");

    // Fast circles in the square, at full resonance, and other filters drawn meanwhile.
    Filter filter;
    std::vector<float> lines (Filter::memoryNeeded (rate));
    filter.prepare (rate, lines.data(), lines.size());
    filter.start();
    std::mt19937 dice (1);
    float top = 0;
    std::vector<std::shared_ptr<const DrawnFilter>> all { d, DrawnFilter::presets()[1].second, DrawnFilter::presets()[3].second };
    for (int b = 0; b < 40000; ++b)
    {
        FilterSettings s;
        s.type = findFilterType ("drawn"); s.cutoff = float (200 * std::exp2 (6 * (0.5 + 0.5 * std::sin (b * 0.13)))); s.resonance = float (b % 1000) / 1000; s.var = 0.5f + 0.5f * std::sin (float (b) * 0.3f); s.y = 0.5f + 0.5f * std::cos (float (b) * 0.41f); s.spread = 7;
        s.drawn = all[size_t (b / 50) % all.size()].get();
        const AudioThreadScope watched;
        filter.step (s, 16);
        float l[16], r[16];
        for (int i = 0; i < 16; ++i) l[i] = r[i] = float (int (dice() % 2001) - 1000) * 5e-4f;
        filter.render (l, r, 16);
        for (int i = 0; i < 16; ++i) { CHECK_FALSE (! std::isfinite (l[i])); top = std::max ({ top, std::fabs (l[i]), std::fabs (r[i]) }); }
    }
    CAPTURE (top);
    CHECK (top < 2000);
}

TEST_CASE ("Splitters: what they hold is moved, copied, removed and saved with them", "[quick]")
{
    Processor p;
    const int a = module::addEffect (p, 1, FxKind::SplitThree), eq = module::addEffect (p, { 1, a, 1 }, FxKind::Eq), delay = module::addEffect (p, { 1, a, 1 }, FxKind::Delay, 0);
    REQUIRE (delay >= 0);
    CHECK (p.patch().fx.slots[size_t (a)].lanes[1] == std::vector<int> { delay, eq });
    CHECK (module::addEffect (p, { 1, a, 0 }, FxKind::SplitMidSide) == -1); // one level only
    p.setParam (P::fx (delay, P::FxMix), 0.77f);
    const int twin = module::duplicateEffect (p, a);
    REQUIRE (twin >= 0);
    const auto fx = p.patch().fx;
    CHECK (fx.racks[1] == std::vector<int> { a, twin });
    REQUIRE (fx.slots[size_t (twin)].lanes[1].size() == 2);
    CHECK (fx.slots[size_t (fx.slots[size_t (twin)].lanes[1][0])].type == FxKind::Delay);
    CHECK (p.parameter (P::fx (fx.slots[size_t (twin)].lanes[1][0], P::FxMix)).getValue() == 0.77f);
    // Out of its lane, to another rack; a splitter does not enter a lane.
    module::moveEffect (p, eq, 0, 0);
    CHECK (p.patch().fx.racks[0] == std::vector<int> { eq }); CHECK (p.patch().fx.slots[size_t (a)].lanes[1] == std::vector<int> { delay });
    module::moveEffect (p, twin, { 1, a, 0 }, 0); CHECK (p.patch().fx.racks[1] == std::vector<int> { a, twin });
    juce::MemoryBlock d; p.getStateInformation (d);
    Processor q; q.setStateInformation (d.getData(), int (d.getSize()));
    CHECK (q.patch().fx == p.patch().fx);
    module::removeEffect (p, twin);
    int used = 0; for (auto& s : p.patch().fx.slots) used += s.type >= 0;
    CHECK (used == 3);
    p.undo(); CHECK (q.patch().fx == p.patch().fx);
    // Another module in its place: what the lanes held goes.
    module::paste (p, module::Fx1 + a, module::copy (p, module::Fx1 + eq), false);
    CHECK (p.patch().fx.slots[size_t (delay)].type == -1);
}
