#include "Helpers.h"
#include <functional>
#include <set>
#include "core/Filter.h"
#include "engine/Patch.h"
#include <catch2/catch_approx.hpp>
#include <complex>
using namespace houle;
using C = std::complex<double>;

struct Bench
{
    explicit Bench (double sr, int block = 32) : rate (sr), size (block), memory (Filter::memoryNeeded (sr)) { f.prepare (sr, memory.data(), memory.size()); }
    double rate; int size; std::vector<float> memory; Filter f;
    template <class In, class Set> std::vector<float> run (int n, In&& in, Set&& settings)
    {
        std::vector<float> out, l (static_cast<size_t> (size)), r (static_cast<size_t> (size));
        for (int i = 0; i < n; i += size)
        {
            f.step (settings (i), size);
            for (int k = 0; k < size; ++k) l[size_t (k)] = r[size_t (k)] = in (i + k);
            f.render (l.data(), r.data(), size);
            out.insert (out.end(), l.begin(), l.end());
        }
        return out;
    }
};
static FilterSettings settings (const char* id, float cutoff, float res = 0)
{
    FilterSettings s;
    s.type = findFilterType (id);
    REQUIRE (s.type >= 0);
    s.cutoff = cutoff; s.resonance = res; s.var = filterTypes()[size_t (s.type)].varDefault;
    return s;
}

TEST_CASE ("filter_response", "[quick]")
{
    // The analogue prototypes, written here from the textbooks and not from the code.
    const double rate = 96000;
    const auto two = [] (C s, double k) { return s * s + k * s + 1.0; };
    const double b1 = 1.8477590650, b2 = 0.7653668647, q = std::sqrt (2.0);
    const auto pole = [] (C s) { return 1.0 / (1.0 + s); };
    struct Case { const char* id; std::function<C (C)> h; double level = 0; };
    const std::vector<Case> cases {
        { "lp6", [&] (C s) { return pole (s); } }, { "lp12", [&] (C s) { return 1.0 / two (s, q); } }, { "lp18", [&] (C s) { return pole (s) / two (s, 1); } }, { "lp24", [&] (C s) { return 1.0 / two (s, b1) / two (s, b2); } },
        { "hp6", [&] (C s) { return s * pole (s); } }, { "hp12", [&] (C s) { return s * s / two (s, q); } }, { "hp18", [&] (C s) { return s * s * s * pole (s) / two (s, 1); } }, { "hp24", [&] (C s) { return s * s * s * s / two (s, b1) / two (s, b2); } },
        { "bp12", [&] (C s) { return q * s / two (s, q); } }, { "bp24", [&] (C s) { return 2.0 * s * s / two (s, q) / two (s, q); } },
        { "notch12", [&] (C s) { return (s * s + 1.0) / two (s, q); } }, { "notch24", [&] (C s) { return (s * s + 1.0) * (s * s + 1.0) / two (s, q) / two (s, q); } },
        { "peak12", [&] (C s) { return (s * s + 2 * q * s + 1.0) / two (s, q); } },
        { "ladder_lp6", [&] (C s) { return pole (s); } }, { "ladder_lp12", [&] (C s) { return pole (s) * pole (s); } }, { "ladder_lp18", [&] (C s) { return std::pow (pole (s), 3); } }, { "ladder_lp24", [&] (C s) { return std::pow (pole (s), 4); } },
        { "bell", [&] (C s) { const double A = std::pow (10.0, 12.0 / 40), Q = 0.5; return (s * s + s * A / Q + 1.0) / (s * s + s / (A * Q) + 1.0); } },
    };
    double worst = 0;
    std::string where;
    for (auto& c : cases)
        for (float fc : { 200.0f, 1000.0f, 6000.0f })
        {
            auto s = settings (c.id, fc);
            if (std::string (c.id).starts_with ("ladder")) s.var = 0;
            std::vector<float> f, db;
            for (float x = 60; x < 20000; x *= 1.13f) f.push_back (x);
            db.resize (f.size());
            filterResponse (s, rate, f.data(), db.data(), int (f.size()));
            for (size_t i = 0; i < f.size(); ++i)
            {
                const C z { 0, std::tan (kPi * double (f[i]) / rate) / std::tan (kPi * double (fc) / rate) };
                const double ideal = analysis::db (std::abs (c.h (z)));
                if (ideal < -60) continue;
                if (const double e = std::fabs (ideal - double (db[i])); e > worst) { worst = e; where = std::string (c.id) + " at " + std::to_string (f[i]) + " Hz, cutoff " + std::to_string (fc) + ": " + std::to_string (db[i]) + " for " + std::to_string (ideal); }
            }
        }
    INFO (where);
    measure ("filter_response", worst, "<=", 0.5, "dB");
}

