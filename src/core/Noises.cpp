#include "core/Sample.h"
#include "core/Fft.h"
#include <algorithm>
#include <functional>
#include <mutex>

namespace luma
{
namespace
{
// Every noise is made here, in a circle: its end meets its beginning, so that it loops without a seam.
constexpr int size = 1 << 17; // 2.7 s, long enough not to be heard as a loop
constexpr double rate = 48000.0, turn = 6.283185307179586;
using Side = std::vector<float>;
struct Pair { Side side[2] { Side (size_t (size)), Side (size_t (size)) }; };

// Exact slopes: shaped in frequency.
Pair shaped (uint64_t seed, const std::function<double (double)>& gain)
{
    const Fft f { size_t (size) };
    Pair out;
    for (int c = 0; c < 2; ++c)
    {
        Random r; r.seed (seed + uint64_t (c));
        std::vector<Fft::C> x (static_cast<size_t> (size));
        for (auto& y : x) y = double (r.bi());
        f.forward (x.data());
        x[0] = 0; x[size / 2] = 0;
        for (int k = 1; k < size / 2; ++k) { const double g = gain (k * rate / size); x[size_t (k)] *= g; x[size_t (size - k)] = std::conj (x[size_t (k)]); }
        f.inverse (x.data());
        double power = 0, peak = 0;
        for (auto& y : x) { power += y.real() * y.real(); peak = std::max (peak, std::fabs (y.real())); }
        const double g = std::min (0.33 / std::sqrt (power / size), 1.0 / peak);
        for (int i = 0; i < size; ++i) out.side[c][size_t (i)] = float (x[size_t (i)].real() * g);
    }
    return out;
}
double bell (double hz, double centre, double octaves) { const double d = same::log2 (std::max (hz, 1.0) / centre) / octaves; return same::exp (-d * d); }
double pink (double hz) { return 1 / std::sqrt (std::max (hz, 15.0)); }

// Slow movement, a whole number of turns in the circle: from 0 to 1.
double swell (double t, uint64_t seed, int slowest = 1)
{
    Random r; r.seed (seed);
    double v = 0, all = 0;
    for (int k = 0; k < 5; ++k) { const double a = 1.0 / (k + 1); v += a * std::sin (turn * ((slowest + k * 2) * t + double (r.uni()))); all += a; }
    return 0.5 + 0.5 * v / all;
}
void times (Pair& p, const std::function<double (double, int)>& gain) { for (int c = 0; c < 2; ++c) for (int i = 0; i < size; ++i) p.side[c][size_t (i)] *= float (gain (double (i) / size, c)); }
void add (Pair& p, const Pair& q, double gain = 1) { for (int c = 0; c < 2; ++c) for (size_t i = 0; i < size_t (size); ++i) p.side[c][i] += float (gain) * q.side[c][i]; }

// Grains at random times, each at its own place. one (r, i): its value i samples after it begins.
void scatter (Pair& p, Random& r, double perSecond, int length, const std::function<std::function<double (int)> (Random&)>& make)
{
    for (double t = 0; t < size; t += -same::log (1 - double (r.uni())) * rate / perSecond)
    {
        const float place = r.uni();
        const auto one = make (r);
        for (int i = 0; i < length; ++i)
        {
            const size_t at = size_t (int (t) + i) % size_t (size);
            const float y = float (one (i));
            p.side[0][at] += y * (1 - place); p.side[1][at] += y * place;
        }
    }
}
// A loudness close to the shaped ones, without going over 1.
Pair level (Pair p, double rms = 0.25)
{
    double power = 0, peak = 1e-9;
    for (auto& s : p.side) for (float x : s) { power += double (x) * x; peak = std::max (peak, std::fabs (double (x))); }
    const float g = float (std::min (rms / std::sqrt (power / (2.0 * size) + 1e-12), 0.95 / peak));
    for (auto& s : p.side) for (auto& x : s) x *= g;
    return p;
}
double burst (int i, double attack, double fall) { return (1 - same::exp (-i / attack)) * same::exp (-i / fall); }

struct Noise { const char* name; std::function<Pair()> make; };
const std::vector<Noise>& noises()
{
    static const std::vector<Noise> all {
        { "White", [] { return shaped (11, [] (double) { return 1.0; }); } },
        { "Pink", [] { return shaped (21, pink); } },
        { "Brown", [] { return shaped (31, [] (double hz) { return 1 / std::max (hz, 20.0); }); } },
        { "Geiger", [] // particles in a counter: short dry clicks
        {
            Pair p; Random r; r.seed (41);
            for (double t = 0; t < size;)
            {
                const float level = 0.35f + 0.65f * r.uni(), place = r.uni(), hz = 1800 + 2600 * r.uni(), sign = r.uni() < 0.5f ? -1.0f : 1.0f;
                for (int i = 0; i < 300; ++i)
                {
                    const float y = sign * level * same::exp (-float (i) / 38) * std::cos (6.2831853f * hz * float (i) / float (rate)) * std::min (1.0f, 0.4f + 0.3f * float (i));
                    const size_t at = size_t (int (t) + i) % size_t (size);
                    p.side[0][at] += y * (1 - place); p.side[1][at] += y * place;
                }
                t += -same::log (1 - double (r.uni())) * rate / 24; // 24 each second on average
            }
            return p;
        } },
        // Colours
        { "Blue", [] { return shaped (51, [] (double hz) { return std::sqrt (hz); }); } },
        { "Violet", [] { return shaped (53, [] (double hz) { return hz; }); } },
        { "Grey", [] { return shaped (55, [] (double hz) { return 1 / (0.12 + bell (hz, 3300, 2.2)); }); } },
        { "Air", [] { return shaped (57, [] (double hz) { return hz < 6000 ? same::pow (hz / 6000, 3) : 1.0; }); } },
        { "Rumble", [] { return shaped (59, [] (double hz) { return bell (hz, 48, 0.8); }); } },
        { "Telephone", [] { return shaped (61, [] (double hz) { return hz > 400 && hz < 3000 ? 1.0 : 0.004; }); } },
        // Water and weather
        { "Surf", [] { auto p = shaped (63, [] (double hz) { return pink (hz) * (hz > 120 ? 1 : 0.4); }); times (p, [] (double t, int c) { return 0.15 + same::pow (0.5 - 0.5 * std::cos (turn * (t + 0.06 * c)), 2.2); }); return level (p); } },
        { "Shingle", [] { auto p = shaped (65, [] (double hz) { return bell (hz, 5200, 0.9); }); times (p, [] (double t, int) { const double x = 0.5 - 0.5 * std::cos (turn * t); return 0.02 + x * x * x; }); Pair q; Random r; r.seed (66); scatter (q, r, 260, 240, [] (Random& g) { const double hz = 2500 + 4500 * double (g.uni()), a = double (g.uni()); return [=] (int i) { return a * std::sin (turn * hz * i / rate) * burst (i, 4, 40); }; }); times (q, [] (double t, int) { const double x = 0.5 - 0.5 * std::cos (turn * (t - 0.08)); return x * x; }); add (p, level (q), 0.6); return level (p); } },
        { "Rain", [] { auto p = shaped (67, [] (double hz) { return 0.2 * bell (hz, 7000, 1.6); }); Pair q; Random r; r.seed (68); scatter (q, r, 700, 300, [] (Random& g) { const double hz = 1500 + 6500 * double (g.uni()), a = same::pow (double (g.uni()), 3); return [=] (int i) { return a * std::sin (turn * hz * i / rate) * burst (i, 2, 30 + 40 * a); }; }); add (p, level (q), 1.6); return level (p); } },
        { "Drips", [] { Pair p; Random r; r.seed (69); scatter (p, r, 7, 4000, [] (Random& g) { const double hz = 500 + 1500 * double (g.uni()), a = 0.3 + 0.7 * double (g.uni()); return [=] (int i) { const double t = i / rate; return a * std::sin (turn * hz * (t + 9 * t * t)) * burst (i, 20, 700); }; }); return level (p, 0.12); } },
        { "Bubbles", [] { Pair p; Random r; r.seed (71); scatter (p, r, 45, 2600, [] (Random& g) { const double hz = 250 + 900 * same::pow (double (g.uni()), 2), a = double (g.uni()); return [=] (int i) { const double t = i / rate; return a * std::sin (turn * hz * (t + 14 * t * t)) * burst (i, 60, 480); }; }); return level (p); } },
        { "Gusts", [] { auto low = shaped (73, [] (double hz) { return pink (hz) * bell (hz, 380, 0.9); }), high = shaped (75, [] (double hz) { return pink (hz) * bell (hz, 1300, 0.6); }); times (low, [] (double t, int c) { return 0.25 + swell (t, 76 + uint64_t (c)); }); times (high, [] (double t, int c) { const double x = swell (t, 76 + uint64_t (c)); return x * x * x; }); add (low, high); return level (low); } },
        { "Under Water", [] { auto p = shaped (79, [] (double hz) { return 1 / (1 + same::pow (hz / 260, 3)); }); times (p, [] (double t, int c) { return 0.5 + 0.5 * swell (t, 80 + uint64_t (c), 3); }); Pair q; Random r; r.seed (82); scatter (q, r, 9, 5000, [] (Random& g) { const double hz = 160 + 260 * double (g.uni()), a = double (g.uni()); return [=] (int i) { const double t = i / rate; return a * std::sin (turn * hz * (t + 5 * t * t)) * burst (i, 200, 900); }; }); add (p, level (q), 0.3); return level (p); } },
        // Fire, dust, machines
        { "Embers", [] { auto p = shaped (83, [] (double hz) { return pink (hz) * 1 / (1 + same::pow (hz / 900, 2)); }); Pair q; Random r; r.seed (84); scatter (q, r, 55, 500, [] (Random& g) { const double hz = 900 + 5000 * double (g.uni()), a = same::pow (double (g.uni()), 4); return [=] (int i) { return a * std::cos (turn * hz * i / rate) * burst (i, 1, 60); }; }); add (p, level (q, 0.3), 1.3); return level (p, 0.2); } },
        { "Old Record", [] { auto p = shaped (85, [] (double hz) { return pink (hz) * (hz < 60 ? 2 : 1) / (1 + same::pow (hz / 7000, 4)); }); for (auto& s : p.side) for (auto& x : s) x *= 0.12f; Pair q; Random r; r.seed (86); scatter (q, r, 14, 60, [] (Random& g) { const double a = same::pow (double (g.uni()), 3) * (g.uni() < 0.5f ? -1 : 1), w = 3 + 9 * double (g.uni()); return [=] (int i) { return a * std::cos (turn * i / (w * 4)) * same::exp (-i / w); }; }); add (p, q, 0.8); return p; } },
        { "Tape", [] { auto p = shaped (87, [] (double hz) { return (0.15 + bell (hz, 6500, 1.5)) / (1 + same::pow (hz / 15000, 8)); }); times (p, [] (double t, int c) { return 0.85 + 0.15 * swell (t, 88 + uint64_t (c), 7); }); return p; } },
        { "Machine Room", [] { auto p = shaped (91, [] (double hz) { return pink (hz) / (1 + same::pow (hz / 1500, 2)); }); for (int c = 0; c < 2; ++c) for (int i = 0; i < size; ++i) { double h = 0; for (int k = 1; k <= 8; ++k) h += std::sin (turn * std::round (50.0 * k * size / rate) * i / size + k * (1 + c)) / k; p.side[c][size_t (i)] = p.side[c][size_t (i)] * 0.7f + float (h * 0.13); } return level (p); } },
        { "Sparks", [] { Pair p; Random r; r.seed (93); scatter (p, r, 90, 900, [] (Random& g) { const uint64_t seed = g.next(); const double a = same::pow (double (g.uni()), 2), fall = 20 + 200 * double (g.uni()); auto n = std::make_shared<Random>(); n->seed (seed); return [=] (int i) { return a * double (n->bi()) * burst (i, 1, fall); }; }); return level (p, 0.2); } },
        { "Swarm", [] { Pair p; Random r; r.seed (95); for (int v = 0; v < 24; ++v) { const double hz = 170 + 120 * double (r.uni()), place = double (r.uni()), start = double (r.uni()); const double cycles = std::round (hz * size / rate), wobble = std::round (3 + 9 * double (r.uni())); for (int i = 0; i < size; ++i) { const double t = double (i) / size, ph = turn * (cycles * t + start) + 5 * std::sin (turn * (wobble * t + start)); double y = 0; for (int k = 1; k < 14; ++k) y += std::sin (ph * k) / k; p.side[0][size_t (i)] += float (y * (1 - place)); p.side[1][size_t (i)] += float (y * place); } } return level (p); } },
        // Dry and digital
        { "Dust", [] { Pair p; Random r; r.seed (97); scatter (p, r, 400, 24, [] (Random& g) { const double a = double (g.bi()); return [=] (int i) { return a * (i == 0 ? 0.6 : i == 1 ? 1.0 : same::exp (-(i - 1) / 2.5)); }; }); return level (p); } },
        { "Crushed", [] { Pair p; Random r; r.seed (99); for (auto& s : p.side) { float held = 0; for (int i = 0; i < size; ++i) { if (i % 16 == 0) held = std::round (r.bi() * 4) / 4; s[size_t (i)] = held; } } return level (p, 0.3); } },
        { "Dial Tones", [] { Pair p; Random r; r.seed (101); for (int part = 0; part < 32; ++part) { const double a = 600 + 100 * int (r.uni() * 8), b = 1200 + 150 * int (r.uni() * 9); for (int i = 0; i < size / 32; ++i) { const double t = i / rate, w = std::min ({ 1.0, i / 200.0, (size / 32 - 1 - i) / 200.0 }), y = w * (std::sin (turn * a * t) + std::sin (turn * b * t)); for (auto& s : p.side) s[size_t (part * size / 32 + i)] = float (y); } } return level (p, 0.3); } },
        { "Shaken Glass", [] { Pair p; Random r; r.seed (103); scatter (p, r, 60, 3000, [] (Random& g) { const double hz = 3500 + 6500 * double (g.uni()), a = same::pow (double (g.uni()), 2), other = hz * (1.35 + 0.2 * double (g.uni())); return [=] (int i) { return a * (std::sin (turn * hz * i / rate) + (other < 21000 ? 0.5 * std::sin (turn * other * i / rate) : 0)) * burst (i, 2, 420); }; }); return level (p); } },
        // Breath, for the attacks of winds and strings; at full level at the start of a note
        { "Breath", [] { auto p = shaped (105, [] (double hz) { return pink (hz) * (0.1 + bell (hz, 1100, 0.8) + 0.7 * bell (hz, 3400, 0.6)); }); times (p, [] (double t, int c) { return 0.75 + 0.25 * swell (t, 106 + uint64_t (c), 5); }); return level (p); } },
        { "Bow", [] { auto p = shaped (109, [] (double hz) { return pink (hz) * bell (hz, 2300, 1.3); }); Random r; r.seed (110); double held = 1; for (int i = 0; i < size; ++i) { if (i % 109 == 0) held = 0.3 + 0.7 * double (r.uni()); const double g = held * (1 - 0.6 * (i % 109) / 109.0); for (auto& s : p.side) s[size_t (i)] *= float (g); } return level (p); } },
        { "Hollow", [] { return shaped (111, [] (double hz) { double g = 0.01; for (int k = 0; k < 9; ++k) g += bell (hz, 220 * (2 * k + 1), 0.05 / (1 + k)) / (1 + k); return g; }); } },
    };
    return all;
}
}

const std::vector<const char*>& Sample::noiseNames()
{
    static const auto names = [] { std::vector<const char*> v; for (auto& n : noises()) v.push_back (n.name); return v; }();
    return names;
}
std::shared_ptr<const Sample> Sample::noise (int i)
{
    static std::mutex lock;
    static std::vector<std::weak_ptr<const Sample>> made (noises().size());
    static std::shared_ptr<const Sample> usual; // the first one is in every sound
    const std::lock_guard<std::mutex> g (lock);
    const size_t k = size_t (clamp (i, 0, int (noises().size()) - 1));
    auto m = made[k].lock();
    if (! m)
    {
        auto p = noises()[k].make();
        m = create (noises()[k].name, luma::rate, std::move (p.side[0]), std::move (p.side[1]), true);
        if (k == 0) usual = m; else m = computed (m, [k] { return noise (int (k)); });
        made[k] = m;
    }
    return m;
}
}
