#include "core/TableEdit.h"
#include "core/Stop.h"
#include "core/Fft.h"
#include "core/Math.h"
#include <numeric>

namespace luma::table
{
namespace
{
constexpr int N = kFrameSize, H = N / 2;
using C = Fft::C;
const Fft& fft() { static const Fft f { size_t (N) }; return f; }
std::vector<C> spectrumOf (const float* x) { std::vector<C> s (x, x + N); fft().forward (s.data()); return s; }
void soundOf (std::vector<C>& s, float* x)
{
    s[0] = s[0].real(); s[size_t (H)] = s[size_t (H)].real();
    for (int h = 1; h < H; ++h) s[size_t (N - h)] = std::conj (s[size_t (h)]);
    fft().inverse (s.data());
    for (int i = 0; i < N; ++i) x[i] = float (s[size_t (i)].real());
}
float peakOf (const float* x, size_t n) { float p = 0; for (size_t i = 0; i < n; ++i) p = std::max (p, std::fabs (x[i])); return p; }
Range within (const Frames& f, Range r)
{
    if (r.first > r.last) std::swap (r.first, r.last);
    return { clamp (r.first, 0, count (f) - 1), clamp (r.last, 0, count (f) - 1) };
}
// order[new place] = old place
void arrange (Frames& f, const std::vector<int>& order)
{
    Frames out;
    out.reserve (order.size() * size_t (N));
    for (int k : order) out.insert (out.end(), frame (f, k), frame (f, k) + N);
    f = std::move (out);
}
std::vector<int> numbers (int n) { std::vector<int> v (size_t (n), 0); std::iota (v.begin(), v.end(), 0); return v; }
void rotate (std::vector<C>& s, double turns) { for (int h = 1; h < H; ++h) s[size_t (h)] *= std::polar (1.0, 2 * kPi * h * turns); }
bool heard (C c) { return std::abs (c) > 1e-9 * N; }
}

void insert (Frames& f, int at, const Frames& what)
{
    const int room = std::min (count (what), kMaxFrames - count (f));
    if (room > 0) f.insert (f.begin() + std::ptrdiff_t (clamp (at, 0, count (f))) * N, what.begin(), what.begin() + std::ptrdiff_t (room) * N);
}
void remove (Frames& f, Range r)
{
    r = within (f, r);
    if (r.last - r.first + 1 >= count (f)) { f.assign (size_t (N), 0.0f); return; }
    f.erase (f.begin() + std::ptrdiff_t (r.first) * N, f.begin() + std::ptrdiff_t (r.last + 1) * N);
}
void keep (Frames& f, Range r) { r = within (f, r); f = Frames (frame (f, r.first), frame (f, r.last) + N); }
void move (Frames& f, Range r, int before)
{
    r = within (f, r);
    before = clamp (before, 0, count (f));
    if (before >= r.first && before <= r.last + 1) return;
    const auto a = f.begin() + std::ptrdiff_t (r.first) * N, b = f.begin() + std::ptrdiff_t (r.last + 1) * N, to = f.begin() + std::ptrdiff_t (before) * N;
    if (before < r.first) std::rotate (to, a, b); else std::rotate (a, b, to);
}
void reduce (Frames& f, int wanted)
{
    const int n = count (f);
    wanted = clamp (wanted, 1, n);
    std::vector<int> order;
    for (int k = 0; k < wanted; ++k) order.push_back (wanted == 1 ? 0 : int (std::lround (double (k) * (n - 1) / (wanted - 1))));
    arrange (f, order);
}
void reverse (Frames& f) { auto o = numbers (count (f)); std::reverse (o.begin(), o.end()); arrange (f, o); }

void sort (Frames& f, SortBy by, uint64_t seed)
{
    auto order = numbers (count (f));
    if (by == SortBy::Shuffle)
    {
        Random r; r.seed (seed);
        for (size_t i = order.size(); i > 1; --i) std::swap (order[i - 1], order[r.next() % i]);
        arrange (f, order);
        return;
    }
    std::vector<double> key;
    for (int k : order)
    {
        const auto s = spectrumOf (frame (f, k));
        double peak = 0, sum = 0, weighted = 0; int at = 0, rich = 0, highest = 0;
        for (int h = 1; h < H; ++h) { const double a = std::abs (s[size_t (h)]); if (a > peak) { peak = a; at = h; } sum += a; weighted += a * h; }
        for (int h = 1; h < H; ++h) if (peak > 0 && std::abs (s[size_t (h)]) > peak * 0.001) { ++rich; highest = h; }
        key.push_back (by == SortBy::PeakHarmonic ? at : by == SortBy::Brightness ? (sum > 0 ? weighted / sum : 0) : by == SortBy::PeakAmount ? peak
                       : by == SortBy::Richness ? rich : by == SortBy::HighestHarmonic ? highest : std::abs (s[1]));
    }
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return key[size_t (a)] < key[size_t (b)]; });
    arrange (f, order);
}