TEST_CASE ("filter_tuning_units", "[quick]")
{
    // Every type that oscillates by itself does it at its cutoff. Through the whole engine: filter_tuning.
    double worst = 0;
    std::string where;
    for (const char* id : { "ladder_lp6", "ladder_lp12", "ladder_lp18", "ladder_lp24", "lp12", "lp18", "lp24", "hp12", "hp24", "bp12", "bp24", "transistor", "acid", "diode" })
        for (float fc : { 100.0f, 440.0f, 2000.0f, 8000.0f })
        {
            Bench u (96000);
            const auto s = settings (id, fc, 1);
            const auto y = u.run (96000, [] (int i) { return i < 4 ? 0.3f : 0.0f; }, [&] (int) { return s; });
            const auto m = analysis::spectrum (y.data() + 30000, 65536);
            const double f = analysis::peakFrequency (m, 96000, double (fc), 60), cents = 1200 * std::log2 (f / double (fc)), level = analysis::level (y.data() + 30000, 65536).rms;
            INFO (id << " at " << fc << ": " << cents << " cents, level " << level);
            CHECK (level > 0.003); CHECK (level < 4);
            if (std::fabs (cents) > worst) { worst = std::fabs (cents); where = std::string (id) + " " + std::to_string (fc); }
        }
    INFO (where);
    measure ("filter_tuning_units", worst, "<=", 10, "cents");
}

TEST_CASE ("filter_stability", "[quick]")
{
    // Every type, all settings thrown around at each step, loud noise in.
    double loudest = 0;
    std::string where;
    for (int t = 0; t < int (filterTypes().size()); ++t)
        for (double rate : { 88200.0, 192000.0 })
        {
            Random g; g.seed (uint64_t (t) + 5);
            Bench u (rate, 16);
            FilterSettings s;
            s.type = t;
            const auto y = u.run (int (rate / 2), [&] (int) { return g.bi() * 2 / (s.clean ? dbToGain (24 * s.drive) : 1.0f); }, [&] (int i) // the clean drive is only a gain
            {
                if (i % 512 == 0) { s.resonance = g.uni() * 1.2f; s.var = g.uni(); s.drive = g.uni(); s.spread = g.bi() * 24; s.clean = g.uni() > 0.8f; }
                s.cutoff = 8 * std::pow (2750.0f, g.uni());
                return s;
            });
            for (float v : y) { REQUIRE (std::isfinite (v)); if (double (std::fabs (v)) > loudest) { loudest = double (std::fabs (v)); where = filterTypes()[size_t (t)].id; } }
        }
    INFO (where);
    measure ("filter_stability", loudest, "<=", 60, "");
}

TEST_CASE ("Filters: silence in, silence out; and the type can change while playing", "[quick]")
{
    for (int t = 0; t < int (filterTypes().size()); ++t)
    {
        Bench u (96000);
        FilterSettings s;
        s.type = t; s.resonance = 0.5f; s.var = filterTypes()[size_t (t)].varDefault;
        const auto y = u.run (96000 * 2, [] (int i) { return i < 9600 ? std::sin (float (i) * 0.05f) * 0.5f : 0.0f; }, [&] (int) { return s; });
        INFO (filterTypes()[size_t (t)].id);
        CHECK (analysis::level (y.data(), 9600).rms > 0.003);
        CHECK (analysis::level (y.data() + 96000 + 48000, 48000).peak < 1e-3);
    }
    // A quiet, low sine: a jump would stand out.
    Bench u (96000);
    const auto y = u.run (96000, [] (int i) { return std::sin (float (i) * 0.005f) * 0.3f; }, [] (int i) { FilterSettings s; s.cutoff = 5000; s.type = (i / 9600) % 8; return s; });
    double step = 0;
    for (size_t i = 200; i < y.size(); ++i) step = std::max (step, double (std::fabs (y[i] - y[i - 1])));
    CHECK (step < 0.02); // the sine itself: 0.0015
}

