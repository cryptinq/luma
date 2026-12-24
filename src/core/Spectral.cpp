#include "core/Spectral.h"
#include "core/Fft.h"
#include <mutex>

namespace luma
{
constexpr int N = kSpectralSize, H = kSpectralHop;

// --- What is prepared
static std::shared_ptr<const Spectrum> make (const std::shared_ptr<const Sample>& s, const std::atomic<bool>* stop)
{
    // What strikes covers many frequencies for a short time, what lasts a few frequencies for long: the medians
    // along each direction tell them apart.
    auto r = std::make_shared<Spectrum>();
    constexpr int size = 1024, hop = 256, bins = size / 2 + 1, across = 17;
    const int n = s->length(), frames = (n + size) / hop + 1, along = clamp (int (0.2 * s->rate() / hop) | 1, 5, 61);
    const Fft fft { size_t (size) };
    std::vector<float> w (static_cast<size_t> (size));
    for (int i = 0; i < size; ++i) w[size_t (i)] = float (0.5 - 0.5 * std::cos (2 * kPi * i / size));
    std::vector<float> hits[2] { std::vector<float> (size_t (n)), std::vector<float> (size_t (n)) };
    std::vector<std::vector<Fft::C>> kept (static_cast<size_t> (along)); // the frames around the one that is decided
    std::vector<std::vector<float>> levels (static_cast<size_t> (along), std::vector<float> (static_cast<size_t> (bins)));
    const auto analyse = [&] (int f)
    {
        auto& x = kept[size_t (f % along)];
        x.assign (static_cast<size_t> (size), Fft::C());
        for (int i = 0; i < size; ++i) if (const int at = f * hop - size / 2 + i; at >= 0 && at < n) x[size_t (i)] = Fft::C (double (s->channel (0)[at]), double (s->channel (1)[at])) * double (w[size_t (i)]);
        fft.forward (x.data());
        for (int k = 0; k < bins; ++k) levels[size_t (f % along)][size_t (k)] = float (std::sqrt (std::norm (x[size_t (k)]) + std::norm (x[size_t ((size - k) % size)])));
    };
    std::vector<float> sorted, mask (static_cast<size_t> (bins)), row;
    std::vector<Fft::C> y;
    for (int f = 0; f < std::min (along / 2, frames); ++f) analyse (f);
    for (int f = 0; f < frames; ++f)
    {
        if (stop && *stop) return {};
        if (f + along / 2 < frames) analyse (f + along / 2);
        const int f0 = std::max (0, f - along / 2), f1 = std::min (frames - 1, f + along / 2);
        for (int k = 0; k < bins; ++k)
        {
            const auto middle = [&] { const auto m = sorted.begin() + std::ptrdiff_t (sorted.size() / 2); std::nth_element (sorted.begin(), m, sorted.end()); return double (*m); };
            sorted.clear(); for (int g = f0; g <= f1; ++g) sorted.push_back (levels[size_t (g % along)][size_t (k)]);
            const double lasts = middle();
            sorted.clear(); for (int b = std::max (0, k - across / 2); b <= std::min (bins - 1, k + across / 2); ++b) sorted.push_back (levels[size_t (f % along)][size_t (b)]);
            const double strikes = middle(), q = strikes * strikes, p = lasts * lasts * 6; // only what is clearly a stroke
            mask[size_t (k)] = float (q / (q + p + 1e-18));
        }
        y = kept[size_t (f % along)];
        for (int k = 0; k < size; ++k) y[size_t (k)] *= double (mask[size_t (std::min (k, size - k))]);
        fft.inverse (y.data());
        for (int i = 0; i < size; ++i) if (const int at = f * hop - size / 2 + i; at >= 0 && at < n) { const double g = double (w[size_t (i)]) / 1.5; hits[0][size_t (at)] += float (y[size_t (i)].real() * g); hits[1][size_t (at)] += float (y[size_t (i)].imag() * g); }
    }
    std::vector<float> tone[2] { hits[0], hits[1] };
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) tone[c][size_t (i)] = s->channel (c)[i] - hits[c][size_t (i)];
    for (float at : recording::slices (*s, 0.15f)) r->onsets.push_back (at * float (n));
    if (stop && *stop) return {}; // the attacks may have been left half-way
    float top[2] {};
    for (int i = 0; i < std::min (n, int (s->rate() * 0.005)); ++i) for (int c = 0; c < 2; ++c) { top[0] = std::max (top[0], std::fabs (hits[c][size_t (i)])); top[1] = std::max (top[1], std::fabs (tone[c][size_t (i)])); }
    r->struck = top[0] > top[1];
    r->tone = Sample::create (s->name(), s->rate(), std::move (tone[0]), std::move (tone[1]));
    r->hits = Sample::create (s->name(), s->rate(), std::move (hits[0]), std::move (hits[1]));
    return r;
}
namespace { struct Made { std::weak_ptr<const Sample> from; std::weak_ptr<const Spectrum> what; }; }
static std::mutex lock;
static std::vector<Made> all;
std::shared_ptr<const Spectrum> Spectrum::ready (const std::shared_ptr<const Sample>& s)
{
    if (! s) return {};
    const std::lock_guard<std::mutex> g (lock);
    for (auto& m : all) if (m.from.lock() == s) if (auto i = m.what.lock()) return i;
    return {};
}
std::shared_ptr<const Spectrum> Spectrum::of (const std::shared_ptr<const Sample>& s, const std::atomic<bool>* stop)
{
    if (! s || s->length() < 1) return {};
    if (auto i = ready (s)) return i;
    auto made = make (s, stop);
    if (! made) return {};
    const std::lock_guard<std::mutex> g (lock);
    all.erase (std::remove_if (all.begin(), all.end(), [] (auto& m) { return m.what.expired() || m.from.expired(); }), all.end());
    all.push_back ({ s, made });
    return made;
}

