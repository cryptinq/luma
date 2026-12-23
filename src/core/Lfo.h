#pragma once
#include "core/Math.h"
#include <array>
#include <vector>

namespace luma
{
struct ShapePoint { float x = 0, y = 0, curve = 0; }; // curve bends the segment that starts here, -1 .. 1

// A drawn curve, x and y in [0, 1], x increasing. Two points may share an x: a vertical edge.
struct Shape
{
    std::vector<ShapePoint> points { { 0, 0, 0 }, { 0.5f, 1, 0 }, { 1, 0, 0 } };
    int loop = -1;               // point where an envelope-like reading loops back, -1 for none
    float at (float x) const;    // exact, not for the audio thread
    bool operator== (const Shape&) const;
};
inline bool operator== (const ShapePoint& a, const ShapePoint& b) { return a.x == b.x && a.y == b.y && a.curve == b.curve; }
inline bool Shape::operator== (const Shape& o) const { return points == o.points && loop == o.loop; }

// The same curve, ready to be read by the audio thread.
struct ShapeTable
{
    static constexpr int size = 2048;
    std::array<float, size + 2> y {};
    float loopStart = -1;
    ShapeTable() = default;
    explicit ShapeTable (const Shape&);
    float at (float x) const noexcept
    {
        const float p = clamp (x, 0.0f, 1.0f) * size;
        const int i = int (p);
        return y[size_t (i)] + (y[size_t (i + 1)] - y[size_t (i)]) * (p - float (i));
    }
};

// A line drawn in a square, gone over at a constant speed: across and up are two outputs.
struct PathPoint { float x = 0.5f, y = 0.5f; bool operator== (const PathPoint&) const = default; };
struct Path
{
    std::vector<PathPoint> points { { 0.5f, 0.95f }, { 0.95f, 0.5f }, { 0.5f, 0.05f }, { 0.05f, 0.5f } };
    bool closed = true, round = true;            // round: a curve goes through the points
    std::vector<PathPoint> line (int each = 32) const; // as it is drawn, for the interface too
    bool operator== (const Path&) const = default;
};

// What an LFO reads. x: the drawn curve, or the way across of a path; y: its way up.
struct LfoCurves
{
    ShapeTable x, y;
    LfoCurves() = default;
    explicit LfoCurves (const Shape& s) : x (s) {}
    explicit LfoCurves (const Path&);
};

struct LfoKind { enum : int { Drawn, Path, Lorenz, Rossler, Hold, Count }; static constexpr bool twoOutputs (int k) noexcept { return k != Drawn; } };
// Two systems whose course never repeats, computed once: here for 512 turns, then again. x and y: 0 to 1.
void chaosAt (int kind, double turns, float& x, float& y) noexcept;
void prepareChaos();                             // away from the audio thread

struct LfoSettings
{
    enum Mode { Free, Retrigger, Envelope };
    enum Direction { Forward, Reverse, PingPong };
    Mode mode = Free;
    Direction direction = Forward;
    double cyclesPerSample = 0;
    float phase = 0, rise = 0, delay = 0, smooth = 0; // rise, delay and smooth in seconds
    int kind = LfoKind::Drawn;
};

// One reading. The phase counts cycles since the trigger, so that it never drifts. Everything follows from
// it, chance included: the same place always gives the same value.
struct Lfo
{
    double cycles = 0;
    double seconds = 0;
    float out = 0, outY = 0;
    uint32_t seed = 0;           // Sample & Hold: another series for each note
    bool fresh = true;

    void trigger (uint32_t s = 0) noexcept { cycles = 0; seconds = 0; fresh = true; seed = s; }
    void advance (const LfoSettings& s, const LfoCurves& t, double samples, double rate) noexcept
    {
        cycles += s.cyclesPerSample * samples;
        if (s.mode != LfoSettings::Envelope && cycles > 1048576) cycles -= 1048576; // even, for ping-pong
        update (s, t, samples, rate);
    }
    // When something else gives the position (the host's transport).
    void placeAt (double c, const LfoSettings& s, const LfoCurves& t, double samples, double rate) noexcept { cycles = c; seed = 0; update (s, t, samples, rate); }

    float position (const LfoSettings& s, const LfoCurves& t) const noexcept { return at (cycles + double (s.phase), s, t); }

private:
    static float at (double c, const LfoSettings& s, const LfoCurves& t) noexcept
    {
        if (s.mode == LfoSettings::Envelope)
        {
            const double loop = double (t.x.loopStart);
            if (c >= 1) c = s.kind == LfoKind::Drawn && loop >= 0 && loop < 0.999 ? loop + std::fmod (c - loop, 1.0 - loop) : 1;
            return s.direction == LfoSettings::Reverse ? 1 - float (c) : float (c);
        }
        if (s.direction == LfoSettings::PingPong)
        {
            c = c - 2 * std::floor (c * 0.5);
            return float (c > 1 ? 2 - c : c);
        }
        c -= std::floor (c);
        return s.direction == LfoSettings::Reverse ? 1 - float (c) : float (c);
    }
    void read (double c, const LfoSettings& s, const LfoCurves& t, float& x, float& y) const noexcept
    {
        if (s.kind == LfoKind::Drawn) { x = t.x.at (at (c, s, t)); y = 0; return; }
        if (s.kind == LfoKind::Path) { const float p = at (c, s, t); x = t.x.at (p); y = t.y.at (p); return; }
        // These two go on from one turn to the next.
        if (s.mode == LfoSettings::Envelope) c = std::min (c, 1 - 1e-9);
        if (s.direction == LfoSettings::Reverse) c = -c;
        if (s.direction == LfoSettings::PingPong) { c -= 128 * std::floor (c / 128); if (c > 64) c = 128 - c; }
        if (s.kind != LfoKind::Hold) { chaosAt (s.kind, c, x, y); return; }
        Random r;
        r.seed (uint64_t (int64_t (std::floor (c))) + (uint64_t (seed) << 32));
        x = r.uni(); y = r.uni();
    }
    void update (const LfoSettings& s, const LfoCurves& t, double samples, double rate) noexcept
    {
        seconds += samples / rate;
        float x, y;
        read (cycles + double (s.phase), s, t, x, y);
        if (s.delay > 0 || s.rise > 0)
        {
            const float w = seconds < double (s.delay) ? 0.0f : s.rise > 0 ? std::min (1.0f, float ((seconds - double (s.delay)) / double (s.rise))) : 1.0f;
            float x0, y0;
            read (double (s.phase) - std::floor (double (s.phase)), s, t, x0, y0);
            x = x0 + (x - x0) * w; y = y0 + (y - y0) * w;
        }
        if (s.smooth > 0 && ! fresh) { const float k = float (1 - same::exp (-samples / (rate * double (s.smooth)))); x = out + (x - out) * k; y = outY + (y - outY) * k; }
        fresh = false;
        out = x; outY = y;
    }
};
}
