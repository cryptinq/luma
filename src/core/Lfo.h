#pragma once
#include "core/Math.h"
#include <array>
#include <vector>

namespace houle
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

struct LfoSettings
{
    enum Mode { Free, Retrigger, Envelope };
    enum Direction { Forward, Reverse, PingPong };
    Mode mode = Free;
    Direction direction = Forward;
    double cyclesPerSample = 0;
    float phase = 0, rise = 0, delay = 0, smooth = 0; // rise, delay and smooth in seconds
};

// One reading of a curve. The phase counts cycles since the trigger, so that it never drifts.
struct Lfo
{
    double cycles = 0;
    double seconds = 0;
    float out = 0;
    bool fresh = true;

    void trigger() noexcept { cycles = 0; seconds = 0; fresh = true; }
    float advance (const LfoSettings& s, const ShapeTable& t, double samples, double rate) noexcept
    {
        cycles += s.cyclesPerSample * samples;
        if (s.mode != LfoSettings::Envelope && cycles > 1048576) cycles -= 1048576; // even, for ping-pong
        return update (s, t, samples, rate);
    }
    // When something else gives the position (the host's transport).
    float placeAt (double c, const LfoSettings& s, const ShapeTable& t, double samples, double rate) noexcept { cycles = c; return update (s, t, samples, rate); }

    float position (const LfoSettings& s, const ShapeTable& t) const noexcept
    {
        double c = cycles;
        if (s.mode == LfoSettings::Envelope)
        {
            c += double (s.phase);
            if (c >= 1) c = t.loopStart >= 0 && t.loopStart < 0.999f ? double (t.loopStart) + std::fmod (c - double (t.loopStart), 1.0 - double (t.loopStart)) : 1;
            return s.direction == LfoSettings::Reverse ? 1 - float (c) : float (c);
        }
        c += double (s.phase);
        if (s.direction == LfoSettings::PingPong)
        {
            c = c - 2 * std::floor (c * 0.5);
            return float (c > 1 ? 2 - c : c);
        }
        c -= std::floor (c);
        return s.direction == LfoSettings::Reverse ? 1 - float (c) : float (c);
    }

private:
    float update (const LfoSettings& s, const ShapeTable& t, double samples, double rate) noexcept
    {
        seconds += samples / rate;
        float y = t.at (position (s, t));
        if (s.delay > 0 || s.rise > 0)
        {
            const float w = seconds < double (s.delay) ? 0.0f : s.rise > 0 ? std::min (1.0f, float ((seconds - double (s.delay)) / double (s.rise))) : 1.0f;
            const float start = t.at (s.phase - std::floor (s.phase));
            y = start + (y - start) * w;
        }
        if (s.smooth > 0 && ! fresh) y = out + (y - out) * float (1 - std::exp (-samples / (rate * double (s.smooth))));
        fresh = false;
        return out = y;
    }
};
}