Spectrogram spectrogram (const Sample& s, float from, float to, int columns, int rows, double lowest, double highest)
{
    Spectrogram g; g.columns = std::max (1, columns); g.rows = std::max (1, rows); g.level.resize (size_t (g.columns) * size_t (g.rows));
    constexpr int size = 2048;
    const Fft fft { size_t (size) };
    std::vector<Fft::C> x (static_cast<size_t> (size));
    for (int c = 0; c < g.columns; ++c)
    {
        const int centre = int ((double (from) + double (to - from) * (c + 0.5) / g.columns) * s.length());
        for (int i = 0; i < size; ++i) { const int at = centre - size / 2 + i; x[size_t (i)] = at >= 0 && at < s.length() ? double (s.channel (0)[at] + s.channel (1)[at]) * 0.5 * (0.5 - 0.5 * std::cos (2 * kPi * i / size)) : 0.0; }
        fft.forward (x.data());
        const auto place = [&] (double row) { return lowest * same::pow (highest / lowest, row / g.rows) * size / s.rate(); };
        for (int r = 0; r < g.rows; ++r)
        {
            const double a = place (r), b = place (r + 1);
            double top = 0;
            for (int k = int (a); k <= std::max (int (a) + 1, int (b)) && k < size / 2; ++k) top = std::max (top, std::abs (x[size_t (k)]));
            g.level[size_t (c) * size_t (g.rows) + size_t (r)] = float (clamp (1 + 20 * same::log10 (top * 4 / size + 1e-9) / 80, 0.0, 1.0)); // 80 dB from black to white
        }
    }
    return g;
}

std::shared_ptr<const Sample> soundOf (const Spectrogram& g, std::string name, double seconds, double rate, double lowest, double highest)
{
    if (g.columns < 1 || g.rows < 1 || g.level.size() < size_t (g.columns) * size_t (g.rows)) return {};
    // Each row is a partial of its own, whose phase is drawn. The sides are drawn apart, for width.
    const int n = std::max (N, int (seconds * rate)), hop = 512, size = hop * 4, frames = n / hop + 4;
    const Fft fft { size_t (size) };
    Random rnd; rnd.seed (uint64_t (g.columns) * 7919 + uint64_t (g.rows));
    std::vector<float> y[2] { std::vector<float> (size_t (n)), std::vector<float> (size_t (n)) };
    std::vector<double> phase[2] { std::vector<double> (size_t (size / 2)), std::vector<double> (size_t (size / 2)) };
    for (auto& p : phase) for (auto& v : p) v = double (rnd.uni()) * 2 * kPi;
    std::vector<Fft::C> x;
    for (int f = 0; f < frames; ++f)
    {
        x.assign (size_t (size), Fft::C());
        const double along = clamp (double (f - 1) * hop / n, 0.0, 1.0) * (g.columns - 1);
        const int c0 = int (along), c1 = std::min (c0 + 1, g.columns - 1);
        for (int k = 1; k < size / 2; ++k)
        {
            const double hz = k * rate / size, row = same::log (hz / lowest) / same::log (highest / lowest) * g.rows - 0.5;
            if (row < -0.5 || row > g.rows - 0.5) continue;
            const int r0 = clamp (int (std::floor (row)), 0, g.rows - 1), r1 = std::min (r0 + 1, g.rows - 1);
            const auto at = [&] (int c, int r) { return double (g.level[size_t (c) * size_t (g.rows) + size_t (r)]); };
            const double t = along - c0, u = clamp (row - r0, 0.0, 1.0), v = (at (c0, r0) * (1 - u) + at (c0, r1) * u) * (1 - t) + (at (c1, r0) * (1 - u) + at (c1, r1) * u) * t;
            if (v <= 0.02) continue;
            const double level = same::pow (10.0, (v - 1) * 60 / 20) / std::sqrt (double (k)); // 60 dB, and each octave as loud as the next
            const double turn = 2 * kPi * k * f * hop / size;
            const Fft::C l = std::polar (level, phase[0][size_t (k)] + turn), q = std::polar (level, phase[1][size_t (k)] + turn), i (0, 1);
            x[size_t (k)] = l + i * q; x[size_t (size - k)] = std::conj (l) + i * std::conj (q);
        }
        fft.inverse (x.data());
        for (int i = 0; i < size; ++i) if (const int at = (f - 3) * hop + i; at >= 0 && at < n) { const double w = 0.5 - 0.5 * std::cos (2 * kPi * i / size); y[0][size_t (at)] += float (x[size_t (i)].real() * w); y[1][size_t (at)] += float (x[size_t (i)].imag() * w); }
    }
    float top = 1e-9f;
    for (auto& c : y) for (float v : c) top = std::max (top, std::fabs (v));
    for (auto& c : y) for (float& v : c) v *= 0.9f / top;
    return Sample::create (std::move (name), rate, std::move (y[0]), std::move (y[1]));
}

