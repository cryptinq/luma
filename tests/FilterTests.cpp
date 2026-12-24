#include "AudioThread.h"
#include "Helpers.h"
#include <functional>
#include <map>
#include <set>
#include "core/Filter.h"
#include "engine/Patch.h"
#include <catch2/catch_approx.hpp>
#include <complex>
using namespace luma;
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
    const auto check = [&] (const FilterSettings& s, const std::function<C (C, C)>& h, float top = 20000) // h: s / cutoff, then the delay of one sample
    {
        std::vector<float> f, db;
        for (float x = 60; x < top; x *= 1.13f) f.push_back (x);
        db.resize (f.size());
        filterResponse (s, rate, f.data(), db.data(), int (f.size()));
        for (size_t i = 0; i < f.size(); ++i)
        {
            const C z { 0, std::tan (kPi * double (f[i]) / rate) / std::tan (kPi * double (s.cutoff) / rate) };
            const double ideal = analysis::db (std::abs (h (z, std::polar (1.0, -2 * kPi * double (f[i]) / rate))));
            if (ideal < -60) continue;
            if (const double e = std::fabs (ideal - double (db[i])); e > worst)
            {
                worst = e;
                where = std::string (filterTypes()[size_t (s.type)].id) + " at " + std::to_string (f[i]) + " Hz, cutoff " + std::to_string (s.cutoff) + ", var " + std::to_string (s.var) + ": " + std::to_string (db[i]) + " for " + std::to_string (ideal);
            }
        }
    };
    const auto at = [&] (const char* id, float fc, float var, float res = 0) { auto s = settings (id, fc, res); if (var >= 0) s.var = var; return s; };
    for (float fc : { 200.0f, 1000.0f, 6000.0f })
    {
        for (auto& c : cases) check (at (c.id, fc, std::string (c.id).starts_with ("ladder") ? 0.0f : -1.0f), [&] (C s, C) { return c.h (s); });

        // Two sections, the second at its own frequency.
        const std::map<std::string, std::function<C (C)>> parts {
            { "lp", [&] (C s) { return 1.0 / two (s, q); } }, { "hp", [&] (C s) { return s * s / two (s, q); } }, { "bp", [&] (C s) { return q * s / two (s, q); } },
            { "peak", [&] (C s) { return (s * s + 2 * q * s + 1.0) / two (s, q); } }, { "notch", [&] (C s) { return (s * s + 1.0) / two (s, q); } } };
        int duals = 0;
        for (auto& t : filterTypes())
            if (std::string (t.family) == "Dual")
                for (float var : { 0.3f, 0.7f })
                {
                    const std::string id = t.id; const auto cut = id.find ('_');
                    const auto &one = parts.at (id.substr (0, cut)), &other = parts.at (id.substr (cut + 1));
                    const double ratio = std::tan (kPi * double (fc) / rate) / std::tan (kPi * 20 * std::pow (1000.0, double (var)) / rate);
                    check (at (t.id, fc, var), [&] (C s, C) { return one (s) * other (s * ratio); });
                    ++duals;
                }
        CHECK (duals == 24);
        const char* morphs[4][4] = { { "morph_lbh", "lp", "bp", "hp" }, { "morph_lph", "lp", "peak", "hp" }, { "morph_lnh", "lp", "notch", "hp" }, { "morph_bpn", "bp", "peak", "notch" } };
        for (auto& m : morphs) for (int k = 0; k < 3; ++k) check (at (m[0], fc, float (k) / 2), [&] (C s, C) { return parts.at (m[k + 1]) (s); });
        check (at ("peak24", fc, 0), [&] (C s, C) { const C p = parts.at ("peak") (s); return p * p; });

        const double A = std::pow (10.0, 12.0 / 40), Q = 0.5, w = std::sqrt (A) / Q;
        check (at ("low_shelf", fc, 0.75f), [&] (C s, C) { return A * (s * s + w * s + A) / (A * s * s + w * s + 1.0); });
        check (at ("high_shelf", fc, 0.75f), [&] (C s, C) { return A * (A * s * s + w * s + 1.0) / (s * s + w * s + A); });

        // Ladders with uneven poles: placed so that they would oscillate at the cutoff.
        const auto uneven = [&] (std::array<double, 4> p, double corner)
        {
            double lo = 0.05, hi = 20;
            for (int i = 0; i < 60; ++i) { const double r = (lo + hi) / 2; double sum = -std::atan (corner); for (double m : p) sum += std::atan (r / m); (sum < kPi ? lo : hi) = r; }
            return [p, lo] (C s, C) { C h = 1; for (double m : p) h /= 1.0 + s * lo / m; return h; };
        };
        check (at ("diode", fc, 0), uneven ({ 1.8, 1, 0.8, 0.45 }, 0));
        if (fc <= 1000) check (at ("acid", fc, 0), uneven ({ 2, 1, 1, 1 }, 0.1));
        check (at ("transistor", fc, 0), [&] (C s, C) { return std::pow (pole (s), 4); });
        check (at ("transistor12", fc, 0), [&] (C s, C) { return std::pow (pole (s), 2); });
        check (at ("dirty", fc, 0), [&] (C s, C) { return std::pow (pole (s), 4); });
        for (int k = 0; k < 3; ++k)
            check (at ("poles_mix", fc, float (k) / 3), [&] (C s, C) { const C p = pole (s), h = s * p; return k == 0 ? p * p * p * p : k == 1 ? 4.0 * p * p * h * h : h * h * h * h; });
        for (const char* id : { "hornet_lp", "hornet_bp", "hornet_hp", "hornet_notch" })
            check (at (id, fc, 0), [&] (C s, C) { const C d = two (s, 1.6); return std::string (id) == "hornet_lp" ? 1.0 / d : std::string (id) == "hornet_bp" ? std::sqrt (q * 1.6) * s / d : std::string (id) == "hornet_hp" ? s * s / d : (s * s + 1.0) / d; });

        // Delays: the filter of the loop is a pair of one-pole sections. Read between two samples, so
        // compared where the reading is transparent.
        const auto pole1 = [&] (double hz) { const double g = std::tan (kPi * std::min (hz, rate * 0.49) / rate); return g / (1 + g); };
        const auto damping = [&] (int kind, double var, C z1)
        {
            const double a = kind == 1 ? pole1 (200 * std::pow (110.0, var)) : kind == 3 ? pole1 (std::min (22000.0, 1000 * std::pow (22.0, var))) : 1;
            const double b = kind == 2 ? pole1 (5 * std::pow (1600.0, var)) : kind == 3 ? pole1 (1000 * std::pow (0.005, var)) : 0;
            const C low = a / (1.0 - (1 - a) * z1);
            return low * (1.0 - b / (1.0 - (1 - b) * z1));
        };
        const char* kinds[] = { "", "l", "h", "hl" };
        for (int kind = 1; kind <= 3; ++kind)
            for (float var : { 0.2f, 0.9f })
            {
                // The delay of the filter is taken off the line at the cutoff.
                const double period = rate / double (fc), line = period + std::arg (damping (kind, double (var), std::polar (1.0, -2 * kPi / period))) * period / (2 * kPi);
                const auto delay = [&] (C z1) { return std::pow (z1, line); };
                const auto id = [&] (const char* f) { return std::string (f) + "_" + kinds[kind]; };
                const double r = 0.6 * 0.985, rp = 0.6 * 0.95;
                check (at (id ("comb").c_str(), fc, var, 0.6f), [&] (C, C z1) { return (1 - 0.45 * r) / (1.0 - r * delay (z1) * damping (kind, double (var), z1)); }, 5000);
                check (at (id ("flange").c_str(), fc, var, 0.6f), [&] (C, C z1) { const C d = delay (z1); return 0.5 * (1.0 + d / (1.0 - r * d * damping (kind, double (var), z1))); }, 5000);
                check (at (id ("phase").c_str(), fc, var, 0.6f), [&] (C s, C z1) { const C p = std::pow ((1.0 - s) / (1.0 + s), 8), y = p / (1.0 - rp * p * damping (kind, double (var), z1)); return 0.5 * (1.0 + y); });
            }
    }
    INFO (where);
    measure ("filter_response", worst, "<=", 0.5, "dB");
}

