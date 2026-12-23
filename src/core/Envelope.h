#pragma once
#include "core/Math.h"

namespace luma
{
// AHDSR computed in closed form: any number of samples in one call, stages exact to the sample.
class Envelope
{
public:
    struct Settings { float attack = 0.0005f, hold = 0, decay = 1, sustain = 1, release = 0.015f, curveA = 0, curveD = 0.5f, curveR = 0.5f; };
    enum Stage { Idle, Attack, Hold, Decay, Sustain, Release };

    void start (bool fromZero) noexcept { if (fromZero || stage == Idle) level = 0; go (Attack); }
    void release() noexcept { if (stage != Idle && stage != Release) go (Release); }
    void kill() noexcept { stage = Idle; level = 0; }
    bool active() const noexcept { return stage != Idle; }
    Stage current() const noexcept { return stage; }
    float value() const noexcept { return level; }
    float progress() const noexcept { return float (pos); }

    float advance (const Settings& s, double samples, double rate) noexcept
    {
        for (int guard = 0; samples > 0 && guard < 8; ++guard)
        {
            switch (stage)
            {
                case Idle: return 0;
                case Attack:
                    if (! run (std::max (s.attack, 0.0005f), samples, rate)) return level = from + (1 - from) * bent (s.curveA);
                    level = 1; go (Hold);
                    break;
                case Hold:
                    level = 1;
                    if (! run (s.hold, samples, rate)) return 1;
                    go (Decay);
                    break;
                case Decay:
                    if (! run (s.decay, samples, rate)) return level = 1 + (s.sustain - 1) * bent (s.curveD);
                    level = s.sustain; go (Sustain);
                    break;
                case Sustain: // follows a level that moves, without a step
                    if (std::fabs (s.sustain - level) < 1e-6f) return level = s.sustain;
                    return level += (s.sustain - level) * float (1 - same::exp (-samples / (rate * 0.005)));
                case Release:
                    if (! run (std::max (s.release, 0.0005f), samples, rate)) return level = from * (1 - bent (s.curveR));
                    kill();
                    return 0;
            }
        }
        return level;
    }

    // c in [-1, 1]: 0 straight, > 0 fast then slow, < 0 slow then fast.
    static float shape (float x, float c) noexcept
    {
        if (std::fabs (c) < 0.005f) return x;
        const float k = c * 10;
        return (1 - same::exp (-k * x)) / (1 - same::exp (-k));
    }

private:
    // shape() where the stage is. What the curve is divided by is kept: with fast steps this is asked for every sample.
    float bent (float c) noexcept
    {
        if (std::fabs (c) < 0.005f) return float (pos);
        const float k = c * 10;
        if (k != curve) { curve = k; whole = 1 - same::exp (-k); }
        return (1 - same::exp (-k * float (pos))) / whole;
    }
    // Moves within the stage. True when it is over; samples is then what is left for the next one.
    bool run (float seconds, double& samples, double rate) noexcept
    {
        const double total = double (seconds) * rate, left = (1 - pos) * total;
        if (samples < left) { pos += samples / total; samples = 0; return false; }
        samples -= left;
        return true;
    }
    void go (Stage s) noexcept { stage = s; pos = 0; from = level; }

    double pos = 0;
    float level = 0, from = 0, curve = 0, whole = 1;
    Stage stage = Idle;
};
}