TEST_CASE ("Filter identifiers are unique and never move", "[quick]")
{
    std::set<std::string> ids, names;
    for (auto& t : filterTypes()) { CHECK (ids.insert (t.id).second); CHECK (names.insert (t.name).second); }
}

// --- In the instrument
static int typeOf (const char* id) { const int t = findFilterType (id); REQUIRE (t >= 0); return t; }

TEST_CASE ("filter_tuning", "[quick]")
{
    double worst = 0;
    std::string where;
    for (const char* id : { "ladder_lp6", "ladder_lp12", "ladder_lp18", "ladder_lp24", "lp12", "lp18", "lp24", "hp12", "hp18", "hp24", "bp12", "bp24", "transistor", "transistor12", "acid", "diode" })
        for (int key = 43; key <= 119; key += 19) // 98 Hz to 7902 Hz
        {
            Engine e;
            set (e, "osc_a_on", 0); set (e, "filter1_on", 1); set (e, "filter1_type", float (typeOf (id))); set (e, "filter1_resonance", 1); set (e, "filter1_key_track", 1);
            set (e, "filter1_cutoff", 261.6256f);
            const auto o = render (e, 48000, 2, 256, { { 0, 2, key } });
            const double f = 440 * std::exp2 ((key - 69) / 12.0);
            const auto m = analysis::spectrum (o.l.data() + 48000, 32768);
            CAPTURE (id, key);
            CHECK (analysis::level (o.l.data() + 48000, 32768).rms > 0.002);
            const double c = std::fabs (1200 * std::log2 (analysis::peakFrequency (m, 48000, f) / f));
            if (! (c <= worst)) { worst = c; where = std::string (id) + " key " + std::to_string (key); }
        }
    INFO (where);
    measure ("filter_tuning", worst, "<=", 10, "cents");
}

TEST_CASE ("Filters in series and in parallel, and each oscillator to its own", "[quick]")
{
    // Harmonics of a saw compared with the answer of each filter alone.
    const auto play = [] (auto&& change)
    {
        Engine e;
        set (e, "osc_a_position", 2.0f / 7); set (e, "osc_a_phase_random", 0);
        set (e, "filter1_type", float (typeOf ("lp12"))); set (e, "filter1_cutoff", 900); set (e, "filter1_resonance", 0); set (e, "filter1_var", 0);
        set (e, "filter2_type", float (typeOf ("hp12"))); set (e, "filter2_cutoff", 700); set (e, "filter2_resonance", 0); set (e, "filter2_var", 0);
        change (e);
        const auto o = render (e, 48000, 1, 256, { { 0, 1, 45 } }).l;
        const auto m = analysis::spectrum (o.data() + 9600, 32768);
        std::vector<double> h;
        for (int k = 1; k <= 25; ++k) { double p = 0; const int b = int (110.0 * k * 32768 / 48000 + 0.5); for (int i = b - 3; i <= b + 3; ++i) p = std::max (p, m[size_t (i)]); h.push_back (analysis::db (p)); }
        return h;
    };
    const auto dry = play ([] (Engine&) {}), low = play ([] (Engine& e) { set (e, "filter1_on", 1); }), high = play ([] (Engine& e) { set (e, "filter2_on", 1); set (e, "osc_a_balance", 1); });
    const auto series = play ([] (Engine& e) { set (e, "filter1_on", 1); set (e, "filter2_on", 1); set (e, "filter_series", 1); });
    const auto around = play ([] (Engine& e) { set (e, "filter1_on", 1); set (e, "filter2_on", 1); set (e, "osc_a_route", 1); });
    const auto other = play ([] (Engine& e) { set (e, "filter1_on", 1); set (e, "osc_a_balance", 1); }); // sent to a filter that is off
    double worst = 0;
    for (size_t i = 0; i < dry.size(); ++i)
    {
        worst = std::max ({ worst, std::fabs ((series[i] - dry[i]) - (low[i] - dry[i]) - (high[i] - dry[i])), std::fabs (around[i] - dry[i]), std::fabs (other[i] - dry[i]) });
        std::vector<float> f { float (110 * (i + 1)) }, a (1);
        FilterSettings s; s.type = typeOf ("lp12"); s.cutoff = 900; s.var = 0;
        filterResponse (s, 96000, f.data(), a.data(), 1);
        CHECK (std::fabs (low[i] - dry[i] - double (a[0])) < 0.3);
    }
    measure ("filter_routing", worst, "<=", 0.3, "dB");
}