// Types that can sing by themselves, found by trying them all: nothing is left out by a list.
static std::vector<int> singers()
{
    std::vector<int> v;
    for (int t = 0; t < int (filterTypes().size()); ++t)
    {
        Bench u (96000);
        FilterSettings s; s.type = t; s.resonance = 1; s.var = filterTypes()[size_t (t)].varDefault; s.cutoff = 1000;
        const auto y = u.run (96000, [] (int i) { return i < 4 ? 0.3f : 0.0f; }, [&] (int) { return s; });
        if (analysis::level (y.data() + 80000, 16000).rms > 0.003) v.push_back (t);
    }
    return v;
}
// Two-Way: its cutoff is a position, the low-pass on the left half and the high-pass on the right.
static bool tuned (int t) { return std::string (filterTypes()[size_t (t)].id) != "dj"; }

TEST_CASE ("filter_tuning_units", "[quick]")
{
    // Every type that oscillates by itself does it at its cutoff. Through the whole engine: filter_tuning.
    double worst = 0;
    std::string where;
    const auto list = singers();
    CHECK (list.size() >= 30);
    for (int t : list)
        for (float fc : { 100.0f, 440.0f, 2000.0f, 8000.0f })
            for (float var : { filterTypes()[size_t (t)].varDefault, 1.0f })
            {
                if (! tuned (t) || (var == 1 && std::string (filterTypes()[size_t (t)].var) != "Sat")) continue;
                Bench u (96000);
                FilterSettings s; s.type = t; s.resonance = 1; s.var = var; s.cutoff = fc;
                const auto y = u.run (96000, [] (int i) { return i < 4 ? 0.3f : 0.0f; }, [&] (int) { return s; });
                const auto m = analysis::spectrum (y.data() + 30000, 65536);
                const double f = analysis::peakFrequency (m, 96000, double (fc), 60), cents = 1200 * std::log2 (f / double (fc)), level = analysis::level (y.data() + 30000, 65536).rms;
                INFO (filterTypes()[size_t (t)].id << " at " << fc << " var " << var << ": " << cents << " cents, level " << level);
                CHECK (level > 0.001); CHECK (level < 4);
                if (std::fabs (cents) > worst) { worst = std::fabs (cents); where = std::string (filterTypes()[size_t (t)].id) + " " + std::to_string (fc) + " var " + std::to_string (var); }
            }
    INFO (where);
    measure ("filter_tuning_units", worst, "<=", 10, "cents");
}