// --- What is done during a note
SpectralPool::SpectralPool() : memory (new float[size_t (most) * size_t (SpectralLane::need)]), window (size_t (N)), first (size_t (N)), xr (size_t (N)), xi (size_t (N)), pr (size_t (N)), pi (size_t (N)), power (size_t (N / 2 + 1)), body (size_t (N / 2 + 1)), outRe (size_t (N)), outIm (size_t (N))
{
    for (int i = 0; i < most; ++i)
    {
        float* m = memory.get() + size_t (i) * size_t (SpectralLane::need);
        lanes[i].re = m; lanes[i].im = m + N; lanes[i].sound[0] = m + N * 2; lanes[i].sound[1] = m + N * 2 + SpectralLane::room + SpectralLane::margin * 2;
    }
    for (int i = 0; i < N; ++i) window[size_t (i)] = float (0.5 - 0.5 * std::cos (2 * kPi * i / N));
    // The first frame of a note stands for those that should have come before: it is centred one hop later than
    // where the note begins, and closes as the later ones open.
    for (int i = 0; i < N; ++i)
    {
        double before = 0;
        for (int j = i; j < N; j += H) before += double (window[size_t (j)]) * double (window[size_t (j)]);
        first[size_t (i)] = i < H - SpectralLane::margin || window[size_t (i)] < 1e-6f ? 0.0f : float (before / 1.5 / double (window[size_t (i)]));
    }
}