void draw (float* x, int a, int b, Pen pen, float y0, float y1, uint64_t seed)
{
    a = clamp (a, 0, N); b = clamp (b, 0, N);
    if (b <= a) return;
    Random r; r.seed (seed);
    if (pen == Pen::Smooth)
    {
        // The image is a turn of a wheel: its neighbours beyond the edges are at the other end.
        const std::vector<float> old (x, x + N);
        const int w = std::max (1, (b - a) / 8);
        double sum = 0;
        for (int i = a - w; i <= a + w; ++i) sum += old[size_t ((i + N) % N)];
        for (int i = a; i < b; ++i)
        {
            x[i] = float (sum / (2 * w + 1));
            sum += old[size_t ((i + w + 1) % N)] - old[size_t ((i - w + N) % N)];
        }
        return;
    }
    const int last = std::max (1, b - a - 1);
    for (int i = a; i < b; ++i)
    {
        const float t = float (i - a) / float (last), turn = float (i - a) / float (b - a), high = std::max (std::fabs (y0), std::fabs (y1));
        float y = 0;
        switch (pen)
        {
            case Pen::Flat: y = y1; break;
            case Pen::RampUp: y = lerp (-high, high, t); break;
            case Pen::RampDown: y = lerp (high, -high, t); break;
            case Pen::Line: y = lerp (y0, y1, t); break;
            case Pen::Sine: y = y1 * float (std::sin (2 * kPi * turn)); break;
            case Pen::HalfSine: y = y1 * float (std::sin (kPi * turn)); break;
            case Pen::CurveUp: y = lerp (-high, high, t * t * t); break;
            case Pen::CurveDown: y = lerp (high, -high, t * t * t); break;
            case Pen::Noise: y = high * r.bi(); break;
            default: break;
        }
        x[i] = clamp (y, -1.0f, 1.0f);
    }
}

Spectrum analyse (const float* x)
{
    const auto s = spectrumOf (x);
    Spectrum r { std::vector<float> (size_t (H) + 1, 0.0f), std::vector<float> (size_t (H) + 1, 0.0f) };
    r.amplitude[0] = float (s[0].real() / N);
    for (int h = 1; h <= H; ++h)
    {
        const C c = s[size_t (h)];
        r.amplitude[size_t (h)] = float (std::abs (c) * (h == H ? 1.0 : 2.0) / N);
        if (heard (c)) r.phase[size_t (h)] = float (std::remainder (std::arg (c) + kPi / 2, 2 * kPi));
    }
    return r;
}
void synthesise (const Spectrum& r, float* x)
{
    std::vector<C> s (size_t (N), 0);
    s[0] = double (r.amplitude[0]) * N;
    for (int h = 1; h <= H; ++h) s[size_t (h)] = std::polar (1.0, double (r.phase[size_t (h)]) - kPi / 2) * double (r.amplitude[size_t (h)]) * double (N) / (h == H ? 1.0 : 2.0);
    soundOf (s, x);
}
void change (float* x, Harmonics what, int from, uint64_t seed)
{
    auto s = analyse (x);
    auto &a = s.amplitude, &p = s.phase;
    Random r; r.seed (seed);
    from = clamp (from, 1, H);
    switch (what)
    {
        case Harmonics::Saw: a[0] = 0; for (int h = 1; h <= H; ++h) { a[size_t (h)] = h < H ? float (2 / kPi / h) : 0; p[size_t (h)] = h & 1 ? 0 : float (kPi); } break;
        case Harmonics::ClearLow: for (int h = 0; h <= from; ++h) a[size_t (h)] = 0; break;
        case Harmonics::ClearHigh: for (int h = from; h <= H; ++h) a[size_t (h)] = 0; break;
        case Harmonics::KeepOdd: for (int h = 0; h <= H; h += 2) a[size_t (h)] = 0; break;
        case Harmonics::KeepEven: a[0] = 0; for (int h = 1; h <= H; h += 2) a[size_t (h)] = 0; break;
        case Harmonics::OctaveUp:
            for (int h = H; h >= 1; --h) { a[size_t (h)] = h % 2 ? 0 : a[size_t (h / 2)]; p[size_t (h)] = h % 2 ? 0 : p[size_t (h / 2)]; }
            break;
        case Harmonics::RandomAmplitude: for (int h = 1; h < H; ++h) a[size_t (h)] = r.uni() / float (h); break;
        case Harmonics::RandomPhase: for (int h = 1; h < H; ++h) p[size_t (h)] = float (kPi) * r.bi(); break;
        case Harmonics::ZeroPhase: std::fill (p.begin(), p.end(), 0.0f); break;
        case Harmonics::Fade: for (int h = 2; h <= H; ++h) a[size_t (h)] *= same::pow (float (h), -0.5f); break; // 3 dB per octave
        default: return;
    }
    synthesise (s, x);
    const float peak = peakOf (x, size_t (N));
    if (peak > 1) for (int i = 0; i < N; ++i) x[i] /= peak;
}

