#include "core/Sample.h"
#include <mutex>

namespace luma
{
namespace
{
// Early echoes, then noise whose bands die away at their own pace. Nothing is recorded: it is all made here.
struct Room
{
    const char* name;
    float seconds, decay;        // its length; time to -60 dB in the middle
    float bass, treble;          // of that time, for the lows and the highs
    int echoes; float spread;    // early echoes, and over how long
    float rise;                  // seconds before the tail is at its loudest
    enum { Plain, Metal, Backwards, Gated } kind = Plain;
};
constexpr Room rooms[] = {
    { "Small Room", 0.45f, 0.35f, 1.1f, 0.6f, 9, 0.018f, 0.002f },
    { "Studio", 0.8f, 0.6f, 1, 0.75f, 12, 0.03f, 0.004f },
    { "Stairs", 1.8f, 1.5f, 0.8f, 0.8f, 16, 0.07f, 0.01f },
    { "Concert Hall", 3, 2.4f, 1.25f, 0.5f, 18, 0.09f, 0.03f },
    { "Nave", 6, 5.5f, 1.2f, 0.35f, 14, 0.12f, 0.08f },
    { "Tank", 2.5f, 2.2f, 0.7f, 1, 6, 0.02f, 0.002f, Room::Metal },
    { "Spring", 1.6f, 1.6f, 1, 0.5f, 3, 0.03f, 0.001f, Room::Metal },
    { "Backwards", 1.4f, 1, 1, 1, 0, 0, 0, Room::Backwards },
    { "Gated", 0.5f, 3, 1, 1, 10, 0.03f, 0.002f, Room::Gated },
    { "Cupboard", 0.18f, 0.12f, 1.3f, 0.5f, 7, 0.008f, 0.001f },
    { "Bathroom", 1.1f, 0.9f, 0.6f, 1.1f, 14, 0.02f, 0.002f },
    { "Wooden Hold", 1.2f, 0.9f, 1.5f, 0.3f, 12, 0.04f, 0.006f },
    { "Theatre", 2, 1.4f, 1.1f, 0.6f, 20, 0.07f, 0.015f },
    { "Tunnel", 4, 3.5f, 1.4f, 0.4f, 8, 0.15f, 0.02f },
    { "Sea Cave", 5, 4.2f, 1.6f, 0.25f, 10, 0.2f, 0.15f },
    { "Bright Plate", 2.2f, 1.9f, 0.6f, 1.2f, 0, 0, 0.001f },
    { "Dark Plate", 3, 2.7f, 1.1f, 0.3f, 0, 0, 0.001f },
    { "Long Pipe", 2.8f, 2.6f, 1.2f, 0.5f, 5, 0.09f, 0.004f, Room::Metal },
    { "Slow Bloom", 5, 4, 1, 0.7f, 0, 0, 0.55f },
    { "Long Backwards", 3, 2.4f, 1.2f, 0.6f, 0, 0, 0, Room::Backwards },
};

std::shared_ptr<const Sample> make (const Room& r, uint64_t seed)
{
    constexpr double rate = 48000;
    const int n = int (rate * double (r.seconds));
    std::vector<float> side[2];
    for (int c = 0; c < 2; ++c)
    {
        auto& y = side[c];
        y.assign (size_t (n), 0.0f);
        Random g; g.seed (seed * 2 + uint64_t (c));
        // Three bands of the same noise, cut at 300 Hz and 4 kHz.
        double low = 0, high = 0;
        const double a = 1 - same::exp (-2 * kPi * 300 / rate), b = 1 - same::exp (-2 * kPi * 4000 / rate);
        const auto fade = [&] (float share, double t) { return same::exp (-6.9 * t / double (r.decay * share)); };
        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate, x = double (g.bi());
            low += (x - low) * a; high += (x - high) * b;
            double v = low * 3 * fade (r.bass, t) + (high - low) * fade (1, t) + (x - high) * fade (r.treble, t) * 0.7;
            if (r.kind == Room::Metal) // few modes, that ring
            {
                static constexpr double modes[] = { 211, 347, 523, 811, 1153, 1721, 2417, 3391 };
                double m = 0;
                for (int k = 0; k < 8; ++k) m += std::sin (2 * kPi * modes[k] * (c ? 1.004 : 1) * t + k * 1.7) * same::exp (-6.9 * t / double (r.decay) * (0.6 + 0.2 * k));
                v = v * 0.4 + m * 0.25;
            }
            v *= r.rise > 0 ? 1 - same::exp (-t / double (r.rise)) : 1;
            y[size_t (i)] = float (v * 0.35);
        }
        for (int e = 0; e < r.echoes; ++e)
        {
            const double t = 0.0008 + double (r.spread) * same::pow (double (e + g.uni()) / r.echoes, 1.4);
            if (const int at = int (t * rate); at < n) y[size_t (at)] += float ((g.uni() < 0.5f ? -1 : 1) * 0.9 * same::exp (-2.5 * t / double (r.spread)));
        }
        if (r.kind == Room::Backwards) std::reverse (y.begin(), y.end());
        const int out = r.kind == Room::Gated ? int (rate * 0.01) : n / 8;
        for (int i = 0; i < out; ++i) { const float t = float (i) / float (out); y[size_t (n - 1 - i)] *= t * t * (3 - 2 * t); }
        // As in a file of 24 bits, so that it stays the same once written.
        for (auto& v : y) v = std::round (clamp (v, -1.0f, 1.0f) * 8388607.0f) / 8388608.0f;
    }
    return Sample::create (r.name, rate, std::move (side[0]), std::move (side[1]));
}
}

const std::vector<const char*>& Sample::roomNames()
{
    static const auto names = [] { std::vector<const char*> v; for (auto& r : rooms) v.push_back (r.name); return v; }();
    return names;
}
std::shared_ptr<const Sample> Sample::room (int i)
{
    static std::mutex lock;
    static std::weak_ptr<const Sample> made[std::size (rooms)];
    static std::shared_ptr<const Sample> usual; // the first one is in every effect
    const std::lock_guard<std::mutex> g (lock);
    i = clamp (i, 0, int (std::size (rooms)) - 1);
    auto m = made[i].lock();
    if (! m)
    {
        m = make (rooms[i], uint64_t (i) + 40);
        if (i == 0) usual = m; else m = computed (m, [i] { return room (i); });
        made[i] = m;
    }
    return m;
}
}