TEST_CASE ("The contextual control of every filter does something, and speaks its own unit", "[quick]")
{
    for (int t = 0; t < int (filterTypes().size()); ++t)
    {
        const auto& type = filterTypes()[size_t (t)];
        if (std::string (type.var).empty()) continue;
        const auto play = [&] (float var)
        {
            Bench u (96000);
            FilterSettings s; s.type = t; s.resonance = 0.7f; s.var = var; s.cutoff = 700;
            Random g; g.seed (3);
            return u.run (48000, [&] (int) { return g.bi() * 0.7f; }, [&] (int) { return s; });
        };
        CAPTURE (type.id);
        CHECK (analysis::differenceDb (play (0), play (1)) > -40);
    }
    std::string s;
    float v = 0;
    const int bell = findFilterType ("bell"), dual = findFilterType ("lp_hp");
    REQUIRE (filterVarText (bell, 0.75f, s)); CHECK (s == "+12.0 dB");
    REQUIRE (filterVarParse (bell, "-6 db", v)); CHECK (v == Catch::Approx (0.375f));
    REQUIRE (filterVarText (dual, 2.0f / 3, s)); CHECK (s == "2.00 kHz");
    REQUIRE (filterVarParse (dual, "2 khz", v)); CHECK (v == Catch::Approx (2.0f / 3).margin (1e-4));
    CHECK_FALSE (filterVarText (findFilterType ("lp12"), 0.5f, s));
}

