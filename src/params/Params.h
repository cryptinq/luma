#pragma once
// Positions of the parameters in the registry. They may move between versions: only the
// identifiers are stored.
namespace houle::P
{
enum : int
{
    MasterVolume, MainTuning, Amp, Quality, OfflineQuality, Polyphony, Mono, Legato, SameNote, StealPriority,
    PortaTime, PortaCurve, PortaAlways, PortaScaled, BendUp, BendDown, GlobalCount
};

constexpr int numMacros = 8, macroBase = GlobalCount;
constexpr int macro (int i) { return macroBase + i; }
constexpr bool isMacro (int p) { return p >= macroBase && p < macroBase + numMacros; }

constexpr int numRoutes = 64, matrixBase = macroBase + numMacros;
constexpr int matrix (int i) { return matrixBase + i; } // amount of a line
constexpr bool isMatrix (int p) { return p >= matrixBase && p < matrixBase + numRoutes; }

enum Env : int { EnvAttack, EnvHold, EnvDecay, EnvSustain, EnvRelease, EnvCurveA, EnvCurveD, EnvCurveR, EnvSync, EnvLegatoInvert, EnvParams };
constexpr int numEnvs = 4, envBase = matrixBase + numRoutes;
constexpr int env (int e, int p) { return envBase + e * EnvParams + p; }

enum Lfo : int { LfoMode, LfoSync, LfoRate, LfoDivision, LfoTriplet, LfoDotted, LfoTimesTen, LfoHost, LfoPhase, LfoRise, LfoDelay, LfoSmooth, LfoDirection, LfoMono, LfoParams };
constexpr int numLfos = 10, lfoBase = envBase + numEnvs * EnvParams;
constexpr int lfo (int i, int p) { return lfoBase + i * LfoParams + p; }
constexpr bool isLfo (int p) { return p >= lfoBase && p < lfoBase + numLfos * LfoParams; }

enum Osc : int
{
    OscOn, OscOctave, OscSemi, OscFine, OscCoarse, OscPhase, OscPhaseRandom, OscPhaseMemory, OscLevel, OscPan, OscKeyTrack,
    OscUnison, OscDetune, OscDetuneRange, OscBlend, OscWidth, OscDetuneLaw, OscStack, OscPosSpread, OscPosition, OscSmooth, OscRoute, OscBalance, OscParams
};
constexpr int numOscs = 3, oscBase = lfoBase + numLfos * LfoParams;
constexpr int osc (int o, int p) { return oscBase + o * OscParams + p; }

enum Flt : int { FltOn, FltType, FltCutoff, FltRes, FltDrive, FltClean, FltVar, FltMix, FltLevel, FltSpread, FltKey, FltParams };
constexpr int numFilters = 2, filterBase = oscBase + numOscs * OscParams;
constexpr int filter (int f, int p) { return filterBase + f * FltParams + p; }
constexpr int FilterSeries = filterBase + numFilters * FltParams;

// Variation by voice: a cycle of steps, each note takes the next one.
enum Vary : int { VaryPan, VaryTune, VaryCutoff, VaryTime, VaryParams };
constexpr int maxVarySteps = 8, VarySteps = FilterSeries + 1, varyBase = VarySteps + 1;
constexpr int vary (int step, int p) { return varyBase + step * VaryParams + p; }

constexpr int Count = varyBase + maxVarySteps * VaryParams;
}