TEST_CASE ("filter_sweeps: fast sweeps stay stable, switches do not click")
{
    double loudest = 0;
    for (int t = 0; t < int (filterTypes().size()); ++t)
    {
        Engine e;
        Patch p;
        p.routes[0] = { Source::Lfo1, Source::None, P::filter (0, P::FltCutoff), true, true };
        p.routes[1] = { Source::Env1 + 1, Source::None, P::filter (0, P::FltRes) };
        e.setPatch (p);
        set (e, "matrix1_amount", 1); set (e, "matrix2_amount", 1); set (e, "lfo1_sync", 0); set (e, "lfo1_rate", t % 2 ? 90.0f : 37.0f); set (e, "lfo1_times_ten", float (t % 3 == 0)); set (e, "env2_attack", 0.3f);
        set (e, "filter1_on", 1); set (e, "filter1_type", float (t)); set (e, "filter1_cutoff", 420); set (e, "filter1_drive", 0.5f); set (e, "osc_a_position", 2.0f / 7);
        const auto o = render (e, 48000, 0.6, 128, { { 0, 0.5, 40 }, { 0.1, 0.5, 64 } });
        CAPTURE (filterTypes()[size_t (t)].id);
        for (float v : o.l) REQUIRE (std::isfinite (v));
        const double peak = analysis::level (o.l.data(), o.l.size()).peak;
        CHECK (peak > 0.001);
        if (peak > 6) WARN (filterTypes()[size_t (t)].id << " " << peak);
        loudest = std::max (loudest, peak);
    }
    measure ("filter_sweeps", loudest, "<=", 16, "");

    const auto top = [] (auto&& change)
    {
        Engine e;
        set (e, "osc_a_phase_random", 0); set (e, "osc_a_phase", 0); set (e, "env1_attack", 0.02f);
        set (e, "filter1_cutoff", 5000); set (e, "filter1_type", float (typeOf ("lp12"))); set (e, "filter1_var", 0);
        e.prepare (48000);
        std::vector<float> l (256), r (256), x;
        MidiEvent on { 0, 0x90, 55, 100 };
        for (int b = 0; b < 400; ++b) { change (e, b); e.process (l.data(), r.data(), 256, &on, b == 0, {}); x.insert (x.end(), l.begin(), l.end()); }
        double m = 0;
        for (size_t i = 4; i < x.size(); ++i) m = std::max (m, std::fabs (double (x[i]) - 4.0 * x[i - 1] + 6.0 * x[i - 2] - 4.0 * x[i - 3] + x[i - 4]));
        return analysis::db (m);
    };
    const double onOff = top ([] (Engine& e, int b) { if (b % 40 == 20) set (e, "filter1_on", b % 80 == 20 ? 1.0f : 0.0f); });
    const double type = top ([] (Engine& e, int b) { if (b == 0) set (e, "filter1_on", 1); if (b % 40 == 20) set (e, "filter1_type", float (b / 40 % 2 ? typeOf ("lp12") : typeOf ("lp24"))); });
    const double cutoff = top ([] (Engine& e, int b) { if (b == 0) set (e, "filter1_on", 1); if (b % 40 == 20) set (e, "filter1_cutoff", b % 80 == 20 ? 500.0f : 8000.0f); });
    const double series = top ([] (Engine& e, int b) { if (b == 0) { set (e, "filter1_on", 1); set (e, "filter2_on", 1); } if (b % 40 == 20) set (e, "filter_series", b % 80 == 20 ? 1.0f : 0.0f); });
    CAPTURE (onOff, type, cutoff, series);
    measure ("click_filters", std::max ({ onOff, type, cutoff, series }), "<=", -60, "dB");
}