TEST_CASE ("Delay lines last as long at every oversampling, down to the lowest cutoff", "[quick]")
{
    for (const char* id : { "comb_l", "flange_h", "combs", "allpasses", "room", "diffuse", "comb_dual", "comb_sat_b" })
        for (float var : { 0.0f, 1.0f })
        {
            if (var == 1 && std::string (id) == "allpasses") continue; // its control is the dry sound
            double before = 1e9;
            for (float fc : { 8.0f, 14.0f, 25.0f, 60.0f, 300.0f })
            {
                double at[3];
                for (int q = 0; q < 3; ++q)
                {
                    // Memory for four times the host's rate, whatever the quality, as in the engine.
                    const double sr = 48000 << q;
                    std::vector<float> memory (Filter::memoryNeeded (192000)), l (64), r (64);
                    Filter f;
                    f.prepare (sr, memory.data(), memory.size());
                    auto s = settings (id, fc, 0.5f); s.var = var;
                    // Centre of the energy of the answer to a short burst.
                    double sum = 0, moment = 0;
                    const int n = int (sr * 0.9);
                    for (int i = 0; i < n; i += 64)
                    {
                        f.step (s, 64);
                        for (int k = 0; k < 64; ++k) { const double x = (i + k) / sr * 1000; l[size_t (k)] = r[size_t (k)] = x < 1 ? 0.1f * float (1 - std::cos (2 * kPi * x)) : 0.0f; }
                        f.render (l.data(), r.data(), 64);
                        for (int k = 0; k < 64; ++k) { const double e = double (l[size_t (k)]) * double (l[size_t (k)]); sum += e; moment += e * (i + k) / sr; }
                    }
                    at[q] = moment / sum;
                }
                CAPTURE (id, var, fc, at[0], at[1], at[2]);
                CHECK (std::fabs (at[0] / at[2] - 1) < 0.06); CHECK (std::fabs (at[1] / at[2] - 1) < 0.03);
                if (std::string (id) != "diffuse" || var > 0) CHECK (at[2] < before * 0.99); // no dead travel
                before = at[2];
            }
        }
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
            float louder = 0; // the clean drive is only a gain: taken off the input, as long as it takes to fade
            const auto y = u.run (int (rate / 2), [&] (int) { return g.bi() * 2 / dbToGain (louder); }, [&] (int i)
            {
                if (i % 512 == 0) { s.resonance = g.uni() * 1.2f; s.var = g.uni(); s.drive = g.uni(); s.spread = g.bi() * 24; s.clean = g.uni() > 0.8f; }
                s.cutoff = 8 * std::pow (2750.0f, g.uni());
                louder = std::max (louder - 0.05f, s.clean ? 24 * s.drive : 0.0f);
                return s;
            });
            CAPTURE (filterTypes()[size_t (t)].id);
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
    // The order is that of the choices a host automates. Only add at the end.
    const char* frozen[] = { "ladder_lp6", "ladder_lp12", "ladder_lp18", "ladder_lp24", "lp6", "lp12", "lp18", "lp24", "hp6", "hp12", "hp18", "hp24", "bp12", "bp24", "peak12", "peak24", "notch12", "notch24", "lp_hp", "lp_bp", "lp_peak", "lp_notch", "hp_bp", "hp_peak", "hp_notch", "bp_peak", "bp_notch", "peak_peak", "peak_notch", "notch_notch", "morph_lbh", "morph_lph", "morph_lnh", "morph_bpn", "comb_l", "comb_h", "comb_hl", "flange_l", "flange_h", "flange_hl", "phase_l", "phase_h", "phase_hl", "low_shelf", "bell", "high_shelf", "ring", "ring2", "hold", "hold2", "combs", "allpasses", "room", "low_sat", "low_bite", "add_bass", "vowel1", "vowel2", "vowel3", "reject", "comb_sat_l", "comb_sat_b", "scream", "scream_bp", "hornet_lp", "hornet_bp", "hornet_hp", "hornet_notch", "dj", "diffuse", "transistor", "transistor12", "acid", "diode", "dirty", "comb_dual", "poles_mix", "poles_band" };
    REQUIRE (filterTypes().size() >= std::size (frozen));
    for (size_t i = 0; i < std::size (frozen); ++i) CHECK (std::string (filterTypes()[i].id) == frozen[i]);
}

// --- In the instrument
static int typeOf (const char* id) { const int t = findFilterType (id); REQUIRE (t >= 0); return t; }