bool wholeTable (Process p) { return p == Process::Halve || p == Process::Double || p == Process::Pwm; }

void apply (Frames& f, Range r, Process what, int size, int selected)
{
    r = within (f, r);
    selected = clamp (selected, 0, count (f) - 1);
    size = clamp (size, 1, N);
    const int edge = std::min (size, N / 2), lines = std::max (1, N / size), wide = clamp (size / 64, 1, 32); // lines: how many cells the grid has
    if (what == Process::NormaliseTogether)
    {
        const size_t n = size_t (r.last - r.first + 1) * N;
        const float peak = peakOf (frame (f, r.first), n);
        if (peak > 1e-6f) for (size_t i = 0; i < n; ++i) frame (f, r.first)[i] /= peak;
        return;
    }
    if (what == Process::Halve || what == Process::Double)
    {
        // Two turns in an image become two images, or the other way round.
        Frames out;
        const int n = count (f);
        if (what == Process::Halve)
            for (int k = 0; k < std::min (n, kMaxFrames / 2); ++k)
                for (int half = 0; half < 2; ++half)
                {
                    const float* x = frame (f, k) + half * N / 2;
                    for (int i = 0; i < N; ++i) { const int j = i / 2; out.push_back (i % 2 ? 0.5f * (x[j] + x[(j + 1) % (N / 2)]) : x[j]); }
                }
        else
            for (int k = 0; k < n; k += 2)
                for (int i = 0; i < N; ++i)
                {
                    const float* x = frame (f, std::min (n - 1, k + i / (N / 2)));
                    const int j = (i % (N / 2)) * 2;
                    out.push_back (0.5f * (x[j] + x[j + 1]));
                }
        f = std::move (out);
        return;
    }
    if (what == Process::Pwm)
    {
        // The image is squeezed into a shorter and shorter part of the turn, the rest is at its last value.
        const Frames x (frame (f, selected), frame (f, selected) + N);
        f.assign (size_t (kMaxFrames) * N, 0.0f);
        for (int k = 0; k < kMaxFrames; ++k)
        {
            const double width = N * (1 - 0.95 * k / (kMaxFrames - 1));
            for (int i = 0; i < N; ++i)
            {
                const double at = i * double (N) / width;
                const int j = int (at);
                if (j < N) frame (f, k)[i] = lerp (x[size_t (j)], x[size_t (j + 1 < N ? j + 1 : k == 0 ? 0 : j)], float (at - j));
                else frame (f, k)[i] = x.back();
            }
        }
        return;
    }
    if (what == Process::BlurFrames)
    {
        const Frames old = f;
        for (int k = r.first; k <= r.last; ++k)
        {
            const int a = std::max (r.first, k - wide), b = std::min (r.last, k + wide);
            for (int i = 0; i < N; ++i) { double s = 0; for (int j = a; j <= b; ++j) s += frame (old, j)[i]; frame (f, k)[i] = float (s / (b - a + 1)); }
        }
        return;
    }
    const auto model = spectrumOf (frame (f, selected));
    for (int k = r.first; k <= r.last; ++k)
    {
        float* x = frame (f, k);
        switch (what)
        {
            case Process::Normalise: { const float p = peakOf (x, size_t (N)); if (p > 1e-6f) for (int i = 0; i < N; ++i) x[i] /= p; break; }
            case Process::RemoveOffset: { double m = 0; for (int i = 0; i < N; ++i) m += x[i]; for (int i = 0; i < N; ++i) x[i] -= float (m / N); break; }
            case Process::FadeEdges: for (int i = 0; i < edge; ++i) { const float g = float (i) / float (edge); x[i] *= g; x[N - 1 - i] *= g; } break;
            case Process::CrossfadeEdges:
            {
                // Both ends go to the value half way between them.
                const float gap = x[0] - x[N - 1];
                for (int i = 0; i < edge; ++i) { const float g = 0.5f * (1 - float (i) / float (edge)); x[i] -= gap * g; x[N - 1 - i] += gap * g; }
                break;
            }
            case Process::FlipVertical: for (int i = 0; i < N; ++i) x[i] = -x[i]; break;
            case Process::FlipHorizontal: std::reverse (x, x + N); break;
            case Process::ZeroCrossing:
            {
                // The rising crossing nearest to the start; without one, the lowest value in size.
                int best = -1, quiet = 0;
                for (int d = 0; d <= H && best < 0; ++d)
                    for (int i : { d, N - d })
                        if (const int at = i % N; best < 0 && x[(at + N - 1) % N] < 0 && x[at] >= 0) best = at;
                for (int i = 0; i < N; ++i) if (std::fabs (x[i]) < std::fabs (x[quiet])) quiet = i;
                std::rotate (x, x + (best >= 0 ? best : quiet), x + N);
                break;
            }
            case Process::Reduce: for (int i = 0; i < N; ++i) x[i] = x[i - i % size]; break;
            case Process::Silence: std::fill (x, x + N, 0.0f); break;
            default:
            {
                auto s = spectrumOf (x);
                if (what == Process::RemoveFundamental) s[1] = 0;
                if (what == Process::LowPass) { s[0] = 0; for (int h = lines + 1; h <= H; ++h) s[size_t (h)] = 0; }
                if (what == Process::HighPass) for (int h = 0; h < std::min (lines, H); ++h) s[size_t (h)] = 0;
                if (what == Process::AlignPhases && heard (s[1])) rotate (s, (-kPi / 2 - std::arg (s[1])) / (2 * kPi));
                if (what == Process::SamePhases) for (int h = 1; h < H; ++h) s[size_t (h)] = std::polar (std::abs (s[size_t (h)]), std::arg (model[size_t (h)]));
                if (what == Process::SameSpectrum) for (int h = 1; h < H; ++h) s[size_t (h)] = std::polar (std::abs (model[size_t (h)]), std::arg (s[size_t (h)]));
                if (what == Process::BlurHarmonics)
                {
                    const auto old = s;
                    for (int h = 1; h < H; ++h)
                    {
                        const int a = std::max (1, h - wide), b = std::min (H - 1, h + wide);
                        double m = 0; for (int j = a; j <= b; ++j) m += std::abs (old[size_t (j)]);
                        s[size_t (h)] = std::polar (m / (b - a + 1), std::arg (old[size_t (h)]));
                    }
                }
                soundOf (s, x);
                break;
            }
        }
    }
}

