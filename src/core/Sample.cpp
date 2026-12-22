#include "core/Sample.h"
#include "core/Stop.h"
#include "core/Fft.h"
#include <array>
#include <functional>

namespace houle
{
std::shared_ptr<const Sample> Sample::create (std::string name, double rate, std::vector<float> left, std::vector<float> right, bool circular)
{
    auto s = std::make_shared<Sample>();
    s->title = std::move (name);
    s->hz = std::isfinite (rate) && rate > 100 ? rate : 48000;
    s->round = circular;
    if (right.size() != left.size()) right = left;
    if (left.empty()) { left.assign (1, 0.0f); right = left; }
    for (auto* c : { &left, &right }) for (auto& x : *c) x = std::isfinite (x) ? clamp (x, -kLoudest, kLoudest) : 0.0f;

    // Half-band low-pass for each halving: flat to 0.21 of the rate, -90 dB from 0.29.
    constexpr int half = 31;
    double h[half + 1] {}, sum = 0;
    const auto bessel = [] (double x) { double t = 1, y = 1; for (int k = 1; k < 30; ++k) { t *= x / (2 * k); y += t * t; } return y; };
    for (int i = 0; i <= half; ++i)
    {
        const double u = double (i) / (half + 1);
        h[i] = (i == 0 ? 0.5 : std::sin (kPi * i / 2) / (kPi * i)) * bessel (9 * std::sqrt (1 - u * u)) / bessel (9);
        sum += i == 0 ? h[i] : 2 * h[i];
    }
    for (auto& x : h) x /= sum;

    const auto pad = [&] (std::vector<float>& x)
    {
        const int n = int (x.size());
        std::vector<float> y (size_t (n + 2 * margin), 0.0f);
        std::copy (x.begin(), x.end(), y.begin() + margin);
        if (circular) for (int i = 0; i < margin; ++i) { y[size_t (margin - 1 - i)] = x[size_t ((n - 1 - i % n))]; y[size_t (margin + n + i)] = x[size_t (i % n)]; }
        return y;
    };
    std::vector<float> now[2] { std::move (left), std::move (right) };
    for (int l = 0; l < 10; ++l)
    {
        const int n = int (now[0].size());
        Level v;
        v.length = n;
        for (int c = 0; c < 2; ++c) v.data[c] = pad (now[c]);
        s->levels.push_back (std::move (v));
        if (n < 64 || (circular && n % 2)) break;
        for (auto& x : now)
        {
            std::vector<float> y (size_t ((n + 1) / 2));
            const auto at = [&] (int i) { return double (circular ? x[size_t ((i % n + n) % n)] : i < 0 || i >= n ? 0 : x[size_t (i)]); };
            for (int i = 0; i < int (y.size()); ++i)
            {
                double a = h[0] * at (2 * i);
                for (int k = 1; k <= half; ++k) a += h[k] * (at (2 * i - k) + at (2 * i + k));
                y[size_t (i)] = float (a);
            }
            x = std::move (y);
        }
    }
    return s;
}

const std::vector<std::shared_ptr<const Sample>>& computedNoises()
{
    static const auto all = []
    {
        constexpr int size = 1 << 17; // 2.7 s, long enough not to be heard as a loop
        constexpr double rate = 48000;
        const Fft f { size_t (size) };
        std::vector<std::shared_ptr<const Sample>> v;
        // Shaped in frequency: exact slopes, and the end meets the beginning.
        const auto shaped = [&] (const char* name, uint64_t seed, const std::function<double (double)>& gain)
        {
            std::vector<float> side[2];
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
                for (auto& y : x) side[c].push_back (float (y.real() * g));
            }
            v.push_back (Sample::create (name, rate, std::move (side[0]), std::move (side[1]), true));
        };
        shaped ("White", 11, [] (double) { return 1.0; });
        shaped ("Pink", 21, [] (double hz) { return 1 / std::sqrt (std::max (hz, 15.0)); });
        shaped ("Brown", 31, [] (double hz) { return 1 / std::max (hz, 20.0); });
        {
            // Particles in a counter: short dry clicks, at random times, each at its own place.
            Random r; r.seed (41);
            std::vector<float> side[2] { std::vector<float> (static_cast<size_t> (size)), std::vector<float> (static_cast<size_t> (size)) };
            for (double t = 0; t < size;)
            {
                const float level = 0.35f + 0.65f * r.uni(), place = r.uni(), hz = 1800 + 2600 * r.uni(), sign = r.uni() < 0.5f ? -1.0f : 1.0f;
                for (int i = 0; i < 300; ++i)
                {
                    const float y = sign * level * std::exp (-float (i) / 38) * std::cos (6.2831853f * hz * float (i) / float (rate)) * std::min (1.0f, 0.4f + 0.3f * float (i));
                    const size_t at = size_t (int (t) + i) % size_t (size);
                    side[0][at] += y * (1 - place); side[1][at] += y * place;
                }
                t += -std::log (1 - double (r.uni())) * rate / 24; // 24 each second on average
            }
            v.push_back (Sample::create ("Geiger", rate, std::move (side[0]), std::move (side[1]), true));
        }
        return v;
    }();
    return all;
}