TEST_CASE ("filter_tuning", "[quick]")
{
    double worst = 0;
    std::string where;
    for (int type : singers())
        for (int key = 43; key <= 119; key += 19) // 98 Hz to 7902 Hz
        {
            if (! tuned (type)) continue;
            const char* id = filterTypes()[size_t (type)].id;
            Engine e;
            set (e, "osc_a_on", 0); set (e, "filter1_on", 1); set (e, "filter1_type", float (type)); set (e, "filter1_var", filterTypes()[size_t (type)].varDefault); set (e, "filter1_resonance", 1); set (e, "filter1_key_track", 1);
            set (e, "filter1_cutoff", 261.6256f);
            const auto o = render (e, 48000, 2, 256, { { 0, 2, key } });
            const double f = 440 * std::exp2 ((key - 69) / 12.0);
            const auto m = analysis::spectrum (o.l.data() + 48000, 32768);
            CAPTURE (id, key);
            CHECK (analysis::level (o.l.data() + 48000, 32768).rms > 0.0003);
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
    const auto through = play ([] (Engine& e) { set (e, "filter2_on", 1); set (e, "filter_series", 1); }); // filter 1 is off: it lets the sound through
    // A in the first filter, B in the second: the sum of what each does alone. In phase, one octave apart.
    const auto both = play ([] (Engine& e) { set (e, "filter1_on", 1); set (e, "filter2_on", 1); set (e, "osc_b_on", 1); set (e, "osc_b_octave", 4); set (e, "osc_b_balance", 1); });
    double worst = 0;
    for (size_t i = 0; i < 14; ++i) worst = std::max (worst, std::fabs (both[i] - low[i])); // B starts at the 16th harmonic
    CHECK (both[15] > low[15] + 6);
    for (size_t i = 0; i < dry.size(); ++i)
    {
        worst = std::max (worst, std::fabs (through[i] - high[i]));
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
        for (int b = 0; b < 400; ++b) { change (e, b); const int before = AudioThreadScope::violations(); { const AudioThreadScope scope; e.process (l.data(), r.data(), 256, &on, b == 0, {}); } CHECK (AudioThreadScope::violations() == before); x.insert (x.end(), l.begin(), l.end()); }
        double m = 0;
        for (size_t i = 4; i < x.size(); ++i) m = std::max (m, std::fabs (double (x[i]) - 4.0 * x[i - 1] + 6.0 * x[i - 2] - 4.0 * x[i - 3] + x[i - 4]));
        return analysis::db (m);
    };
    const double onOff = top ([] (Engine& e, int b) { if (b % 40 == 20) set (e, "filter1_on", b % 80 == 20 ? 1.0f : 0.0f); });
    const double type = top ([] (Engine& e, int b) { if (b == 0) set (e, "filter1_on", 1); if (b % 40 == 20) set (e, "filter1_type", float (b / 40 % 2 ? typeOf ("lp12") : typeOf ("lp24"))); });
    const double cutoff = top ([] (Engine& e, int b) { if (b == 0) set (e, "filter1_on", 1); if (b % 40 == 20) set (e, "filter1_cutoff", b % 80 == 20 ? 500.0f : 8000.0f); });
    const double series = top ([] (Engine& e, int b) { if (b == 0) { set (e, "filter1_on", 1); set (e, "filter2_on", 1); } if (b % 40 == 20) set (e, "filter_series", b % 80 == 20 ? 1.0f : 0.0f); });
    const double clean = top ([] (Engine& e, int b) { if (b == 0) { set (e, "filter1_on", 1); set (e, "filter1_drive", 0.5f); } if (b % 40 == 20) set (e, "filter1_clean", b % 80 == 20 ? 1.0f : 0.0f); });
    CAPTURE (onOff, type, cutoff, series, clean);
    double worst = std::max ({ onOff, type, cutoff, series, clean });
    // One type for each structure: cutoff moved, then replaced by the next one. Ring and Hold are
    // left out: they make high frequencies by themselves, this measure would only see those.
    const char* each[] = { "lp12", "ladder_lp24", "transistor", "acid", "diode", "dirty", "lp18", "hp6", "lp_bp", "morph_lnh", "bell", "low_sat", "hornet_bp", "dj", "phase_l", "allpasses", "vowel1", "scream", "comb_l", "flange_hl", "comb_dual", "room", "combs" };
    std::string where;
    for (size_t i = 0; i < std::size (each); ++i)
    {
        const auto start = [&] (Engine& e) { set (e, "filter1_on", 1); set (e, "filter1_type", float (typeOf (each[i]))); };
        const double still = top ([&] (Engine& e, int b) { if (b == 0) start (e); });
        const double moved = top ([&] (Engine& e, int b) { if (b == 0) start (e); if (b % 40 == 20) set (e, "filter1_cutoff", b % 80 == 20 ? 900.0f : 5000.0f); });
        const double changed = top ([&] (Engine& e, int b) { if (b == 0) start (e); if (b % 40 == 20) set (e, "filter1_type", float (typeOf (each[b % 80 == 20 ? (i + 1) % std::size (each) : i]))); });
        CAPTURE (each[i], still, moved, changed);
        CHECK (moved < -45); CHECK (changed < -45);
        for (double v : { moved, changed }) if (v > worst && still < -70) { worst = v; where = each[i]; }
        if (std::max (moved, changed) > -60) WARN (each[i] << " still " << still << " moved " << moved << " changed " << changed);
    }
    CAPTURE (where);
    measure ("click_filters", worst, "<=", -60, "dB");
}

TEST_CASE ("Filters on the audio thread, and what 32 voices cost")
{
    const int before = AudioThreadScope::violations();
    for (int t = 0; t < int (filterTypes().size()); t += 1)
    {
        Engine e;
        set (e, "filter1_on", 1); set (e, "filter2_on", 1); set (e, "filter_series", float (t % 2)); set (e, "filter1_type", float (t)); set (e, "filter2_type", float (int (filterTypes().size()) - 1 - t));
        std::vector<float> l (333), r (333);
        MidiEvent on { 3, 0x90, 50, 100 };
        e.prepare (t % 3 ? 48000 : 192000);
        const AudioThreadScope watched;
        for (int b = 0; b < 40; ++b)
        {
            if (b == 20) { set (e, "filter1_type", float ((t + 7) % int (filterTypes().size()))); set (e, "filter2_on", 0); }
            { const AudioThreadScope watch; e.process (l.data(), r.data(), 333, &on, b == 0, {}); }
        }
    }
    measure ("audio_thread_violations", AudioThreadScope::violations() - before, "<=", 0, "");
}

TEST_CASE ("cpu_filters", "[quick]")
{
    // 32 voices through two filters. The cost of the filters alone, first with a cutoff moved by an
    // envelope, then by an LFO fast enough to need steps of one sample.
    double worst[2] {};
    for (int fast = 0; fast < 2; ++fast)
        for (const char* id : { "ladder_lp24", "lp24", "acid" })
        {
            double cost[2];
            for (int filters = 0; filters < 2; ++filters)
            {
                Engine e;
                Patch p;
                p.routes[0] = { fast ? int (Source::Lfo1) : int (Source::Env1) + 1, Source::None, P::filter (0, P::FltCutoff) };
                p.routes[1] = { fast ? int (Source::Lfo1) : int (Source::Env1) + 1, Source::None, P::filter (1, P::FltCutoff) };
                e.setPatch (p);
                set (e, "polyphony", 32); set (e, "matrix1_amount", 0.4f); set (e, "matrix2_amount", 0.3f); set (e, "lfo1_mode", 1); set (e, "lfo1_sync", 0); set (e, "lfo1_rate", 50); set (e, "lfo1_times_ten", 1); set (e, "env2_decay", 5);
                for (const char* f : { "filter1_", "filter2_" }) { set (e, (std::string (f) + "on").c_str(), float (filters)); set (e, (std::string (f) + "type").c_str(), float (typeOf (id))); }
                e.prepare (48000);
                std::vector<float> l (128), r (128);
                std::vector<MidiEvent> on;
                for (int k = 0; k < 32; ++k) on.push_back ({ 0, 0x90, uint8_t (36 + k), 100 });
                { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, on.data(), 32, {}); }
                cost[filters] = coreCost (100 * 128 / 48000.0, [&] { for (int b = 0; b < 100; ++b) { const AudioThreadScope watch; e.process (l.data(), r.data(), 128, nullptr, 0, {}); } });
            }
            CAPTURE (id, cost[0], cost[1]);
            worst[fast] = std::max (worst[fast], cost[1]);
        }
    measure ("cpu_filters", worst[0], "<=", 50, "% of a core");
    measure ("cpu_filters_fast", worst[1], "<=", 100, "% of a core");
}