void SpectralPool::frame (SpectralLane& v, const Sample& s, double centre, const SpectralTargets& to, double step, double rate, const Spectrum* parts, uint32_t seed, double travel) noexcept
{
    const int length = s.length (v.level), at = int (std::floor (centre / double (1 << v.level) + 0.5 + 1e-6));
    const double hz = s.rate() / double (1 << v.level); // of the arrays
    const float *a = s.channel (0, v.level), *b = s.channel (1, v.level);
    const bool begins = v.frames == 0;
    // Where a stroke begins, the phases are those of the recording again: it is as sharp as it was.
    bool renew = false;
    if (parts && ! begins)
    {
        // Out of a loop and into it again: only what is near the arrival was met.
        const bool jumps = std::fabs (centre - v.centre) > travel * 1.5 + 1;
        const double a = jumps ? centre - travel : std::min (v.centre, centre), b = jumps ? centre + travel : std::max (v.centre, centre);
        for (float o : parts->onsets) renew |= double (o) > a && double (o) <= b;
    }
    v.centre = centre;
    const auto take = [&] (int c, float* re, float* im)
    {
        for (int i = 0; i < N; ++i) { const int j = c - N / 2 + i; const bool in = j >= 0 && j < length; re[i] = in ? a[j] * window[size_t (i)] : 0; im[i] = in ? b[j] * window[size_t (i)] : 0; }
        transform (re, im);
    };
    float *re = xr.data(), *im = xi.data();
    take (at, re, im);
    // Phases turn as much as they do in the recording during one hop, whatever the hop of the head.
    const bool turns = ! begins && ! renew;
    if (turns) take (at - H, pr.data(), pi.data());

    constexpr int half = N / 2, mask = N - 1;
    for (int k = 0; k <= half; ++k) { const int m = (N - k) & mask; power[size_t (k)] = re[k] * re[k] + im[k] * im[k] + re[m] * re[m] + im[m] * im[m]; }
    const float perBin = float (hz / N), heard = float (step * rate / hz); // Hz of the arrays, times `heard`: Hz at the output
    const bool moves = to.bend != 0 || to.shift != 0;
    const bool formants = std::fabs (to.timbre - 1) > 1e-4f;
    if (formants)
    {
        // The outline of the magnitudes: the strongest within half a harmonic on each side, exact on every peak, then smoothed
        // without leaving that neighbourhood. In blocks, so that its cost does not depend on the note.
        const int r = clamp (int (0.5f * to.root / perBin), 1, half / 4), width = 2 * r + 1, soft = r / 2;
        float *up = outRe.data(), *down = outIm.data();
        for (int k = 0; k <= half; ++k) { const float m = std::sqrt (power[size_t (k)]); up[k] = k % width ? std::max (up[k - 1], m) : m; down[k] = m; }
        for (int k = half - 1; k >= 0; --k) if (k % width != width - 1) down[k] = std::max (down[k], down[k + 1]);
        const auto strongest = [&] (int k)
        {
            const int a = std::max (0, k - r), b = std::min (half, k + r);
            return a / width == b / width ? (a % width == 0 ? up[b] : down[a]) : std::max (down[a], up[b]); // in one block, at an end only
        };
        double sum = 0; int count = 0;
        for (int k = 0; k < soft; ++k) { sum += double (strongest (k)); ++count; }
        for (int k = 0; k <= half; ++k)
        {
            if (k + soft <= half) { sum += double (strongest (k + soft)); ++count; }
            if (k - soft - 1 >= 0) { sum -= double (strongest (k - soft - 1)); --count; }
            body[size_t (k)] = float (std::max (0.0, sum / count));
        }
    }
    const float top = std::min (to.high >= 19900 ? 1e9f : to.high, float (0.45 * rate)), low = to.low <= 21 ? 0.0f : to.low; // at both ends, everything
    float loudest = 0; if (to.gate > 0) for (int k = 1; k < half; ++k) loudest = std::max (loudest, power[size_t (k)]);
    const float least = to.gate > 0 ? loudest * dbToGain (2 * lerp (-90.0f, -3.0f, to.gate)) : 0; // of the power
    Random rnd; rnd.seed (seed);

    // Each peak carries what surrounds it, turned by the same angle: the shape of a partial is kept.
    float *yr = pr.data(), *yi = pi.data();
    float *outRe = this->outRe.data(), *outIm = this->outIm.data();
    std::fill (outRe, outRe + N, 0.0f); std::fill (outIm, outIm + N, 0.0f);
    const auto isPeak = [&] (int k) { const float p = power[size_t (k)]; return p > power[size_t (k - 1)] && p >= power[size_t (k + 1)] && p > power[size_t (std::max (0, k - 2))] && p >= power[size_t (std::min (half, k + 2))]; };
    int from = 0, peak = -1;
    const auto region = [&] (int p, int lo, int hi)
    {
        const float f = float (p) * perBin;
        float shift = 0;                     // bins
        if (moves && f > 0)
        {
            const float h = f / std::max (10.0f, to.root);
            const float bent = h > 1 ? to.root * same::pow (h, 1 + 0.4f * to.bend) : f;
            shift = (bent + to.shift / std::max (1e-6f, heard) - f) / perBin;
        }
        const int by = int (std::floor (shift + 0.5f)), q = p + by;
        if (q < 1 || q >= half) return;
        const float out = (float (p) + shift) * perBin * heard;
        float g = 1;
        if (to.gate > 0) { const float x = power[size_t (p)] / std::max (least, 1e-30f); g *= x >= 1 ? 1.0f : x * x; }
        if (formants) { const float k = std::min (float (half), float (p) / std::max (1e-6f, to.timbre)); const int i = int (k); /* far above what there is: nothing */ const float t = k - float (i), e = i < half ? lerp (body[size_t (i)], body[size_t (i + 1)], t) : 0; g *= std::min (30.0f, e / std::max (1e-9f, body[size_t (p)])); }
        if (g <= 0) return;
        float zr = 1, zi = 0;
        if (turns)
        {
            // What the last frame was, against what the recording was one hop before.
            zr = zi = 0;
            for (int d = -1; d <= 1; ++d)
            {
                const int k = p + d, j = q + d;
                if (k < 0 || k > half || j < 0 || j > half) continue;
                const int km = (N - k) & mask, jm = (N - j) & mask;
                zr += v.re[j] * yr[k] + v.im[j] * yi[k] + v.re[jm] * yr[km] + v.im[jm] * yi[km];
                zi += v.im[j] * yr[k] - v.re[j] * yi[k] - (v.im[jm] * yr[km] - v.re[jm] * yi[km]);
            }
            if (shift != 0) { const float t = float (kPi) * 0.5f * shift, c = std::cos (t), n = std::sin (t), x = zr * c - zi * n; zi = zr * n + zi * c; zr = x; }
            const float m = zr * zr + zi * zi;
            if (m > 1e-24f) { const float n = 1 / std::sqrt (m); zr *= n; zi *= n; } else { zr = 1; zi = 0; }
        }
        if (to.smear > 0) { const float t = rnd.bi() * float (kPi) * to.smear, c = std::cos (t), n = std::sin (t), x = zr * c - zi * n; zi = zr * n + zi * c; zr = x; }
        for (int k = lo; k <= hi; ++k)
        {
            const int j = k + by;
            if (j < 0 || j > half) continue;
            const float fk = out + float (k - p) * perBin * heard, edge = perBin * heard * 2;
            float c = g;
            if (fk < low) c *= std::max (0.0f, 1 - (low - fk) / edge);
            if (fk > top) c *= std::max (0.0f, 1 - (fk - top) / edge);
            if (c <= 0) continue;
            const int km = (N - k) & mask, jm = (N - j) & mask;
            // A turn of the left and of the right alike: the mirrored half turns the other way.
            const float x = re[k], y = im[k], u = re[km], w = im[km];
            outRe[j] += (x * zr - y * zi) * c; outIm[j] += (x * zi + y * zr) * c;
            if (jm != j) { outRe[jm] += (u * zr + w * zi) * c; outIm[jm] += (w * zr - u * zi) * c; }
        }
    };
    // A frame whose phases are those of the recording, that nothing changes: as it is. It is what the first one of most notes is,
    // when several begin together.
    const bool plain = ! turns && ! moves && ! formants && to.gate <= 0 && to.smear <= 0 && low <= 0 && float (half) * perBin * heard <= top;
    if (plain) { std::copy (re, re + N, outRe); std::copy (im, im + N, outIm); }
    for (int k = 1; k < half && ! plain; ++k)
    {
        if (! isPeak (k)) continue;
        if (peak >= 0)
        {
            int cut = peak; for (int j = peak; j <= k; ++j) if (power[size_t (j)] < power[size_t (cut)]) cut = j; // the lowest between both
            region (peak, from, cut - 1); from = cut;
        }
        peak = k;
    }
    if (peak >= 0) region (peak, from, half);
    if (to.smear > 0 && turns)
    {
        // What was there fades slowly. Its phases went on by themselves; only its strength is given back.
        const float keep = 1 - same::pow (1 - to.smear, 0.35f);
        for (int k = 0; k <= half; ++k)
        {
            const int m = (N - k) & mask;
            const float old = v.re[k] * v.re[k] + v.im[k] * v.im[k] + v.re[m] * v.re[m] + v.im[m] * v.im[m], now = outRe[k] * outRe[k] + outIm[k] * outIm[k] + outRe[m] * outRe[m] + outIm[m] * outIm[m];
            const float want = std::max (now, old * keep * keep);
            if (want > now && want > 1e-20f)
            {
                const float t = float (kPi) * 0.5f * float (k), c = std::cos (t), n = std::sin (t), g = keep;
                if (now * 4 > old) { const float q = std::sqrt (want / std::max (now, 1e-20f)); outRe[k] *= q; outIm[k] *= q; if (m != k) { outRe[m] *= q; outIm[m] *= q; } }
                else { outRe[k] = (v.re[k] * c - v.im[k] * n) * g; outIm[k] = (v.re[k] * n + v.im[k] * c) * g; if (m != k) { outRe[m] = (v.re[m] * c + v.im[m] * n) * g; outIm[m] = (v.im[m] * c - v.re[m] * n) * g; } }
            }
        }
    }
    std::copy (outRe, outRe + N, v.re); std::copy (outIm, outIm + N, v.im);

    // Back to a sound, over what is already there.
    transform (outIm, outRe);
    if (! begins)
    {
        const int keep = SpectralLane::room + SpectralLane::margin * 2 - H;
        for (auto* c : v.sound) { std::copy (c + H, c + H + keep, c); std::fill (c + keep, c + keep + H, 0.0f); }
        v.at -= H;
    }
    else for (auto* c : v.sound) std::fill (c, c + SpectralLane::room + SpectralLane::margin * 2, 0.0f);
    const float* w = begins ? first.data() : window.data();
    const float scale = begins ? 1.0f / N : 1.0f / (N * 1.5f);
    float *l = v.sound[0] + SpectralLane::margin, *r = v.sound[1] + SpectralLane::margin;
    for (int i = 0; i < N; ++i) { l[i] += outRe[i] * w[i] * scale; r[i] += outIm[i] * w[i] * scale; }
    if (begins) v.at = H;                        // the next one begins there, at once
    ++v.frames;
}

