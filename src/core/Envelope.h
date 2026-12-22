#pragma once
#include "core/Math.h"

namespace houle
{
// AHDSR. Each timed segment follows a curve that reaches its target exactly, so that a stage
// lasts the time that is displayed.
class Envelope
{
public:
    struct Settings { float attack = 0.0005f, hold = 0, decay = 1, sustain = 1, release = 0.015f; float curveA = 0, curveD = 0.5f, curveR = 0.5f; };
    enum Stage { Idle, Attack, Hold, Decay, Sustain, Release };

    void setRate (double r) noexcept { rate = r; }
    void start (bool fromZero) noexcept { if (fromZero || stage == Idle) level = 0; from = level; pos = 0; stage = Attack; }
    void release() noexcept { if (stage != Idle && stage != Release) { from = level; pos = 0; stage = Release; } }
    void kill() noexcept { stage = Idle; level = 0; }
    bool active() const noexcept { return stage != Idle; }
    Stage current() const noexcept { return stage; }
    float value() const noexcept { return level; }

    float next (const Settings& s) noexcept
    {
        switch (stage)
        {
            case Idle: return 0;
            case Attack:
                if (step (s.attack)) { level = 1; go (Hold); if (s.hold <= 0) go (Decay); }
                else level = from + (1 - from) * shape (float (pos), s.curveA);
                break;
            case Hold:
                level = 1;
                if (step (s.hold)) go (Decay);
                break;
            case Decay:
                if (step (s.decay)) { level = s.sustain; go (Sustain); }
                else level = 1 + (s.sustain - 1) * shape (float (pos), s.curveD);
                break;
            case Sustain: // follows a sustain level that moves, without steps
                level += (s.sustain - level) * 0.002f;
                break;
            case Release:
                if (step (s.release)) kill();
                else level = from * (1 - shape (float (pos), s.curveR));
                break;
        }
        return level;
    }

    // c in [-1, 1]: 0 straight, > 0 fast then slow, < 0 slow then fast.
    static float shape (float x, float c) noexcept
    {
        if (std::fabs (c) < 0.01f) return x;
        const float k = c * 10;
        return (1 - std::exp (-k * x)) / (1 - std::exp (-k));
    }

private:
    bool step (float seconds) noexcept
    {
        // Never shorter than half a millisecond: a true zero would click.
        pos += 1.0 / (rate * std::max (seconds, 0.0005f));
        return pos >= 1;
    }
    void go (Stage s) noexcept { stage = s; pos = 0; from = level; }

    double rate = 48000, pos = 0;
    float level = 0, from = 0;
    Stage stage = Idle;
};
}