void morph (Frames& f, Morph how, int wanted)
{
    const int n = count (f);
    wanted = clamp (wanted, n, kMaxFrames);
    if (n < 2) return;
    std::vector<std::vector<C>> s;
    if (how != Morph::Crossfade)
        for (int k = 0; k < n; ++k)
        {
            s.push_back (spectrumOf (frame (f, k)));
            auto& x = s.back();
            if (how == Morph::SpectralZeroPhases) for (int h = 1; h < H; ++h) x[size_t (h)] = C (0, -std::abs (x[size_t (h)]));
            if (how == Morph::SpectralZeroFundamental && heard (x[1])) rotate (x, (-kPi / 2 - std::arg (x[1])) / (2 * kPi));
        }
    Frames out (size_t (wanted) * N, 0.0f);
    for (int k = 0; k < wanted; ++k)
    {
        const double at = double (k) * (n - 1) / (wanted - 1);
        const int i = std::min (n - 2, int (at));
        const double t = at - i;
        if (how == Morph::Crossfade)
        {
            for (int j = 0; j < N; ++j) frame (out, k)[j] = lerp (frame (f, i)[j], frame (f, i + 1)[j], float (t));
            continue;
        }
        std::vector<C> x (size_t (N), 0);
        const auto &a = s[size_t (i)], &b = s[size_t (i + 1)];
        x[0] = a[0] * (1 - t) + b[0] * t;
        x[size_t (H)] = a[size_t (H)] * (1 - t) + b[size_t (H)] * t;
        for (int h = 1; h < H; ++h)
        {
            // Amplitudes and phases each go their way, the phase by the shorter one.
            const C u = a[size_t (h)], v = b[size_t (h)];
            const double pu = heard (u) ? std::arg (u) : std::arg (v), pv = heard (v) ? std::arg (v) : pu;
            x[size_t (h)] = std::polar (std::abs (u) * (1 - t) + std::abs (v) * t, pu + t * std::remainder (pv - pu, 2 * kPi));
        }
        soundOf (x, frame (out, k));
    }
    f = std::move (out);
}