// What the warps of a voice ask of its spectrum. side: of the unison, -1 to 1.
static void warpSpectrum (SpectralTargets& t, float side) noexcept
{
    for (int w = 0; w < 2; ++w)
    {
        const float a = clamp (t.warp.amount[w] + side * 0.5f * t.warp.spread, 0.0f, 1.0f), both = a * 2 - 1;
        switch (t.warp.mode[w])
        {
            case WarpMode::SpecBend: t.bend += both; break;
            case WarpMode::SpecShift: t.shift += both * std::fabs (both) * 2000; break;
            case WarpMode::SpecSmear: t.smear = std::max (t.smear, a); break;
            case WarpMode::SpecGate: t.gate = std::max (t.gate, a); break;
            default: break;
        }
    }
}

void SpectralOsc::start (float from, bool rising) noexcept
{
    first = clamp (from, 0.0f, 1.0f);
    fresh = true; rises = rising && ! alive; if (! alive) gate = 1; alive = true;
}
void SpectralOsc::rest (SpectralPool* pool) noexcept
{
    if (pool) for (int i = 0; i < count; ++i) pool->lane (mine[i]).used = false;
    if (pool) for (int i = 0; i < count; ++i) if (old[i] >= 0) pool->lane (old[i]).used = false;
    count = voices = held = 0; settling = 0; alive = false; fresh = true;
    for (auto& s : strokes) s = {};
    for (auto& c : state) for (auto& x : c) x = 0;
}

