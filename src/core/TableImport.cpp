#include "core/TableImport.h"
#include "core/Stop.h"
#include "core/Fft.h"
#include "core/Math.h"
#include <optional>
#include <cstring>
#include <cstdlib>

namespace luma::table
{
namespace
{
constexpr int N = kFrameSize;

// Windowed sinc, exact on whole samples when nothing has to be removed.
float read (const std::vector<float>& x, double at, double cut)
{
    const int half = int (std::ceil (24 / cut)), i0 = int (std::floor (at)), n = int (x.size());
    const double f = at - i0;
    if (cut >= 1 && f < 1e-9) return i0 >= 0 && i0 < n ? x[size_t (i0)] : 0.0f;
    double sum = 0;
    for (int i = -half + 1; i <= half; ++i)
    {
        const int k = i0 + i;
        if (k < 0 || k >= n) continue;
        const double d = i - f, w = std::cos (0.5 * kPi * d / (half + 1)), a = kPi * d * cut;
        sum += double (x[size_t (k)]) * (std::fabs (a) < 1e-9 ? 1 : std::sin (a) / a) * w * w * cut;
    }
    return float (sum);
}
void cycle (const std::vector<float>& x, double start, double period, float* out)
{
    const double step = period / N, cut = step > 1 ? 1 / step : 1;
    for (int i = 0; i < N; ++i) out[i] = read (x, start + i * step, cut);
}
double refine (double a, double b, double c) { const double d = a - 2 * b + c; return std::fabs (d) < 1e-12 ? 0 : clamp (0.5 * (a - c) / d, -0.5, 0.5); }

// The least difference between the sound and itself a little later (cumulative mean normalised difference).
double period (const std::vector<float>& x, int from, int length, double rate, std::optional<Fft>& plan) // plan: kept from one look to the next
{
    const int n = int (x.size()), longest = std::min (int (rate / 25), length / 2), shortest = std::max (2, int (rate / 4000));
    if (longest <= shortest + 2 || from < 0 || from + length > n) return 0;
    const int window = length - longest;
    size_t size = 1; while (size < size_t (length + window)) size *= 2;
    if (! plan || plan->size() != size) plan.emplace (size);
    const Fft& fft = *plan;
    std::vector<Fft::C> both (size, 0), a (size);
    double energy = 0;
    for (int i = 0; i < length; ++i) both[size_t (i)] = x[size_t (from + i)];
    for (int i = 0; i < window; ++i) { both[size_t (i)].imag (x[size_t (from + i)]); energy += double (x[size_t (from + i)]) * x[size_t (from + i)]; }
    if (energy < 1e-7 * window) return 0;
    // Two real sounds in one transform, the second as the imaginary part: told apart by their symmetry.
    fft.forward (both.data());
    for (size_t i = 0; i < size; ++i)
    {
        const Fft::C p = both[i], q = std::conj (both[(size - i) & (size - 1)]), all = p + q, start = p - q; // twice the first, 2i times the second
        a[i] = Fft::C (all.real() * start.imag() - all.imag() * start.real(), all.real() * start.real() + all.imag() * start.imag()) * 0.25;
    }
    fft.inverse (a.data());
    std::vector<double> d (size_t (longest) + 1, 1.0);
    double moving = energy, sum = 0;
    for (int t = 1; t <= longest; ++t)
    {
        const double in = x[size_t (from + t + window - 1)], out = x[size_t (from + t - 1)];
        moving += in * in - out * out;
        const double diff = std::max (0.0, energy + moving - 2 * a[size_t (t)].real());
        sum += diff;
        d[size_t (t)] = sum > 0 ? diff * t / sum : 1;
    }
    int best = -1;
    for (int t = shortest; t < longest; ++t)
        if (d[size_t (t)] < 0.12) { while (t + 1 < longest && d[size_t (t + 1)] < d[size_t (t)]) ++t; best = t; break; }
    if (best < 0)
    {
        best = int (std::min_element (d.begin() + shortest, d.begin() + longest) - d.begin());
        if (d[size_t (best)] > 0.35) return 0;
    }
    return best + refine (d[size_t (best - 1)], d[size_t (best)], d[size_t (std::min (longest, best + 1))]);
}
int windowFor (double rate, size_t n) { return std::min (int (rate * 0.12), int (n)); }
double periodAt (const std::vector<float>& x, int at, double rate, std::optional<Fft>& plan)
{
    const int w = windowFor (rate, x.size());
    return period (x, clamp (at - w / 2, 0, int (x.size()) - w), w, rate, plan);
}

double nearestRise (const std::vector<float>& x, double at, double reach)
{
    const int n = int (x.size());
    double best = at, gap = reach;
    for (int i = std::max (1, int (at - reach)); i < std::min (n, int (at + reach) + 2); ++i)
        if (x[size_t (i - 1)] < 0 && x[size_t (i)] >= 0)
        {
            const double z = i - 1 + double (x[size_t (i - 1)]) / (double (x[size_t (i - 1)]) - x[size_t (i)]);
            if (std::fabs (z - at) < gap) { gap = std::fabs (z - at); best = z; }
        }
    return best;
}
void normalise (Frames& f)
{
    float p = 0; for (float v : f) p = std::max (p, std::fabs (v));
    if (p > 1) for (float& v : f) v /= p;
}
}

const char* name (Import i)
{
    static constexpr const char* names[] = { "Constant size, average pitch", "Follow the pitch", "Follow the pitch, snap to zero", "Constant size, typed", "FFT 256", "FFT 512", "FFT 1024", "FFT 2048", "Spectral estimation" };
    return i < Import::Count ? names[int (i)] : "";
}

double periodAt (const std::vector<float>& x, int at, double rate)
{
    std::optional<Fft> plan;
    return periodAt (x, at, rate, plan);
}
double averagePeriod (const std::vector<float>& x, double rate)
{
    std::optional<Fft> plan;
    std::vector<double> all;
    const int n = int (x.size()), w = windowFor (rate, x.size());
    for (int i = 0; i < 48 && ! stopAsked(); ++i) if (const double p = period (x, int (std::int64_t (n - w) * i / 47), w, rate, plan); p > 0) all.push_back (p);
    if (all.empty()) return 0;
    std::sort (all.begin(), all.end());
    const double middle = all[all.size() / 2];
    double sum = 0; int k = 0;
    for (double p : all) if (std::fabs (p / middle - 1) < 0.03) { sum += p; ++k; }
    return sum / k;
}

Imported fromAudio (const std::vector<float>& given, double rate, Import how, double size)
{
    Imported r;
    std::optional<Fft> plan;
    std::vector<float> x = given;
    for (auto& v : x) if (! std::isfinite (v)) v = 0;
    if (x.size() < 16) { r.error = "This file is too short"; return r; }
    const double n = double (x.size());
    if (how >= Import::Fft256 && how <= Import::Fft2048)
    {
        // Short looks at the sound: band k becomes harmonic k.
        const int m = 256 << (int (how) - int (Import::Fft256)), count = clamp (int (std::ceil (n / (m / 2))), 1, kMaxFrames);
        const Fft smaller { size_t (m) }, whole { size_t (N) };
        for (int k = 0; k < count && ! stopAsked(); ++k)
        {
            const double start = count > 1 ? (n - m) * k / (count - 1) : (n - m) / 2;
            std::vector<Fft::C> s (size_t (m), 0), t (size_t (N), 0);
            for (int i = 0; i < m; ++i) { const int at = int (start) + i; if (at >= 0 && at < int (n)) s[size_t (i)] = double (x[size_t (at)]) * (0.5 - 0.5 * std::cos (2 * kPi * i / m)) * 2; }
            smaller.forward (s.data());
            for (int h = 1; h < m / 2; ++h) { t[size_t (h)] = s[size_t (h)] * double (N) / double (m); t[size_t (N - h)] = std::conj (t[size_t (h)]); }
            whole.inverse (t.data());
            for (auto& c : t) r.frames.push_back (float (c.real()));
        }
        normalise (r.frames);
        r.period = m;
        return r;
    }
    if (how == Import::Fixed) r.period = clamp (size, 2.0, 1e6);
    else
    {
        r.period = averagePeriod (x, rate);
        if (r.period <= 0)
        {
            if (n > 8192 || how != Import::Average) { r.error = "No pitch was found in this sound. Try an FFT mode, or type a size"; return r; }
            r.period = n; // short and without pitch: probably one turn
        }
    }
    if (how == Import::Fixed || how == Import::Average)
    {
        const int cycles = std::max (1, int ((n + (how == Import::Fixed ? r.period - 1 : 1e-6 * n)) / r.period)), count = std::min (cycles, kMaxFrames);
        r.frames.assign (size_t (count) * N, 0.0f);
        for (int k = 0; k < count && ! stopAsked(); ++k) cycle (x, r.period * double (count > 1 && cycles > count ? std::int64_t (k) * (cycles - 1) / (count - 1) : k), r.period, frame (r.frames, k));
        return r;
    }
    if (how == Import::Estimate)
    {
        // Each harmonic is measured where it should be, over a few turns; phases are told from the fundamental's.
        const int count = clamp (int (n / r.period), 1, kMaxFrames);
        r.frames.assign (size_t (count) * N, 0.0f);
        double local = r.period;
        std::vector<double> seen;
        for (int k = 0; k < count && ! stopAsked(); ++k)
        {
            const double centre = count > 1 ? n * k / (count - 1) : n / 2;
            if (const double p = periodAt (x, int (centre), rate, plan); p > 0 && std::fabs (p / r.period - 1) < 0.4) local = p;
            const int w = std::min (int (local * 4), int (n)), from = clamp (int (centre) - w / 2, 0, int (n) - w);
            Spectrum s { std::vector<float> (N / 2 + 1, 0.0f), std::vector<float> (N / 2 + 1, 0.0f) };
            double base = 0, weight = 0;
            seen.resize (size_t (w)); // through a window, the same for every harmonic
            for (int i = 0; i < w; ++i) { const double g = 0.5 - 0.5 * std::cos (2 * kPi * (i + 0.5) / w); seen[size_t (i)] = g * x[size_t (from + i)]; weight += g; }
            constexpr int kAtOnce = 8; // harmonics measured in one pass over the sound: the same sums, several times faster
            for (int first = 1, end = std::min (N / 2, int (local / 2)); first < end; first += kAtOnce)
            {
                double c[kAtOnce], d[kAtOnce], er[kAtOnce], ei[kAtOnce], re[kAtOnce], im[kAtOnce];
                for (int j = 0; j < kAtOnce; ++j)
                {
                    const double turn = 2 * kPi * (first + j) / local;
                    c[j] = std::cos (-turn); d[j] = std::sin (-turn); er[j] = 1; ei[j] = re[j] = im[j] = 0;
                }
                for (const double v : seen) // written out: the product of std::complex looks for infinities each time
                    for (int j = 0; j < kAtOnce; ++j)
                    {
                        re[j] += er[j] * v; im[j] += ei[j] * v;
                        const double t = er[j] * c[j] - ei[j] * d[j]; ei[j] = er[j] * d[j] + ei[j] * c[j]; er[j] = t;
                    }
                for (int h = first; h < std::min (end, first + kAtOnce); ++h)
                {
                    const Fft::C sum (re[h - first], im[h - first]);
                    const double phase = std::arg (sum) + kPi / 2;
                    if (h == 1) base = phase;
                    s.amplitude[size_t (h)] = float (2 * std::abs (sum) / weight);
                    s.phase[size_t (h)] = float (std::remainder (phase - h * base, 2 * kPi));
                }
            }
            synthesise (s, frame (r.frames, k));
        }
        normalise (r.frames);
        return r;
    }
    // Turn after turn, each as long as the pitch says there.
    const int hop = std::max ({ 64, int (rate * 0.01), int (n / 500) }), looks = int (n) / hop + 2;
    std::vector<double> map (size_t (looks), 0.0);
    for (int i = 0; i < looks && ! stopAsked(); ++i) map[size_t (i)] = periodAt (x, std::min (int (n) - 1, i * hop), rate, plan);
    double last = r.period;
    for (auto& p : map) { if (p <= 0 || p > r.period * 3 || p < r.period / 3) p = last; last = p; }
    std::vector<std::pair<double, double>> cuts;
    const bool zero = how == Import::FollowZero;
    double at = zero ? nearestRise (x, r.period / 2, r.period) : 0;
    while (cuts.size() < 200000)
    {
        const double place = at / hop;
        const size_t i = size_t (clamp (int (place), 0, looks - 2));
        double p = map[i] + (map[i + 1] - map[i]) * clamp (place - double (i), 0.0, 1.0);
        if (zero) { const double next = nearestRise (x, at + p, p * 0.25); if (next > at + p * 0.5) p = next - at; }
        if (at + p > n + 0.5) break;
        cuts.emplace_back (at, p);
        at += p;
    }
    if (cuts.empty()) cuts.emplace_back (0, std::min (n, r.period));
    const int count = std::min (int (cuts.size()), kMaxFrames);
    r.frames.assign (size_t (count) * N, 0.0f);
    for (int k = 0; k < count && ! stopAsked(); ++k)
    {
        const auto& c = cuts[count > 1 ? size_t (std::int64_t (k) * std::int64_t (cuts.size() - 1) / (count - 1)) : 0];
        cycle (x, c.first, c.second, frame (r.frames, k));
    }
    return r;
}

Imported fromCycles (const std::vector<std::vector<float>>& all)
{
    Imported r;
    for (const auto& x : all)
    {
        if (x.size() < 2 || count (r.frames) >= kMaxFrames) continue;
        // A turn is a loop: it is resampled with its own end and start around it.
        const size_t n = x.size();
        std::vector<float> loop;
        const size_t around = 64 + 32 * size_t (std::ceil (double (n) / N));
        for (size_t i = 0; i < n + 2 * around; ++i) loop.push_back (x[(i + n * (around / n + 1) - around) % n]);
        r.frames.resize (r.frames.size() + size_t (N));
        cycle (loop, double (around), double (n), frame (r.frames, count (r.frames) - 1));
    }
    if (r.frames.empty()) r.error = "Nothing could be read";
    for (auto& v : r.frames) if (! std::isfinite (v)) v = 0;
    r.period = N;
    return r;
}

Frames fromPicture (const std::vector<float>& lum, int width, int height)
{
    if (width < 1 || height < 1 || lum.size() < size_t (width) * size_t (height)) return Frames (size_t (N), 0.0f);
    const int count = std::min (height, kMaxFrames);
    Frames f (size_t (count) * N, 0.0f);
    for (int k = 0; k < count; ++k)
    {
        const int line = count > 1 ? int (std::int64_t (k) * (height - 1) / (count - 1)) : 0;
        double mean = 0;
        for (int i = 0; i < N; ++i)
        {
            const double at = (i + 0.5) * width / N - 0.5;
            const int a = int (std::floor (at));
            const auto px = [&] (int c) { return lum[size_t (line) * size_t (width) + size_t (clamp (c, 0, width - 1))]; };
            const float v = lerp (px (a), px (a + 1), float (at - a));
            frame (f, k)[i] = v; mean += v;
        }
        for (int i = 0; i < N; ++i) frame (f, k)[i] -= float (mean / N); // a black line is silence, and light alone is not a sound
    }
    return f;
}

double sizeFromText (const std::string& given, double rate)
{
    std::string t;
    for (char c : given) if (c != ' ') t += c;
    if (t.empty()) return 0;
    if ((t[0] >= '0' && t[0] <= '9') || t[0] == '.')
    {
        double v = 0, unit = 0;
        for (char c : t)
        {
            if (c == '.' && unit == 0) unit = 1;
            else if (c < '0' || c > '9') return 0;
            else if (unit > 0) { unit *= 0.1; v += unit * (c - '0'); }
            else v = std::min (1e7, v * 10 + (c - '0'));
        }
        return v >= 2 && v <= 1e6 ? v : 0;
    }
    static constexpr int steps[] = { 9, 11, 0, 2, 4, 5, 7 }; // A to G
    const char letter = char (t[0] >= 'a' && t[0] <= 'z' ? t[0] - 32 : t[0]);
    if (letter < 'A' || letter > 'G') return 0;
    int note = steps[letter - 'A'];
    size_t i = 1;
    if (i < t.size() && (t[i] == '#' || t[i] == 'b')) note += t[i++] == '#' ? 1 : -1;
    const bool below = i < t.size() && t[i] == '-';
    if (below) ++i;
    if (i + 1 != t.size() || t[i] < '0' || t[i] > '9') return 0;
    const int octave = below ? '0' - t[i] : t[i] - '0';
    return rate / (440 * same::exp2 ((note + 12 * (octave + 2) - 69) / 12.0)); // C3 is note 60, as everywhere in Luma
}

std::vector<unsigned char> toWav (const Frames& f)
{
    std::vector<unsigned char> o;
    const auto word = [&] (uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) o.push_back ((unsigned char) (v >> (8 * i))); };
    const auto text = [&] (const char* t) { o.insert (o.end(), t, t + std::strlen (t)); };
    const char* clm = "<!>2048 00000000 wavetable (Luma)";
    const uint32_t clmSize = uint32_t (std::strlen (clm)), dataSize = uint32_t (f.size() * 4), samples = uint32_t (f.size());
    text ("RIFF"); word (4 + (8 + 18) + (8 + 4) + (8 + clmSize + clmSize % 2) + (8 + dataSize), 4); text ("WAVE");
    text ("fmt "); word (18, 4); word (3, 2); word (1, 2); word (44100, 4); word (44100 * 4, 4); word (4, 2); word (32, 2); word (0, 2);
    text ("fact"); word (4, 4); word (samples, 4);
    text ("clm "); word (clmSize, 4); text (clm); if (clmSize % 2) o.push_back (0);
    text ("data"); word (dataSize, 4);
    for (float v : f) { uint32_t b; std::memcpy (&b, &v, 4); word (b, 4); }
    return o;
}

int frameSizeIn (const unsigned char* p, size_t size)
{
    if (size < 12 || std::memcmp (p, "RIFF", 4) != 0 || std::memcmp (p + 8, "WAVE", 4) != 0) return 0;
    for (size_t at = 12; at + 8 <= size;)
    {
        const size_t n = size_t (p[at + 4]) | size_t (p[at + 5]) << 8 | size_t (p[at + 6]) << 16 | size_t (p[at + 7]) << 24;
        if (std::memcmp (p + at, "clm ", 4) == 0)
        {
            if (at + 12 > size || n < 4 || std::memcmp (p + at + 8, "<!>", 3) != 0) return 0;
            int v = 0;
            for (size_t i = at + 11; i < std::min (size, at + 8 + n) && p[i] >= '0' && p[i] <= '9' && v < 100000; ++i) v = v * 10 + (p[i] - '0');
            return v >= 2 && v <= 65536 ? v : 0;
        }
        at += 8 + n + n % 2;
    }
    return 0;
}
}