void apply (Frames& f, const Formula& formula, int selected, uint64_t seed)
{
    if (! formula.ok()) return;
    const bool all = formula.wholeTable(), bins = formula.uses (Formula::Q);
    if (all && count (f) == 1) { const Frames one = f; f.clear(); for (int k = 0; k < kMaxFrames; ++k) f.insert (f.end(), one.begin(), one.end()); }
    const int n = count (f);
    selected = clamp (selected, 0, n - 1);
    std::vector<double> noise (size_t (N), 0.0);
    Random r; r.seed (seed);
    for (auto& v : noise) v = r.bi();
    const Frames chosen (frame (f, selected), frame (f, selected) + N);
    const auto chosenBins = bins ? analyse (chosen.data()) : Spectrum {};
    for (int k = all ? 0 : selected; k <= (all ? n - 1 : selected) && ! stopAsked(); ++k)
    {
        float* x = frame (f, k);
        Formula::Values v {};
        v[Formula::Y] = n > 1 ? double (k) / (n - 1) : 0;
        v[Formula::Z] = v[Formula::Y] * 2 - 1;
        if (bins)
        {
            auto s = analyse (x);
            s.amplitude[0] = 0;
            for (int h = 1; h <= H; ++h)
            {
                auto &a = s.amplitude[size_t (h)], &p = s.phase[size_t (h)];
                if (h > 512) { if (! formula.uses (Formula::In)) a = 0; continue; } // beyond, nothing can be said: what is there stays
                v[Formula::Q] = h; v[Formula::In] = a; v[Formula::Sel] = chosenBins.amplitude[size_t (h)]; v[Formula::Rand] = noise[size_t (h)];
                v[Formula::W] = double (h) / 512; v[Formula::X] = v[Formula::W] * 2 - 1;
                const double y = clamp (formula.eval (v), -4.0, 4.0);
                if (! formula.uses (Formula::In)) p = 0;
                if (y < 0) p += float (kPi);
                a = float (std::fabs (y));
            }
            synthesise (s, x);
            const float peak = peakOf (x, size_t (N));
            if (peak > 1) for (int i = 0; i < N; ++i) x[i] /= peak;
            continue;
        }
        for (int i = 0; i < N; ++i)
        {
            v[Formula::W] = double (i) / (N - 1); v[Formula::X] = v[Formula::W] * 2 - 1;
            v[Formula::In] = x[i]; v[Formula::Sel] = chosen[size_t (i)]; v[Formula::Rand] = noise[size_t (i)];
            x[i] = float (clamp (formula.eval (v), -1.0, 1.0));
        }
    }
}
}