void SpectralOsc::step (const Sample& whole, const Spectrum* parts, const UnisonLayout& u, const SpectralTargets& to, SpectralPool& pool, Random& rnd, int samples) noexcept
{
    if (! alive) return;
    if (! to.on && (gate <= 0 || (fresh && count == 0))) { rest (&pool); return; }
    const Sample& s = parts ? *parts->tone : whole;
    const double perSample = whole.rate() / rate, ahead = to.scan * perSample * samples;
    size = whole.length(); pace = to.scan * perSample; bounds = to.bounds;
    const float k = 1.0f / float (samples);
    const bool begins = fresh, silent = count == 0;
    if (begins && silent && pool.room() == 0) { pool.starve(); return; } // the others make room, within a few milliseconds
    if (begins && silent && ! pool.mayBegin (true)) return; // the whole note waits: at worst as many steps as notes begin together
    if (fresh) { head.begin (size, to.bounds, to.scan, double (first)); if (silent) gate = rises ? 0.0f : 1.0f; fresh = false; }
    dgate = float ((to.on && ! head.ended ? 1 : -1) / (rate * 0.005));

    // The voices of the unison. Each one has its own frames. A note leaves half of what is free to those that come
    // later: with fewer lanes than voices, those at regular distances are kept, louder.
    if (voices != u.voices) { voices = u.voices; held = std::min (voices, std::max (count, std::max (1, pool.room() / 2))); }
    if (pool.mustTrim() && held > 1 && settling <= 0) { held = (held + 1) / 2; settling = rate * 0.004; }
    const double sharing = std::max (double (samples), settling); // the time that levels and pitches take to get there
    settling = std::max (0.0, settling - samples);
    while (count < held)
    {
        const int id = pool.take(); if (id < 0) { held = count; break; }
        old[count] = -1; mine[count++] = id;
        auto& v = pool.lane (id); v.frames = v.late = 0; v.l = v.r = v.m = 0; v.rise = 1; v.drise = 0;
    }
    const auto which = [&] (int i) { return held > 1 ? (i * (voices - 1) + (held - 1) / 2) / (held - 1) : 0; };
    double whole2 = 0, kept2 = 0;
    for (int i = 0; i < voices; ++i) whole2 += double (u.left[i]) * double (u.left[i]) + double (u.right[i]) * double (u.right[i]);
    for (int i = 0; i < held; ++i) { const int j = which (i); kept2 += double (u.left[j]) * double (u.left[j]) + double (u.right[j]) * double (u.right[j]); }
    const bool alone = held == 1 && voices > 1;             // one for all: in the middle, in tune
    const float more = kept2 > 0 ? float (std::sqrt (whole2 / kept2)) : 1;
    const float slow = float (1 / (rate * 0.004)), even = float (std::sqrt (whole2 * 0.5));
    const auto ratio = [&] (int j) { if (semis[j] != u.semis[j]) { semis[j] = u.semis[j]; ratios[j] = same::exp2 (double (semis[j]) / 12); } return ratios[j]; };
    for (int i = 0; i < count; ++i)
    {
        const bool heard = i < held;
        const int j = heard ? which (i) : 0;
        const double speed = clamp (to.speed * perSample * (heard && ! alone ? ratio (j) : 1.0), 0.001, 64.0);
        const float l = ! heard ? 0 : to.left * (alone ? even : u.left[j] * more), r = ! heard ? 0 : to.right * (alone ? even : u.right[j] * more), m = ! heard ? 0 : alone ? even : u.gain[j] * more;
        const auto frame = [&] (SpectralLane& v, double centre, double step, double travel)
        {
            SpectralTargets own = to;
            warpSpectrum (own, heard && ! alone ? u.side[j] : 0);
            pool.frame (v, s, centre, own, step, rate, parts, rnd.next(), travel);
        };
        const auto best = [&] { int level = 0; for (double x = speed; x > 1.0 && level < s.numLevels() - 1; x *= 0.5) ++level; return level; };
        const auto advance = [&] (SpectralLane& v)
        {
            const double step = std::min (8.0, speed / double (1 << v.level));
            if (v.frames == 0) { v.step = step; v.l = l; v.r = r; v.m = m; }
            const float slower = float (1 / sharing);
            v.dstep = (step - v.step) / sharing; v.dl = (l - v.l) * slower; v.dr = (r - v.r) * slower; v.dm = (m - v.m) * slower;
            const double pitch = std::max (step, v.step), way = pace * head.way / (step * double (1 << v.level)); // of the head, for one sample that is heard
            const double travel = std::fabs (way) * H * double (1 << v.level);
            const auto centre = [&] (double off) { auto h = head; h.move (size, to.bounds, way * head.way * off * double (1 << v.level)); return h.at; };
            if (v.frames == 0) frame (v, centre (H), step, travel);
            // The next one opens so slowly that it may wait a little: never all of them in the same step.
            for (int guard = 0; guard < 4 && v.at + pitch * samples > H; ++guard)
            {
                if (v.at < H + 100 && v.late < 12 && pool.quota <= 0) { v.late += pool.turned; break; }
                --pool.quota; v.late = 0;
                frame (v, centre (3 * H - v.at), step, travel);
            }
        };
        auto& v = pool.lane (mine[i]);
        if (v.frames == 0)
        {
            const bool note = i == 0 && begins && silent; // the one that was let in above
            if (! note && ! pool.mayBegin (false)) continue;
            v.level = best();
            if (! note) { v.rise = 0; v.drise = slow; }
        }
        else if (old[i] < 0)
        {
            // The pitch went far from where the lane began: another one takes over, with the detail that suits.
            const double step = speed / double (1 << v.level);
            if ((step > 1.5 || (step < 0.4 && v.level > 0)) && best() != v.level && pool.room() > 0 && pool.mayBegin (false))
            {
                const int id = pool.take();
                auto& n = pool.lane (id);
                n.frames = n.late = 0; n.level = best(); n.rise = 0; n.drise = slow; v.drise = -slow;
                old[i] = mine[i]; mine[i] = id;
            }
        }
        advance (pool.lane (mine[i]));
        if (old[i] >= 0)
        {
            auto& o = pool.lane (old[i]);
            if (o.rise <= 0) { o.used = false; old[i] = -1; } else advance (o);
        }
    }
    while (count > held)
    {
        auto& v = pool.lane (mine[count - 1]);
        if (v.frames > 0 && (v.l != 0 || v.r != 0 || v.m != 0)) break;
        v.used = false; if (old[count - 1] >= 0) pool.lane (old[count - 1]).used = false;
        --count;
    }

    // The strokes play at their own speed, from where the head meets them.
    if (parts)
    {
        const double speed = clamp (to.speed * perSample, 0.001, 64.0);
        const auto next = [&] (double from) { const auto& o = parts->onsets; const auto i = std::upper_bound (o.begin(), o.end(), float (from)); return i == o.end() ? size : double (*i); };
        const double early = 0.002 * whole.rate();
        // A stroke at the very beginning of the recording is not faded in: nothing comes before it.
        const auto jump = [&] (double at2, double due) { strokes[1] = strokes[0]; strokes[1].goal = 0; strokes[0] = { at2, (begins && silent) || (at2 <= 0 && parts->struck) ? 1.0f : 0.0f, 1, due }; };
        double scout = head.at;
        if (begins) jump (head.at, head.at);
        else if (pace != 0)
        {
            // Looked for a little ahead of the head, round the loop if it goes round: each stroke starts just before it is due.
            auto h = head; h.move (size, to.bounds, pace > 0 ? early : -early);
            const double from = h.at, farther = std::fabs (ahead); const int way = h.way;
            h.move (size, to.bounds, ahead);
            scout = h.at;
            const bool forward = pace * h.way > 0, turned = h.way != way, round = ! turned && std::fabs (h.at - from) > farther * 1.5 + 1;
            double la = 0, lb = 0; ReadingHead::loop (size, to.bounds, la, lb);
            // Going back, the beginning of the loop is met just before the jump or the turn: with the stroke that is there, even
            // when it was found a little before.
            const double edge = std::max (0.0, la - early);
            double a = std::min (from, h.at), b = std::max (from, h.at);
            if (round) { a = forward ? h.at - farther : edge; b = forward ? h.at : from; }
            else if (turned) { if (forward) a = edge; else b = lb; }
            bool met = false;
            const auto look = [&] (double c, double d, bool any)
            {
                for (float o : parts->onsets) if (! met && double (o) >= c && double (o) < d && (any || strokes[0].goal <= 0 || std::fabs (strokes[0].at + early - double (o)) > early + farther)) { jump (std::max (0.0, double (o) - early), double (o)); met = true; }
            };
            look (a, b, round);
            if (round && ! forward) look (h.at, lb, true); // and what is at the end of it, after the jump
            if (round && forward && ! met) jump (std::max (0.0, h.at - early), h.at); // what was ringing there rings again
        }
        // It does not go into the next stroke before the head does.
        if (const double n = next (std::max (strokes[0].at - early * 0.5, strokes[0].due)); std::min (std::fabs (strokes[0].at - head.at), std::fabs (strokes[0].at + early - scout)) > early * 2 && strokes[0].at + early * 1.5 > n && strokes[0].at < n) strokes[0].goal = 0;
        hitStep = begins && silent ? speed : hitStep; dhitStep = (speed - hitStep) * double (k); hitLevel = parts->hits->levelFor (speed, 1.4);
        if (begins && silent) hitMono = to.hits;
        dhitMono = (to.hits - hitMono) * k;
        const float g[] { to.left * to.hits, to.right * to.hits };
        for (int c = 0; c < 2; ++c) { if (begins && silent) hitGain[c] = g[c]; dhitGain[c] = (g[c] - hitGain[c]) * k; }
        cut[0] = to.low <= 21 ? 0.0f : 1 - same::exp (-6.2831853f * to.low / float (rate)); cut[1] = to.high >= 19900 ? 1.0f : 1 - same::exp (-6.2831853f * to.high / float (rate));
    }
}

