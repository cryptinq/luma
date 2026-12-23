#include "core/Granular.h"
#include <array>

namespace luma
{
static std::array<std::array<GrainWindow, GrainWindow::amounts>, GrainWindow::Count>& windows()
{
    static std::array<std::array<GrainWindow, GrainWindow::amounts>, GrainWindow::Count> all = []
    {
        std::array<std::array<GrainWindow, GrainWindow::amounts>, GrainWindow::Count> w;
        for (int s = 0; s < GrainWindow::Count; ++s)
            for (int a = 0; a < GrainWindow::amounts; ++a)
            {
                auto& t = w[size_t (s)][size_t (a)];
                const double power = same::exp2 ((0.5 - double (a) / (GrainWindow::amounts - 1)) * 6);
                double sum = 0, squares = 0;
                for (int i = 0; i <= GrainWindow::points; ++i)
                {
                    const double x = double (i) / GrainWindow::points, u = 2 * x - 1;
                    double y = 0;
                    switch (s)
                    {
                        case GrainWindow::Hann: y = 0.5 - 0.5 * std::cos (2 * kPi * x); break;
                        case GrainWindow::Welch: y = 1 - u * u; break;
                        case GrainWindow::Gauss: y = (same::exp (-4.5 * u * u) - same::exp (-4.5)) / (1 - same::exp (-4.5)); break;
                        case GrainWindow::Blackman: y = 0.35875 - 0.48829 * std::cos (2 * kPi * x) + 0.14128 * std::cos (4 * kPi * x) - 0.01168 * std::cos (6 * kPi * x); break;
                        case GrainWindow::Triangle: y = 1 - std::fabs (u); break;
                        case GrainWindow::Trapezoid: y = std::min (1.0, 4 * (1 - std::fabs (u))); break;
                        case GrainWindow::Fall: y = same::exp (-5 * x) * std::min (1.0, x * 50); break;
                        default: y = same::exp (-5 * (1 - x)) * std::min (1.0, (1 - x) * 50); break;
                    }
                    y = same::pow (clamp (y, 0.0, 1.0), power);
                    if (i == 0 || i == GrainWindow::points) y = 0; // even a nearly square one enters over 1/256 of its length
                    t.y[i + 1] = float (y); sum += y; squares += y * y;
                }
                t.y[0] = t.y[2]; t.y[GrainWindow::points + 2] = t.y[GrainWindow::points];
                t.mean = float (sum / GrainWindow::points); t.power = float (squares / GrainWindow::points);
            }
        return w;
    }();
    return all;
}
const GrainWindow& GrainWindow::of (int shape, float amount) noexcept { return windows()[size_t (clamp (shape, 0, int (Count) - 1))][size_t (clamp (int (amount * (amounts - 1) + 0.5f), 0, amounts - 1))]; }
void GrainWindow::prepare() { windows(); }

void GrainOsc::start (float from, float random, Random& rnd, bool rising) noexcept
{
    first = clamp (from, 0.0f, 1.0f);
    for (auto& s : spread) s = random * rnd.uni();
    again = alive && count > 0;
    alive = fresh = true; rises = rising; patience = 0;
}

void GrainOsc::rest (GrainPool* pool) noexcept
{
    if (pool) { for (int i = 0; i < count; ++i) pool->give (mine[i]); pool->ask (asking, 0); }
    count = 0; alive = again = false; fresh = true; voices = 0; shut = false;
}

void GrainOsc::step (const Sample& s, const UnisonLayout& u, const GrainTargets& to, GrainPool& pool, Random& rnd, int samples) noexcept
{
    if (! alive) return;
    if (! to.on && (gate <= 0 || (fresh && count == 0))) { rest (&pool); return; }
    const bool begins = fresh && ! again;
    const float k = 1.0f / float (samples);
    const double perSample = s.rate() / rate;
    size = s.length(); pace = to.scan * perSample; bounds = to.bounds;
    if (begins) { gate = 0; modes[0] = PostWarp::fits (to.warp.mode[0]) ? to.warp.mode[0] : 0; modes[1] = PostWarp::fits (to.warp.mode[1]) ? to.warp.mode[1] : 0; }
    // Another warp: silence first, then every grain takes it.
    const bool other = to.warp.mode[0] != modes[0] || to.warp.mode[1] != modes[1];
    bool changed = false;
    if (other && (PostWarp::fits (to.warp.mode[0]) ? to.warp.mode[0] : 0) == modes[0] && (PostWarp::fits (to.warp.mode[1]) ? to.warp.mode[1] : 0) == modes[1]) shut = false;
    else if (other && gate <= 0) { for (int i = 0; i < 2; ++i) modes[i] = PostWarp::fits (to.warp.mode[i]) ? to.warp.mode[i] : 0; changed = true; shut = false; }
    else shut = other;
    dgate = float ((to.on && ! shut && ! again ? 1 : -1) / (rate * (rises || shut || again || ! to.on ? 0.004 : 0.0015)));
    WarpSettings warp = to.warp;
    warp.mode[0] = modes[0]; warp.mode[1] = modes[1];

    const double length = clamp (double (to.length), 0.001, 2.0) * rate, wished = clamp (double (to.density), 1.0, double (GrainPool::most));
    // The oscillator holds so many grains for all its notes: each one, and each voice of its unison, gets its part.
    const double wide = double (to.randomLength) * 2 * 0.6931, longer = wide > 0.01 ? std::sinh (wide) / wide : 1.0; // what lengths drawn at random add
    pool.ask (asking, std::min (wished, length / 4) * longer * std::max (1, u.voices));
    const double part = pool.share(), density = wished * part, period = std::max (4.0, length / density);
    const int budget = std::max (1, int (asking * part));
    if (begins && pool.room() < budget && patience < int (rate * 0.006 / samples)) { ++patience; pool.wait(); return; }
    crowd = begins ? part : crowd + (part - crowd) * std::min (1.0, samples / (rate * 0.002));
    const auto& window = GrainWindow::of (to.window, to.amount);
    double la = 0, lb = 0;
    const bool turns = ReadingHead::loop (size, to.bounds, la, lb); // forwards even before the head is in the loop: a grain may be ahead of it
    const bool loops = to.bounds.mode != ReadMode::OneShot && (! to.bounds.leave || to.bounds.mode == ReadMode::Tail);
    const double start = double (std::min (to.bounds.start, to.bounds.end)) * size, last = double (std::max (to.bounds.start, to.bounds.end)) * size;
    // Near the end, those that would go too far begin further back (see below), the more so as the head comes closer: they go the other way.
    const int way = begins ? 1 : head.way;
    const double heading = begins ? (to.scan < 0 ? last - double (first) * (last - start) : start + double (first) * (last - start)) : head.at;
    const bool back = ! turns && (loops || pace * way <= 0) && heading + double (to.position) * size + length * std::fabs (to.speed) * perSample > last;
    // Grains that all read the same thing add up as one sound, others as so many sounds.
    const double apart = std::fabs (to.speed - to.scan * (back ? -way : way)) * (length / (wished * crowd)) / rate + double (to.randomPosition) + double (to.randomPitch) * 0.01 + double (std::min (to.backwards, 1 - std::min (1.0f, to.backwards)) > 0 ? 1 : 0) * 0.01 + (to.backwards > 0 ? 0.01 : 0);
    const double same = 1 / (1 + (apart / 0.001) * (apart / 0.001));
    // As the grains of before go, one after the other, when the head turns: the share of those that go together, then what it is worth.
    together = begins ? std::sqrt (same) : together + clamp (std::sqrt (same) - together, -samples / length, samples / length);
    const double alike = together * together;
    const double n = std::min (wished * crowd, length / 4), one = std::max (1.0, n * double (window.mean)), many = std::max (1.0, n * double (window.power));
    const float loud = float (1 / std::sqrt (alike * one * one + (1 - alike) * many));

    const int want = to.on ? u.voices : voices;
    for (int i = 0; i < kMaxUnison; ++i)
    {
        const bool heard = i < u.voices;
        const float l = heard ? u.left[i] * to.left * loud : 0, r = heard ? u.right[i] * to.right * loud : 0, m = heard ? u.gain[i] * loud : 0;
        const float speed = float (clamp (to.speed * perSample * (heard && u.semis[i] != 0 ? same::exp2 (double (u.semis[i]) / 12) : 1.0), -256.0, 256.0));
        if (begins || i >= voices) { gl[i] = begins ? l : 0; gr[i] = begins ? r : 0; gm[i] = begins ? m : 0; speeds[i] = speed; }
        dl[i] = (l - gl[i]) * k; dr[i] = (r - gr[i]) * k; dm[i] = (m - gm[i]) * k; dspeeds[i] = (speed - speeds[i]) * k;
    }
    perCycle = s.rate() / double (std::max (1.0f, to.frequency));
    stepped = 0; stepLong = samples;
    // Those that are heard already.
    const float leaves = float (-1 / (rate * 0.003));
    if (pool.mustTrim() && ! begins)
    {
        int stay = 0;
        for (int i = 0; i < count; ++i) if (auto& g = pool.grains[mine[i]]; g.dfade >= 0 && ++stay > budget) g.dfade = leaves;
    }
    const double before = rate * 0.002;
    for (int i = 0, all = count; i < all; ++i)
    {
        auto& g = pool.grains[mine[i]];
        const double v = double (speeds[g.lane]) * g.ratio * g.way, reach = std::fabs (v) * (before + samples);
        g.was = g.level; g.level = s.levelFor (v, fastest);
        // A grain that comes to the end of the loop goes on from its beginning, as the head does.
        if (turns && g.wait == 0 && g.dfade >= 0 && lb - la > reach * 2 && (v > 0 ? g.at < lb && g.at + reach >= lb : head.inLoop && g.at >= la && g.at - reach < la))
            if (const int id = pool.take(); id >= 0)
            {
                auto& next = pool.grains[id];
                next = g; next.at += v > 0 ? la - lb : lb - la; next.fade = 0; next.dfade = float (1 / before); g.dfade = float (-1 / before);
                mine[count++] = uint16_t (id);
            }
    }
    for (int i = 0; i < count; ++i)
    {
        auto& g = pool.grains[mine[i]];
        if (! modes[0] && ! modes[1] && ! changed) break;
        auto w = warp; for (auto& a : w.amount) a = clamp (a + g.bias * to.randomWarp, 0.0f, 1.0f);
        g.warp.step (w, to.frequency, g.lane < u.voices ? u.side[g.lane] : 0, samples, changed);
    }
    if (begins) head.begin (size, to.bounds, to.scan, double (first));
    const auto born = [&] (int lane, double when, double done) // done: how much of it has already gone, 0 to 1
    {
        const int id = pool.take();
        // The same draws whether there is room or not: a full pool does not change the grains that follow.
        const float place = rnd.bi(), len = rnd.bi(), side = rnd.bi(), pitch = rnd.bi(), pan = rnd.bi(), bias = rnd.bi();
        if (id < 0) return;
        auto& g = pool.grains[id];
        const double mineLong = std::max (rate * 0.001, length * same::exp2 (double (len * to.randomLength) * 2)), ago = done * length;
        g.ratio = same::exp2 (double (pitch * to.randomPitch) / 12);
        g.way = (side + 1) * 0.5f < to.backwards ? -1 : 1;
        const double speed = double (speeds[lane]) * g.ratio;
        const double away = (double (to.position) + double (spread[lane]) * std::fabs (double (to.bounds.end - to.bounds.start))) * size + double (place * to.randomPosition) * s.rate();
        g.at = (away == 0 ? head.at : head.inside (size, to.bounds, head.at + away, mineLong * std::fabs (speed))) + pace * head.way * (when - ago);
        // At the end of what is read, when the head does not go on from the other side of a loop: a grain would read the silence
        // that follows. It comes back from the end by what it would have gone too far.
        if (! turns && (loops || pace * head.way <= 0)) if (const double over = g.at + mineLong * std::fabs (speed) - last; over > 0) g.at = std::max (std::min (start, g.at), g.at - 2 * over);
        if (g.way < 0) g.at += mineLong * speed;
        g.at += ago * speed * g.way;
        // Too near the end of the loop to pass from one side to the other: it begins on the other side.
        if (const double v = speed * g.way, reach = std::fabs (v) * (before + 2 * samples); turns && lb - la > reach * 2)
        {
            if (v > 0 && g.at < lb + reach && g.at + reach >= lb) g.at -= lb - la;
            if (v < 0 && head.inLoop && g.at > la - reach && g.at - reach < la) g.at += lb - la;
        }
        g.window = done; g.dwindow = 1 / mineLong;
        const float p = pan * to.randomPan;
        g.left = std::min (1.0f, 1 - p); g.right = std::min (1.0f, 1 + p); g.bias = bias;
        g.shape = &window; g.wait = int (when); g.lane = lane; g.fade = 1; g.dfade = 0; g.level = g.was = s.levelFor (speed, fastest);
        auto w = warp; for (auto& a : w.amount) a = clamp (a + bias * to.randomWarp, 0.0f, 1.0f);
        if (modes[0] || modes[1]) g.warp.step (w, to.frequency, u.side[lane], samples, true);
        mine[count++] = uint16_t (id);
    };
    for (int lane = 0; lane < want && to.on && ! again; ++lane)
    {
        if (begins || lane >= voices)
        {
            const double shift = period * lane / std::max (1, u.voices);     // the voices of the unison take turns
            next[lane] = shift;
            if (begins) for (double ago = period - shift; ago < length * (1 - 1e-4); ago += period) born (lane, 0, ago / length); // the cloud is full from the start
        }
        if (head.ended) continue;
        next[lane] = clamp (next[lane], 0.0, period);                        // denser now: the next one does not wait as long. Late when nothing came for a while: at once
        for (; next[lane] < samples; next[lane] += period) born (lane, next[lane], 0);
    }
    voices = std::max (u.voices, 0);
    if (! again) fresh = false;
}

void GrainOsc::render (const Sample& s, GrainPool& pool, float* left, float* right, float* mono, int n, const PostWarp::Mods& mod) noexcept
{
    if (! alive || (fresh && ! again)) return;
    float x[2][kMaxSegment], other[2][kMaxSegment], faster[kMaxSegment], ahead[kMaxSegment], open[kMaxSegment], out[2][kMaxSegment];
    std::fill (out[0], out[0] + n, 0.0f); std::fill (out[1], out[1] + n, 0.0f);
    float g0 = gate;
    for (int j = 0; j < n; ++j) { g0 = clamp (g0 + dgate, 0.0f, 1.0f); open[j] = g0 * g0 * (3 - 2 * g0); }
    const bool warps = modes[0] || modes[1];
    bool self = false, moves = false;
    for (int w = 0; w < 2; ++w) { self |= WarpMode::source (modes[w]) >= 0 && ! mod[size_t (w)]; moves |= modes[w] >= WarpMode::Fm && modes[w] < WarpMode::Am; }
    int kept = 0;
    for (int i = 0; i < count; ++i)
    {
        auto& g = pool.grains[mine[i]];
        const int skip = std::min (g.wait, n), room = n - skip;
        g.wait -= skip;
        const int len = std::min (room, int (std::ceil (std::max (0.0, 1 - g.window) / g.dwindow)));
        const int v = g.lane;
        const double ratio = g.ratio * g.way, dspeed = double (dspeeds[v]) * ratio;
        double speed = (double (speeds[v]) + double (dspeeds[v]) * skip) * ratio;
        for (int from = 0; from < len;)
        {
            const int m = self ? 1 : len - from;
            float *l = x[0] + from, *r = x[1] + from;
            const PostWarp::Mods mm { mod[0] ? mod[0] + skip + from : nullptr, mod[1] ? mod[1] + skip + from : nullptr };
            if (moves)
            {
                g.warp.before (faster, ahead, m, mm);
                // What FM adds to the speed adds up along the way.
                const double cycle = perCycle * std::fabs (speed) / std::max (1e-9, s.rate() / rate), dcycle = perCycle * (speed < 0 ? -dspeed : dspeed) / std::max (1e-9, s.rate() / rate);
                double more = 0;
                for (int j = 0; j < m; ++j) { ahead[j] = ahead[j] * float (cycle + dcycle * j) + float (more); more += (speed + dspeed * j) * double (faster[j] - 1); }
                s.readLevel (g.level, g.at, speed, dspeed, ahead, 1, l, r, m);
                if (g.was != g.level) s.readLevel (g.was, g.at, speed, dspeed, ahead, 1, other[0], other[1], m);
                g.at += more;
            }
            else
            {
                s.readLevel (g.level, g.at, speed, dspeed, nullptr, 0, l, r, m);
                if (g.was != g.level) s.readLevel (g.was, g.at, speed, dspeed, nullptr, 0, other[0], other[1], m);
            }
            if (g.was != g.level) // from one to the other along the step, never at once
                for (int j = 0; j < m; ++j) { const float t = float (stepped + skip + from + j) / float (stepLong); l[j] = other[0][j] + (l[j] - other[0][j]) * t; r[j] = other[1][j] + (r[j] - other[1][j]) * t; }
            g.at += speed * m + dspeed * (0.5 * m * (m - 1)); speed += dspeed * m;
            if (warps) g.warp.after (l, r, m, mm);
            from += m;
        }
        const float* y = g.shape->y;
        const double w0 = g.window * GrainWindow::points, dw = g.dwindow * GrainWindow::points;
        float w[kMaxSegment];
        // A curve through four points, each stretch at once: straight lines between them would be heard above a narrow window.
        for (int j = 0; j < len;)
        {
            const double p = std::min (w0 + dw * j, GrainWindow::points - 0.001);
            const int q = int (p), m = std::min (len - j, std::max (1, int (std::ceil (double (q + 1 - p) / dw))));
            const float a = y[q], b = y[q + 1], c = y[q + 2], d = y[q + 3];
            const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2 * c - 0.5f * d, c3 = 1.5f * (b - c) + 0.5f * (d - a), t0 = float (p - q), dt = float (dw);
            const float* o = open + skip + j; float* to = w + j;
            for (int k = 0; k < m; ++k) { const float t = std::min (1.0f, t0 + dt * float (k)), v = b + t * (c1 + t * (c2 + t * c3)); to[k] = std::min (1.0f, std::max (0.0f, v)) * o[k]; }
            j += m;
        }
        if (g.dfade != 0)
        {
            for (int j = 0; j < len; ++j) { g.fade = clamp (g.fade + g.dfade, 0.0f, 1.0f); w[j] *= g.fade * g.fade * (3 - 2 * g.fade); }
            if (g.fade >= 1) g.dfade = 0;
        }
        const float l0 = g.left * (gl[v] + dl[v] * float (skip)), r0 = g.right * (gr[v] + dr[v] * float (skip)), l1 = g.left * dl[v], r1 = g.right * dr[v];
        for (int j = 0; j < len; ++j) { out[0][skip + j] += x[0][j] * w[j] * (l0 + l1 * float (j)); out[1][skip + j] += x[1][j] * w[j] * (r0 + r1 * float (j)); }
        if (mono) for (int j = 0; j < len; ++j) mono[skip + j] += (x[0][j] + x[1][j]) * w[j] * 0.5f * (gm[v] + dm[v] * float (skip + j));
        g.window += g.dwindow * len;
        if (len < room || g.window >= 1 || (g.fade <= 0 && g.dfade < 0)) pool.give (mine[i]); // it is over
        else mine[kept++] = mine[i];
    }
    count = kept; // in the order they were born, wherever the block ends
    for (int j = 0; j < n; ++j) { left[j] += out[0][j]; right[j] += out[1][j]; }
    for (int v = 0; v < kMaxUnison; ++v) { gl[v] += dl[v] * float (n); gr[v] += dr[v] * float (n); gm[v] += dm[v] * float (n); speeds[v] += dspeeds[v] * float (n); }
    for (int v = 0; v < voices; ++v) next[v] -= n;
    head.move (size, bounds, pace * n);
    gate = g0; stepped += n;
    if (again && (gate <= 0 || count == 0)) // silence: the new one begins
    {
        for (int i = 0; i < count; ++i) pool.give (mine[i]);
        count = 0; again = shut = false; return;
    }
    if (! again && ((head.ended && count == 0) || (gate <= 0 && dgate < 0 && ! shut))) rest (&pool);
}

int GrainOsc::show (const Sample& s, const GrainPool& pool, float* places, int most) const noexcept
{
    const int n = std::min (count, most);
    for (int i = 0; i < n; ++i) places[i] = float (pool.grains[mine[i]].at / std::max (1, s.length()));
    return n;
}
}