// 16 points of a windowed sine cardinal, for 256 places between two samples.
namespace
{
constexpr int taps = 16, places = 256;
struct Sinc
{
    alignas (32) float c[places + 1][taps];
    Sinc()
    {
        const auto bessel = [] (double x) { double t = 1, y = 1; for (int k = 1; k < 30; ++k) { t *= x / (2 * k); y += t * t; } return y; };
        for (int p = 0; p <= places; ++p)
        {
            double sum = 0, w[taps];
            for (int i = 0; i < taps; ++i)
            {
                const double x = double (i - taps / 2 + 1) - double (p) / places, u = x / (taps / 2);
                const double s = std::fabs (x) < 1e-9 ? 0.96 : std::sin (kPi * x * 0.96) / (kPi * x);
                w[i] = std::fabs (u) >= 1 ? 0 : s * bessel (7.5 * std::sqrt (1 - u * u)) / bessel (7.5);
                sum += w[i];
            }
            for (int i = 0; i < taps; ++i) c[p][i] = float (w[i] / sum);
        }
    }
};
const Sinc& sinc() noexcept { static const Sinc s; return s; }
}

void prepareSamples() { sinc(); computedNoises(); }

void SamplePlayer::start (const Sample& s, float where, bool rising) noexcept
{
    if (alive && ! fresh) { tailPosition = position; tail = 1; }
    else { fresh = true; fade = rising ? 0.0f : 1.0f; tail = 0; }
    position = double (clamp (where, 0.0f, 1.0f)) * std::max (0, s.length() - 1);
    alive = true;
}

void SamplePlayer::step (const Sample& s, const SampleTargets& to, int samples) noexcept
{
    if (! alive) return;
    const float k = 1.0f / float (samples);
    const double want = clamp (to.speed * s.rate() / rate, 1e-6, 512.0);
    if (fresh) speed = want;
    dspeed = (want - speed) / samples;
    loop = to.loop;
    // Up to 1.4 when oversampled: what folds stays above what can be heard.
    int best = 0;
    for (double x = std::max (speed, want); x > fastest && best < s.numLevels() - 1; x *= 0.5) ++best;
    from = fresh ? best : std::min (level, s.numLevels() - 1);
    level = best;
    mixAt = from == level ? 1.0f : 0.0f; dmix = from == level ? 0.0f : k;
    if (fresh) { l = to.left; r = to.right; }
    dl = (to.left - l) * k; dr = (to.right - r) * k;
    dfade = float ((to.on ? 1 : -1) / (rate * 0.005));
    fresh = false;
}

void SamplePlayer::render (const Sample& s, float* left, float* right, float* mono, int n) noexcept
{
    const auto& table = sinc();
    const double length = s.length();
    // The two readings share their coefficients.
    const auto read = [&] (int lev, double at, float g, float* y)
    {
        const double p = std::ldexp (at, -lev);
        const int size = s.length (lev);
        int i = int (std::floor (p));
        const float f = float (p - i) * places;
        const int a = int (f);
        const float t = f - float (a);
        if (i < 0 || i > size) return;
        const float *u = table.c[a], *v = table.c[std::min (a + 1, places)];
        for (int c = 0; c < 2; ++c)
        {
            const float* x = s.channel (c, lev) + i - taps / 2 + 1;
            float sum = 0;
            for (int j = 0; j < taps; ++j) sum += x[j] * (u[j] + (v[j] - u[j]) * t);
            y[c] += sum * g;
        }
    };
    // A recording whose end does not meet its beginning is crossed over for 10 ms.
    const double cross = s.circular() ? 0 : std::min (length * 0.25, s.rate() * 0.01), turn = length - cross;
    for (int i = 0; i < n && alive; ++i)
    {
        float y[2] {};
        const auto both = [&] (double at, float g)
        {
            if (mixAt < 1) read (from, at, g * (1 - mixAt), y);
            if (mixAt > 0) read (level, at, g * mixAt, y);
        };
        const auto sound = [&] (double at, float g)
        {
            if (loop && cross > 0 && at > turn)
            {
                const float x = clamp (float ((at - turn) / cross), 0.0f, 1.0f);
                both (at, g * std::cos (x * float (kPi / 2))); both (at - turn, g * std::sin (x * float (kPi / 2)));
            }
            else both (at, g);
        };
        const auto onwards = [&] (double& at)
        {
            at += speed;
            if (at < length) return true;
            if (loop) at = std::fmod (at - (cross > 0 ? turn : length), length);
            return loop || at <= length + 8;
        };
        const float old = tail * tail * (3 - 2 * tail);
        sound (position, 1 - old);
        if (tail > 0) sound (tailPosition, old);
        mixAt = std::min (1.0f, mixAt + dmix);
        fade = clamp (fade + dfade, 0.0f, 1.0f);
        const float g = fade * fade * (3 - 2 * fade);
        left[i] += y[0] * g * l; right[i] += y[1] * g * r;
        if (mono) mono[i] += (y[0] + y[1]) * 0.5f * g;
        l += dl; r += dr;
        speed += dspeed;
        if (! onwards (position)) alive = tail > 0;
        if (tail > 0) { tail = onwards (tailPosition) ? std::max (0.0f, tail - std::fabs (dfade)) : 0.0f; }
        if (fade <= 0 && dfade < 0) alive = false;
    }
}
}