void SpectralOsc::render (const Sample& whole, const Spectrum* parts, SpectralPool& pool, float* left, float* right, float* mono, int n) noexcept
{
    if (! alive || (fresh && count == 0)) return;
    float x[2][kMaxSegment], open[kMaxSegment];
    for (int j = 0; j < n; ++j) { gate = clamp (gate + dgate, 0.0f, 1.0f); open[j] = gate * gate * (3 - 2 * gate); }
    for (int i = 0; i < count * 2; ++i)
    {
        const int id = i < count ? mine[i] : old[i - count];
        if (id < 0 || pool.lane (id).frames == 0) continue;
        auto& v = pool.lane (id);
        readShort (v.sound[0] + SpectralLane::margin, v.sound[1] + SpectralLane::margin, SpectralLane::room, 1, v.at, v.step, v.dstep, nullptr, 0, x[0], x[1], n);
        if (v.drise != 0)
        {
            for (int j = 0; j < n; ++j) { v.rise = clamp (v.rise + v.drise, 0.0f, 1.0f); const float g = v.rise * v.rise * (3 - 2 * v.rise); x[0][j] *= g; x[1][j] *= g; }
            if (v.rise >= 1) v.drise = 0;
        }
        for (int j = 0; j < n; ++j)
        {
            const float t = float (j);
            left[j] += x[0][j] * (v.l + v.dl * t) * open[j]; right[j] += x[1][j] * (v.r + v.dr * t) * open[j];
            if (mono) mono[j] += (x[0][j] + x[1][j]) * 0.5f * (v.m + v.dm * t) * open[j];
        }
        v.at += v.step * n + v.dstep * (0.5 * n * (n - 1)); v.step += v.dstep * n;
        v.l += v.dl * float (n); v.r += v.dr * float (n); v.m += v.dm * float (n);
    }
    if (parts)
    {
        float y[2][kMaxSegment] {};
        bool any = false;
        const float fade = float (1 / (rate * 0.002));
        for (auto& k : strokes)
        {
            if (k.level <= 0 && k.goal <= 0) continue;
            any = true;
            parts->hits->readLevel (hitLevel, k.at, hitStep, dhitStep, nullptr, 0, x[0], x[1], n);
            for (int j = 0; j < n; ++j) { k.level = clamp (k.level + (k.goal > k.level ? fade : -fade) * (k.goal == k.level ? 0.0f : 1.0f), 0.0f, 1.0f); const float g = k.level * k.level * (3 - 2 * k.level); y[0][j] += x[0][j] * g; y[1][j] += x[1][j] * g; }
            k.at = std::min (k.at + hitStep * n, double (whole.length()) + 8);
        }
        const bool filters = cut[0] > 0 || cut[1] < 1;
        for (int c = 0; c < 2 && any; ++c)
        {
            float* out = c ? right : left; auto& z = state[c];
            for (int j = 0; j < n; ++j)
            {
                float v = y[c][j];
                if (filters) // gentle ones: a stroke has no partial to choose from
                {
                    z[0] += (v - z[0]) * cut[0]; v -= z[0]; z[1] += (v - z[1]) * cut[0]; v -= z[1];
                    z[2] += (v - z[2]) * cut[1]; z[3] += (z[2] - z[3]) * cut[1]; v = z[3];
                }
                out[j] += v * (hitGain[c] + dhitGain[c] * float (j)) * open[j];
                if (mono) mono[j] += v * 0.5f * (hitMono + dhitMono * float (j)) * open[j];
            }
        }
        for (int c = 0; c < 2; ++c) hitGain[c] += dhitGain[c] * float (n);
        hitStep += dhitStep * n; hitMono += dhitMono * float (n);
    }
    head.move (size, bounds, pace * n);
    if (gate <= 0 && dgate < 0) rest (&pool);
}
}
