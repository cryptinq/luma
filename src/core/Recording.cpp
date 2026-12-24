#include "core/Recording.h"
#include "core/Fft.h"
#include "core/Stop.h"
#include <cctype>

namespace luma
{
void RecordingOsc::start (float from, float random, Random& rnd, bool rising) noexcept
{
    for (auto& v : lanes) { v.first = clamp (from + random * rnd.uni(), 0.0f, 1.0f); v.left = 0; v.inLoop = false; v.alive = true; v.way = 1; }
    fresh = true; count = 0; rises = rising;
}

// Goes elsewhere: what was heard is left by a crossfade.
void RecordingOsc::leap (const Sample& s, Lane& v, double to, int way, double length) noexcept
{
    v.old = v.at; v.oldWay = v.way; v.left = 1;
    length = std::max (8.0, length);
    v.dleft = float (-1 / length); // over `length` samples of the output
    if (way != v.way && fade > 32)
    {
        // Turning round, the wave goes back against itself. Within a cycle, it leaves from where both agree best.
        const double reach = std::min ({ perCycle, fade * 0.5, 512.0 }), old = v.at, go = v.speed * length / 24;
        double best = -1e30, chosen = to;
        for (int i = 0; i < 32; ++i)
        {
            const double from = to + double (way) * (v.speed >= 0 ? 1 : -1) * reach * i / 32;
            double sum = 0;
            for (int k = 4; k < 20; ++k)
            {
                const int p = clamp (int (old + go * k * v.way), 0, int (size) - 1), q = clamp (int (from + go * k * way), 0, int (size) - 1);
                sum += double (s.channel (0)[p]) * double (s.channel (0)[q]) + double (s.channel (1)[p]) * double (s.channel (1)[q]);
            }
            if (sum > best) { best = sum; chosen = from; }
        }
        to = clamp (chosen, 0.0, size - 1);
    }
    v.at = to; v.way = way;
    // Two alike sounds add up, two unlike ones do not: what both have in common tells how loud their sum is.
    double both = 0, one = 1e-12, two = 1e-12;
    for (int k = 0; k < 64; ++k)
    {
        const double go = v.speed * length * (k + 0.5) / 64;
        const int a = clamp (int (v.old + go * v.oldWay), 0, int (size) - 1), b2 = clamp (int (v.at + go * v.way), 0, int (size) - 1);
        for (int c = 0; c < 2; ++c) { const double x = double (s.channel (c)[a]), y = double (s.channel (c)[b2]); both += x * y; one += x * x; two += y * y; }
    }
    v.alike = float (clamp (both / std::sqrt (one * two), -0.5, 1.0));
}

void RecordingOsc::step (const Sample& s, const UnisonLayout& u, const RecordingTargets& to, int samples) noexcept
{
    const float k = 1.0f / float (samples);
    size = double (s.length());
    a = clamp (double (std::min (to.start, to.end)), 0.0, 1.0) * size; b = clamp (double (std::max (to.start, to.end)), 0.0, 1.0) * size;
    if (b - a < 16) { b = std::min (size, a + 16); a = std::max (0.0, b - 16); } // from the very end too: a loop is never empty
    // The loop stays within what is read. Its ends the wrong way round: it is read backwards.
    la = clamp (double (std::min (to.loopStart, to.loopEnd)), 0.0, 1.0) * size; lb = clamp (double (std::max (to.loopStart, to.loopEnd)), 0.0, 1.0) * size;
    la = clamp (la, a, b); lb = clamp (lb, a, b);
    const double least = std::max (8.0, s.rate() / 4000);
    if (lb - la < least) { lb = std::min (b, la + least); la = std::max (a, lb - least); }
    mode = to.mode;
    if (mode == ReadMode::Forward && to.loopEnd < to.loopStart) mode = ReadMode::Backward;
    if (mode == ReadMode::Tail) { la = std::max (a, a + (b - a) * 0.5); lb = b; } // the second half, there and back
    fade = clamp (double (to.fade), 0.0, 1.0) * (lb - la) * 0.5;
    perCycle = s.rate() / double (std::max (1.0f, to.frequency)) * std::fabs (to.speed); // what a cycle of the note covers
    leave = to.leave && mode != ReadMode::OneShot && mode != ReadMode::Tail;

    const int want = u.voices;
    const double fadeLength = rate * 0.005;
    if (fresh) { count = wanted = to.on ? want : 0; glideAt = fadeLength; gate = rises ? 0.0f : 1.0f; }
    else if (glideAt >= fadeLength) count = wanted;
    const int before = fresh ? 0 : count;
    dgate = float ((to.on ? 1 : -1) / (rate * 0.005));
    if (! fresh && ! to.on && gate <= 0) { rest(); return; }
    if (want != wanted && ! fresh)
    {
        for (int i = 0; i < kMaxUnison; ++i) { auto& v = lanes[i]; v.fromL = i < count ? v.gl : 0; v.fromR = i < count ? v.gr : 0; v.fromM = i < count ? v.gm : 0; }
        count = std::max (count, want); wanted = want; glideAt = 0;
    }
    const float x01 = glideAt >= fadeLength ? 1.0f : float (std::min (1.0, (glideAt + samples) / fadeLength)), blend = x01 * x01 * (3 - 2 * x01);
    for (int i = 0; i < count; ++i)
    {
        auto& v = lanes[i];
        const bool born = fresh || i >= before;
        const float gl = i < want ? u.left[i] : 0, gr = i < want ? u.right[i] : 0, gm = i < want ? u.gain[i] : 0;
        if (i < want) v.side = u.side[i];
        v.gl = blend >= 1 ? gl : lerp (v.fromL, gl, blend); v.gr = blend >= 1 ? gr : lerp (v.fromR, gr, blend); v.gm = blend >= 1 ? gm : lerp (v.fromM, gm, blend);
        const double semis = double (i < want ? u.semis[i] : 0), speed = clamp (to.speed * (semis == 0 ? 1.0 : same::exp2 (semis / 12)) * s.rate() / rate, -256.0, 256.0);
        if (born)
        {
            const bool back = to.speed < 0;
            v.at = back ? b - double (v.first) * (b - a) - 1 : a + double (v.first) * (b - a); // backwards, it begins at the end
            v.speed = speed; v.left = 0; v.inLoop = false; v.alive = true; v.way = 1;
        }
        v.dspeed = (speed - v.speed) * double (k);
        const float l = to.left * v.gl, r = to.right * v.gr;
        if (born) { v.l = fresh ? l : 0; v.r = fresh ? r : 0; v.m = fresh ? v.gm : 0; }
        v.dl = (l - v.l) * k; v.dr = (r - v.r) * k; v.dm = (v.gm - v.m) * k;
        int best = 0;
        for (double x = std::max (std::fabs (v.speed), std::fabs (speed)); x > fastest && best < s.numLevels() - 1; x *= 0.5) ++best;
        v.was = born ? best : std::min (v.level, s.numLevels() - 1); v.level = best;
        v.mix = v.was == v.level ? 1.0f : 0.0f; v.dmix = v.was == v.level ? 0.0f : k;
        v.warp.step (to.warp, to.frequency, v.side, samples, born);
    }
    fresh = false;
}

// What happens at the end of the loop, or of the recording.
void RecordingOsc::turn (const Sample& s, Lane& v) noexcept
{
    const bool forward = v.speed * v.way >= 0;
    if (mode == ReadMode::OneShot || leave)
    {
        if (v.way < 0) // out of a loop on its way back: it turns once more at the edge, then goes on to the end
        {
            const double edge = forward ? lb : la;
            if (forward ? v.at >= edge : v.at <= edge) { v.at = clamp (2 * edge - v.at, 0.0, size - 1); v.way = 1; }
            return;
        }
        if ((forward ? v.at >= b : v.at < a) && v.left <= 0) v.alive = false;
        return;
    }
    if (! v.inLoop) { v.inLoop = forward ? v.at >= la : v.at <= lb; if (! v.inLoop) return; }
    if (v.left > 0) return;                      // the last leap is not over
    const double pace = std::max (1e-6, std::fabs (v.speed)), soft = 0.002 * rate; // what is not crossed over for long still does not click
    const double cross = std::max (fade, std::min (soft * pace, (lb - la) * 0.25)), length = std::max (8.0, cross / pace);
    const double room = size - 1;
    if (mode == ReadMode::PingPong || mode == ReadMode::Tail || (mode == ReadMode::Backward && forward))
    {
        // It turns round. With a fade, a second reading leaves from the end before the first one gets there.
        const double edge = forward ? lb : la, sign = forward ? 1 : -1;
        if (fade <= soft * pace)
        {
            if ((v.at - edge) * sign < 0) return;
            if ((v.at - edge) * sign > lb - la) leap (s, v, edge - sign, -v.way, length); // the loop moved away
            else { v.at = clamp (2 * edge - v.at, 0.0, room); v.way = -v.way; }           // the same sample on both sides: nothing jumps
        }
        else if (const double over = (v.at - (edge - sign * fade)) * sign; over >= 0) leap (s, v, edge - sign * std::min (over, lb - la), -v.way, length);
        return;
    }
    // From one end to the other. What surrounds the loop is heard during the fade; where there is nothing, the loop itself.
    if (forward)
    {
        const double given = std::min (cross, la);
        if (v.at >= lb - cross) leap (s, v, la - given + std::fmod (std::max (0.0, v.at - (lb - cross)), lb - la), v.way, length);
    }
    else
    {
        const double given = std::min (cross, room - lb);
        if (v.at <= la + cross) leap (s, v, lb + given - std::fmod (std::max (0.0, la + cross - v.at), lb - la), v.way, length);
    }
}

void RecordingOsc::render (const Sample& s, float* left, float* right, float* mono, int n, const PostWarp::Mods& mod) noexcept
{
    float x[2][kMaxSegment], faster[kMaxSegment], ahead[kMaxSegment];
    const float gate0 = gate;
    const bool ends = mode == ReadMode::OneShot || leave;
    const double ending = 1 / (rate * 0.0015);
    for (int i = 0; i < count; ++i)
    {
        auto& v = lanes[i];
        const bool warps = v.warp.any(), moves = warps && v.warp.moves();
        bool self = false;
        if (warps) for (int w = 0; w < 2; ++w) self |= WarpMode::source (v.warp.warpMode (w)) >= 0 && ! mod[size_t (w)];
        for (int from = 0; from < n;)
        {
            const int len = self ? 1 : n - from; // its own last sample is needed for the next one
            const PostWarp::Mods m { mod[0] ? mod[0] + from : nullptr, mod[1] ? mod[1] + from : nullptr };
            float *l = x[0] + from, *r = x[1] + from;
            if (moves) v.warp.before (faster, ahead, len, m);
            for (int j = 0; j < len; ++j)
            {
                float y[2] {}, close = 1;
                if (v.alive)
                {
                    if (ends && v.way > 0) // what is cut in the middle of the sound still does not click
                    {
                        const double left2 = (v.speed * v.way >= 0 ? b - v.at : v.at - a) / std::max (1e-6, std::fabs (v.speed)) * ending;
                        if (left2 < 1) { const float t = float (std::max (0.0, left2)); close = t * t * (3 - 2 * t); }
                    }
                    const double off = moves ? double (ahead[j]) * perCycle : 0;
                    const auto both = [&] (double at, float g)
                    {
                        if (g == 0) return;
                        if (v.mix < 1) s.read (v.was, at, g * (1 - v.mix), y);
                        if (v.mix > 0) s.read (v.level, at, g * v.mix, y);
                    };
                    if (v.left > 0)
                    {
                        const float t = v.left, e = t * t * (3 - 2 * t), f = 1 - e, q = 1 / std::sqrt (e * e + f * f + 2 * v.alike * e * f); // the same loudness all along
                        both (v.at + off, f * q); both (v.old + off, e * q);
                    }
                    else both (v.at + off, 1);
                    v.mix = std::min (1.0f, v.mix + v.dmix);
                    const double go = v.speed * (moves ? double (faster[j]) : 1.0);
                    v.at += go * v.way;
                    if (v.left > 0) { v.old += go * v.oldWay; v.left = std::max (0.0f, v.left + v.dleft); }
                    v.at = clamp (v.at, -64.0, size + 64);
                    turn (s, v);
                }
                v.speed += v.dspeed;
                l[j] = y[0] * close; r[j] = y[1] * close;
            }
            if (warps) v.warp.after (l, r, len, m);
            from += len;
        }
        float g = gate0;
        for (int j = 0; j < n; ++j)
        {
            g = clamp (g + dgate, 0.0f, 1.0f);
            const float q = g * g * (3 - 2 * g);
            left[j] += x[0][j] * q * v.l; right[j] += x[1][j] * q * v.r;
            if (mono) mono[j] += (x[0][j] + x[1][j]) * 0.5f * q * v.m;
            v.l += v.dl; v.r += v.dr; v.m += v.dm;
        }
    }
    gate = clamp (gate + dgate * float (n), 0.0f, 1.0f);
    glideAt += n;
    bool alive = false;
    for (int i = 0; i < count; ++i) alive |= lanes[i].alive;
    if (! alive || (gate <= 0 && dgate < 0)) rest();
}

// --- The head
static void limits (double size, const ReadingHead::Bounds& to, double& a, double& b, double& la, double& lb, int& mode) noexcept
{
    a = double (clamp (std::min (to.start, to.end), 0.0f, 1.0f)) * size; b = double (clamp (std::max (to.start, to.end), 0.0f, 1.0f)) * size;
    la = clamp (double (std::min (to.loopStart, to.loopEnd)) * size, a, b); lb = clamp (double (std::max (to.loopStart, to.loopEnd)) * size, a, b);
    mode = to.mode;
    if (mode == ReadMode::Forward && to.loopEnd < to.loopStart) mode = ReadMode::Backward;
    if (mode == ReadMode::Tail) { la = (a + b) * 0.5; lb = b; }
}
void ReadingHead::begin (double size, const Bounds& to, double by, double share) noexcept
{
    double a, b, la, lb; int mode;
    limits (size, to, a, b, la, lb, mode);
    at = by < 0 ? b - share * (b - a) : a + share * (b - a);
    way = 1; inLoop = ended = false;
}
double ReadingHead::inside (double size, const Bounds& to, double where, double span) const noexcept
{
    double a, b, la, lb; int mode;
    limits (size, to, a, b, la, lb, mode);
    if (mode == ReadMode::OneShot || (to.leave && mode != ReadMode::Tail)) return clamp (where, a, std::max (at, std::max (a, b - span)));
    const double wide = std::max (1.0, lb - la), lo = inLoop ? la : std::min (a, la);
    if (where >= lo && where < lb) return where;
    if (! inLoop && where < lo) return lo;    // before the beginning there is nothing: the loop has not been met yet
    const double r = std::fmod (where - la, wide);
    return la + (r < 0 ? r + wide : r);
}
bool ReadingHead::loop (double size, const Bounds& to, double& la, double& lb) noexcept
{
    double a, b; int mode;
    limits (size, to, a, b, la, lb, mode);
    return mode == ReadMode::Forward && ! to.leave && lb - la > 1;
}
void ReadingHead::move (double size, const Bounds& to, double by) noexcept
{
    double a, b, la, lb; int mode;
    limits (size, to, a, b, la, lb, mode);
    at += by * way;
    const bool forward = by * way >= 0;
    const double wide = std::max (1.0, lb - la);
    if (to.leave && way < 0 && mode != ReadMode::Tail) // on its way back: it turns once more, then goes on to the end
    {
        ended = false;
        if (forward ? at >= lb : at <= la) { at = clamp (forward ? 2 * lb - at : 2 * la - at, a, b); way = 1; }
        return;
    }
    if (mode == ReadMode::OneShot || (to.leave && mode != ReadMode::Tail)) { ended = by != 0 && (forward ? at >= b : at <= a); at = clamp (at, a, b); return; }
    ended = false;
    if (! inLoop) { inLoop = forward ? at >= la : at <= lb; if (! inLoop) return; }
    if (at >= la && at <= lb) return;
    const bool above = at > lb;
    if (mode == ReadMode::Forward) { at = above ? la + std::fmod (at - la, wide) : lb - std::fmod (lb - at, wide); return; }
    if (mode == ReadMode::Backward && ! above) { at = lb - std::fmod (la - at, wide); return; } // always from the end to the beginning
    at = above ? lb - std::fmod (at - lb, wide) : la + std::fmod (la - at, wide);
    way = by >= 0 ? (above ? -1 : 1) : (above ? 1 : -1);
}

// --- Tools
namespace recording
{
static std::vector<float> middle (const Sample& s) { std::vector<float> x (size_t (s.length())); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (s.channel (0)[i] + s.channel (1)[i]); return x; }

float nearestZero (const Sample& s, float at, double within)
{
    const int n = s.length(), i0 = clamp (int (at * float (n)), 0, n), farther = int (within * s.rate());
    int best = i0; double least = 1e9;
    for (int d = -farther; d <= farther; ++d)
    {
        const int i = i0 + d;
        if (i < 1 || i >= n) continue;
        double jump = 0; bool crosses = false;
        for (int c = 0; c < 2; ++c) { const float p = s.channel (c)[i - 1], q = s.channel (c)[i]; crosses |= (p <= 0) != (q <= 0); jump += double (std::fabs (q)); }
        // The nearest first; among those, the quietest.
        const double cost = (crosses ? 0 : 1) + jump + 0.2 * std::fabs (double (d)) / std::max (1, farther);
        if (cost < least) { least = cost; best = i; }
    }
    return float (double (best) / n);
}

Loop findLoop (const Sample& s, float from, float to)
{
    const auto x = middle (s);
    const int n = int (x.size()), a = clamp (int (from * float (n)), 0, n), b = clamp (int (to * float (n)), 0, n), window = int (s.rate() * 0.02);
    if (b - a < window * 4) return { from, to };
    // Candidates cross zero upwards. Two places suit each other when what surrounds them is alike.
    std::vector<int> ups;
    for (int i = std::max (a + window, window); i < std::min (b, n - window); ++i) if (x[size_t (i - 1)] < 0 && x[size_t (i)] >= 0) ups.push_back (i);
    if (ups.size() < 2) return { from, to };
    const auto thin = [&] (int lo, int hi) { std::vector<int> v; for (int i : ups) if (i >= lo && i < hi) v.push_back (i); const size_t most = 160; if (v.size() <= most) return v; std::vector<int> w; for (size_t k = 0; k < most; ++k) w.push_back (v[k * v.size() / most]); return w; };
    const int third = (b - a) / 3;
    auto starts = thin (a + (b - a) / 6, a + third * 2), ends = thin (a + third, b);
    double best = 1e30; Loop found { from, to };
    for (int p : starts)
        for (int q : ends)
        {
            if (q - p < std::max (window, (b - a) / 6)) continue;
            double off = 0, power = 1e-9;
            for (int k = -window; k < window; k += 4) { const double u = double (x[size_t (p + k)]), v = double (x[size_t (q + k)]); off += (u - v) * (u - v); power += u * u + v * v; }
            const double cost = off / power - 0.05 * double (q - p) / (b - a); // a longer loop is less heard
            if (cost < best) { best = cost; found = { float (double (p) / n), float (double (q) / n) }; }
        }
    return found;
}

std::vector<float> grid (const Sample&, int parts) { std::vector<float> v; for (int i = 0; i < std::max (1, parts); ++i) v.push_back (float (i) / float (std::max (1, parts))); return v; }

std::vector<float> slices (const Sample& s, float threshold) { return slices (s, attacks (s), threshold); }
Attacks attacks (const Sample& s)
{
    // Energy that appears, band by band, from one frame to the next.
    const auto x = middle (s);
    const int n = int (x.size()), hop = std::max (16, int (s.rate() * 0.004));
    constexpr int size = 1024;
    std::vector<double> rise;
    if (n < size * 2) return { hop, rise };
    const Fft f { size_t (size) };
    std::vector<Fft::C> w (static_cast<size_t> (size));
    std::vector<double> last (size / 2, 0.0);
    for (int at = -size / 2; at < n && ! stopAsked(); at += hop)
    {
        for (int i = 0; i < size; ++i) { const int k = at + i; w[size_t (i)] = k >= 0 && k < n ? double (x[size_t (k)]) * (0.5 - 0.5 * std::cos (2 * kPi * i / size)) : 0.0; }
        f.forward (w.data());
        double sum = 0;
        for (int k = 1; k < size / 2; ++k) { const double e = std::log1p (40 * std::abs (w[size_t (k)]) / size * 4); sum += std::max (0.0, e - last[size_t (k)]); last[size_t (k)] = e; }
        rise.push_back (sum);
    }
    return { hop, std::move (rise) };
}
std::vector<float> slices (const Sample& s, const Attacks& found, float threshold)
{
    const auto& rise = found.rise;
    const int n = s.length(), hop = found.hop;
    const auto x = [&] (int k) { return std::fabs (double (s.channel (0)[k]) + double (s.channel (1)[k])); };
    std::vector<float> places { 0 };
    if (rise.empty()) return places;
    const double top = *std::max_element (rise.begin(), rise.end());
    if (top <= 1e-9) return places;
    const int apart = std::max (1, int (0.03 * s.rate() / hop));
    for (int i = 1; i + 1 < int (rise.size()) && places.size() < 128; ++i)
    {
        double around = 0; int c = 0;
        for (int k = std::max (0, i - 12); k <= std::min (int (rise.size()) - 1, i + 6); ++k) { around += rise[size_t (k)]; ++c; }
        const double v = rise[size_t (i)];
        if (v < rise[size_t (i - 1)] || v < rise[size_t (i + 1)] || v < around / c * 1.6 || v < top * (0.02 + 0.98 * double (threshold))) continue;
        // The attack itself: where the sound begins to grow, just before.
        const int nearby = std::max (0, (i * hop) - hop), from = std::max (0, nearby - int (0.008 * s.rate())), to = std::min (n - 1, nearby + int (0.012 * s.rate()));
        double loud = 0; for (int k = from; k < to; ++k) loud = std::max (loud, x (k));
        int begin = nearby;
        for (int k = from; k < to; ++k) if (x (k) > loud * 0.12) { begin = k; break; }
        const float place = nearestZero (s, float (double (begin) / n), 0.001);
        if (double (place - places.back()) * n > double (apart * hop)) places.push_back (place);
    }
    return places;
}

double pitchOf (const Sample& s)
{
    const auto x = middle (s);
    size_t size = 1; while (size < x.size() && size < 65536) size *= 2;
    if (x.size() < 2048) return 0;
    // In its middle, where an instrument holds its note. Autocorrelation, by way of the spectrum.
    const size_t used = std::min (x.size(), size / 2), at = (x.size() - used) / 3;
    const Fft f { size };
    std::vector<Fft::C> w (size);
    for (size_t i = 0; i < used; ++i) w[i] = double (x[at + i]) * (0.5 - 0.5 * std::cos (2 * kPi * double (i) / double (used)));
    f.forward (w.data());
    for (auto& c : w) c = std::norm (c);
    f.inverse (w.data());
    const auto r = [&] (size_t k) { return w[k].real() / std::max (1e-12, w[0].real()); };
    const size_t shortest = std::max (size_t (1), size_t (s.rate() / 2000)), longest = std::min (used / 2, size_t (s.rate() / 25));
    double top = 0;
    for (size_t k = shortest; k < longest; ++k) if (r (k) > r (k - 1) && r (k) >= r (k + 1)) top = std::max (top, r (k));
    if (top < 0.35) return 0;
    for (size_t k = shortest; k < longest; ++k)
        if (r (k) > r (k - 1) && r (k) >= r (k + 1) && r (k) > top * 0.9) { const double p = r (k - 1), q = r (k), t = r (k + 1), d = p - 2 * q + t; return s.rate() / (double (k) + (std::fabs (d) > 1e-12 ? 0.5 * (p - t) / d : 0)); }
    return 0;
}

template <class F> static std::shared_ptr<const Sample> remade (const Sample& s, int from, int to, F&& f)
{
    std::vector<float> c[2];
    for (int e = 0; e < 2; ++e) for (int i = from; i < to; ++i) c[e].push_back (std::round (clamp (f (e, i), -1.0f, 1.0f) * 8388607.0f) / 8388608.0f);
    return Sample::create (s.name(), s.rate(), std::move (c[0]), std::move (c[1]));
}
std::shared_ptr<const Sample> cut (const Sample& s, float from, float to) { const int n = s.length(), a = clamp (int (std::min (from, to) * float (n)), 0, n - 1), b = clamp (int (std::max (from, to) * float (n)), a + 1, n); return remade (s, a, b, [&] (int c, int i) { return s.channel (c)[i]; }); }
std::shared_ptr<const Sample> reverse (const Sample& s) { return remade (s, 0, s.length(), [&] (int c, int i) { return s.channel (c)[s.length() - 1 - i]; }); }
std::shared_ptr<const Sample> normalise (const Sample& s)
{
    float top = 1e-6f;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < s.length(); ++i) top = std::max (top, std::fabs (s.channel (c)[i]));
    return remade (s, 0, s.length(), [&] (int c, int i) { return s.channel (c)[i] / top; });
}
std::shared_ptr<const Sample> fadeEdges (const Sample& s, double seconds)
{
    const int n = s.length(), k = std::min (n / 2, int (seconds * s.rate()));
    return remade (s, 0, n, [&] (int c, int i) { const int d = std::min (i, n - 1 - i); float g = 1; if (d < k) { g = float (d) / float (k); g = g * g * (3 - 2 * g); } return s.channel (c)[i] * g; });
}
int noteInName (const std::string& name)
{
    const auto at = name.find_last_of (" _");
    if (at == std::string::npos || at + 2 > name.size()) return -1;
    const auto t = name.substr (at + 1);
    static constexpr int semis[] = { 9, 11, 0, 2, 4, 5, 7 };
    const char l = char (std::toupper (static_cast<unsigned char> (t[0])));
    if (l < 'A' || l > 'G') return -1;
    size_t i = 1; int key = semis[l - 'A'];
    if (i < t.size() && (t[i] == '#' || t[i] == 'b')) key += t[i++] == '#' ? 1 : -1;
    const bool minus = i < t.size() && t[i] == '-';
    if (minus) ++i;
    if (i + 1 != t.size() || ! std::isdigit (static_cast<unsigned char> (t[i]))) return -1;
    key += 12 * ((minus ? -1 : 1) * (t[i] - '0') + 2); // C3 is 60, as everywhere in the instrument
    return key >= 0 && key < 128 ? key : -1;
}
}
}
