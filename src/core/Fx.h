#pragma once
#include "core/Convolver.h"
#include "core/Filter.h"
#include "core/Halfband.h"
#include "core/Lfo.h"
#include "params/Registry.h"
#include <atomic>
#include <memory>

namespace houle
{
constexpr int kFxParams = 13;                    // at most in a module, besides on/off and mix

struct FxType
{
    const char* id;                              // stable
    const char* name;
    ParamInfo mix;                               // where it starts depends on the module
    std::vector<ParamInfo> params;               // their order never changes: the host knows them by position
};
const std::vector<FxType>& fxTypes();
int findFxType (const std::string& id);          // -1 when unknown

// Positions of the parameters of each module.
namespace FxP
{
enum Drive : int { DriveShape, DriveAmount, DriveOffset, DriveBlend, DriveFilter, DriveFreq, DriveQ, DriveMode, DriveLevel };
enum Flanger : int { FlangerSync, FlangerRate, FlangerDivision, FlangerDepth, FlangerFeedback, FlangerPhase };
enum Phaser : int { PhaserSync, PhaserRate, PhaserDivision, PhaserDepth, PhaserFeedback, PhaserPhase, PhaserFreq, PhaserStages };
enum Chorus : int { ChorusSync, ChorusRate, ChorusDivision, ChorusDelay1, ChorusDelay2, ChorusDepth, ChorusFeedback, ChorusFilter };
enum Delay : int { DelaySync, DelayLeft, DelayRight, DelayDivLeft, DelayDivRight, DelayOffLeft, DelayOffRight, DelayLink, DelayFeedback, DelayFreq, DelayQ, DelayMode, DelayHq };
enum Comp : int { CompThreshold, CompRatio, CompAttack, CompRelease, CompGain, CompBands, CompLow, CompMid, CompHigh, CompUp, CompSplit1, CompSplit2 };
enum Reverb : int { ReverbKind, ReverbSize, ReverbDecay, ReverbPre, ReverbLowCut, ReverbHighCut, ReverbDamp, ReverbWidth, ReverbDepth, ReverbRate };
enum Eq : int { EqLowKind, EqLowFreq, EqLowQ, EqLowGain, EqHighKind, EqHighFreq, EqHighQ, EqHighGain };
enum FxFilter : int { FxFltType, FxFltCutoff, FxFltRes, FxFltDrive, FxFltClean, FxFltVar, FxFltSpread, FxFltLevel, FxFltY };
enum Swarm : int { SwarmVoices, SwarmRate, SwarmDetune, SwarmRetrigger, SwarmMix, SwarmSize, SwarmWide };
enum Shifter : int { ShiftAmount, ShiftRange, ShiftBalance, ShiftSpread, ShiftSync, ShiftTime, ShiftDivision, ShiftFeedback, ShiftRetrigger, ShiftLevel };
enum Convolution : int { ConvPre, ConvLength, ConvLow, ConvHigh, ConvGain };
enum Utility : int { UtilGain, UtilPan, UtilWidth, UtilMono, UtilMonoFreq, UtilInvertLeft, UtilInvertRight, UtilSwap, UtilDc, UtilLow, UtilHigh };
}
struct FxKind { enum : int { Drive, Flanger, Phaser, Chorus, Delay, Compressor, Reverb, Eq, Filter, Swarm, Shifter, Convolution, Utility, SplitLowHigh, SplitThree, SplitMidSide, Count }; };
constexpr int kLanes = 3;                        // at most in a splitter
constexpr int fxLanes (int type) { return type == FxKind::SplitThree ? 3 : type == FxKind::SplitLowHigh || type == FxKind::SplitMidSide ? 2 : 0; } // 0: not a splitter
const char* fxLaneName (int type, int lane);

// What an effect needs to know besides its settings.
struct FxClock { double bpm = 120, ppq = 0; bool playing = false; uint32_t notes = 0; }; // ppq: at the end of the step. notes: played so far
struct FxCurves                                  // what the user drew or loaded in a module
{
    ShapeTable a, b;                             // for the distortion
    std::shared_ptr<const Impulse> impulse;      // for the convolution
    std::shared_ptr<const DrawnFilter> drawn;    // for the filter
};

// One stereo effect. step() gives the settings to reach n samples later, render() may then be called
// several times until those n samples are done. No allocation after prepare().
class Effect
{
public:
    virtual ~Effect() = default;
    virtual void prepare (double sampleRate) = 0;
    void reset() noexcept { fresh = true; loud = 1 << 30; clear(); }
    void step (const float* values, float mix, int n, const FxClock&, const FxCurves*) noexcept;
    void process (float* l, float* r, int n) noexcept;
    bool silent() const noexcept { return loud > memory(); } // nothing more will come out if nothing comes in
    // A splitter is not processed: it is asked for its lanes, whose modules are then processed, then for their sum.
    using Lanes = float[kLanes][2][kTick];
    void split (const float* l, const float* r, Lanes&, int n) noexcept;
    virtual int lanes() const noexcept { return 0; }
    virtual void join (const Lanes&, float*, float*, int) noexcept {}
    // For the interface. Any thread.
    virtual float meter (int) const noexcept { return 0; }
    virtual bool scope (float*, int) const noexcept { return false; } // the last samples it gave, in mono

protected:
    struct Ramp
    {
        float v = 0, d = 0;
        void to (float x, int n, bool snap) noexcept { if (snap) { v = x; d = 0; } else d = (x - v) / float (n); }
        float next() noexcept { return v += d; }
    };
    virtual void clear() noexcept = 0;           // short: delay lines are forgotten, not erased
    virtual void design (const float* p, float mix, int n, const FxClock&, const FxCurves*) noexcept = 0;
    virtual void render (float* l, float* r, int n) noexcept = 0; // in place: the wet sound, or both when it mixes itself
    virtual void divide (const float*, const float*, Lanes&, int) noexcept {}
    virtual int64_t memory() const noexcept = 0; // samples during which it can still speak after the last thing it was told
    void heard (float level) noexcept { if (level > 1e-6f) loud = 0; } // for effects that feed themselves
    enum class Mixing { Linear, Send, Own };     // Send: at the middle both are in full
    Mixing mixing = Mixing::Linear;
    double fs = 48000;
    bool fresh = true;

private:
    Ramp dry, wet;
    int64_t loud = 1 << 30;                      // samples since something was heard
};
std::unique_ptr<Effect> makeEffect (int type);

// Seconds of one turn, for the divisions of the effects.
const std::vector<std::string>& fxDivisions();
double fxDivisionBeats (int index) noexcept;
constexpr double longestDelay = 6;               // seconds
inline double fxDelayTime (double seconds) noexcept { while (seconds > longestDelay) seconds /= 2; return seconds; } // a very slow tempo: it stays in time
constexpr int delayDivisions = 3;                // those of the delay start here: one bar is the longest

// Magnitudes in dB, for the interface.
void eqResponse (const float* values, double rate, const float* frequencies, float* db, int count);
float driveCurve (const float* values, const FxCurves*, float x) noexcept; // the static curve of the distortion
}
