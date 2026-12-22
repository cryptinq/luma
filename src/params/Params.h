#pragma once
// Positions of the parameters in the registry. They may move between versions: only the
// identifiers are stored.
namespace houle::P
{
enum : int
{
    MasterVolume, MainTuning, A4, MtsEsp, MtsNoteOn, Mpe, MpeBend, Amp, Quality, OfflineQuality, Polyphony, Mono, Legato, SameNote, StealPriority,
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

enum Lfo : int { LfoMode, LfoSync, LfoRate, LfoDivision, LfoTriplet, LfoDotted, LfoTimesTen, LfoHost, LfoPhase, LfoRise, LfoDelay, LfoSmooth, LfoDirection, LfoMono, LfoType, LfoSwing, LfoParams };
constexpr int numLfos = 10, lfoBase = envBase + numEnvs * EnvParams;
constexpr int lfo (int i, int p) { return lfoBase + i * LfoParams + p; }
constexpr bool isLfo (int p) { return p >= lfoBase && p < lfoBase + numLfos * LfoParams; }

enum Osc : int
{
    OscOn, OscOctave, OscSemi, OscFine, OscCoarse, OscPhase, OscPhaseRandom, OscPhaseMemory, OscLevel, OscPan, OscKeyTrack,
    OscUnison, OscDetune, OscDetuneRange, OscBlend, OscWidth, OscDetuneLaw, OscStack, OscPosSpread, OscPosition, OscSmooth, OscRoute, OscBalance,
    OscTuning, OscHarmonic, OscRatioUp, OscRatioDown, OscWarp, OscWarp1 = OscWarp, OscWarp1Amount, OscWarp1Var, OscWarp2, OscWarp2Amount, OscWarp2Var, OscWarpSpread,
    // Where the sound comes from, then the settings of the recordings, and those of the instruments made of several.
    OscType, RecSpeed, RecStart, RecEnd, RecLoopStart, RecLoopEnd, RecFade, RecMode, RecLeave, RecRoot, RecRandom, RecSlicing, RecSliceKey, RecSliceToEnd, RecSlice,
    SetTimbre, SetVelocity, SetOwnEnv, SetDelay, SetAttack, SetHold, SetDecay, SetSustain, SetRelease,
    // Grains, then spectra.
    RecBend, GrnPosition, GrnDensity, GrnLength, GrnTrack, GrnWindow, GrnShape, GrnBackwards, GrnRandPosition, GrnRandLength, GrnRandPitch, GrnRandPan, GrnRandWarp,
    SpecLow, SpecHigh, SpecFormant, SpecKeep, SpecHits, OscParams
};
enum : int { TypeWavetable, TypeSample, TypeMultisample, TypeGranular, TypeSpectral, oscTypes }; // values of OscType
enum : int { SliceOff, SliceKeys, SliceOne };                      // of RecSlicing: a slice for each key, or one for all
enum : int { WarpKind, WarpAmount, WarpVar, WarpParams };
constexpr int warp (int slot, int p) { return OscWarp + slot * WarpParams + p; } // within an oscillator

constexpr int numOscs = 3, oscBase = lfoBase + numLfos * LfoParams;
constexpr int osc (int o, int p) { return oscBase + o * OscParams + p; }

enum Flt : int { FltOn, FltType, FltCutoff, FltRes, FltDrive, FltClean, FltVar, FltMix, FltLevel, FltSpread, FltKey, FltY, FltParams };

enum Sub : int { SubOn, SubShape, SubOctave, SubCoarse, SubPhase, SubLevel, SubPan, SubRoute, SubBalance, SubParams };
constexpr int subBase = oscBase + numOscs * OscParams;
constexpr int sub (int p) { return subBase + p; }
enum Noise : int { NoiseOn, NoiseLoop, NoiseStart, NoiseStartRandom, NoiseKeyTrack, NoiseCoarse, NoiseFine, NoiseLevel, NoisePan, NoiseRoute, NoiseBalance, NoiseParams };
constexpr int noiseBase = subBase + SubParams;
constexpr int noise (int p) { return noiseBase + p; }

// The five sources of a voice: the oscillators, then Sub and Noise.
constexpr int numSources = numOscs + 2, SourceSub = numOscs, SourceNoise = numOscs + 1;
constexpr int sourceOn (int s) { return s < numOscs ? osc (s, OscOn) : s == SourceSub ? sub (SubOn) : noise (NoiseOn); }
constexpr int sourceRoute (int s) { return s < numOscs ? osc (s, OscRoute) : s == SourceSub ? sub (SubRoute) : noise (NoiseRoute); }
constexpr int sourceBalance (int s) { return s < numOscs ? osc (s, OscBalance) : s == SourceSub ? sub (SubBalance) : noise (NoiseBalance); }

constexpr int numFilters = 2, filterBase = noiseBase + NoiseParams;
constexpr int filter (int f, int p) { return filterBase + f * FltParams + p; }
constexpr int FilterSeries = filterBase + numFilters * FltParams;

// Variation by voice: a cycle of steps, each note takes the next one.
enum Vary : int { VaryPan, VaryTune, VaryCutoff, VaryTime, VaryParams };
constexpr int maxVarySteps = 8, VarySteps = FilterSeries + 1, varyBase = VarySteps + 1;
constexpr int vary (int step, int p) { return varyBase + step * VaryParams + p; }

// The modules of effects. What the others mean depends on the module loaded in the slot:
// see fxTypes(). Their number is that of kFxSlots.
enum Fx : int { FxOn, FxMix, FxFirst, FxSlotParams = FxFirst + 13 };
constexpr int numFxSlots = 32, fxBase = varyBase + maxVarySteps * VaryParams;
constexpr int fx (int slot, int p) { return fxBase + slot * FxSlotParams + p; }
constexpr bool isFx (int p) { return p >= fxBase && p < fxBase + numFxSlots * FxSlotParams; }

// The mixer. A strip for each source, then for each filter: where what no filter takes goes, how much goes to
// each bus and to the direct mix besides. Level and pan are those of the source; the filters have a pan of their own.
enum Strip : int { StripOut, StripBus1, StripBus2, StripMute, StripAmount, StripDirect, StripParams };
enum : int { ToMain, ToBus1, ToBus2, ToDirect, Nowhere }; // values of StripOut; the first four are also the mixes
constexpr int numStrips = numSources + numFilters, numMixes = 4, mixBase = fxBase + numFxSlots * FxSlotParams;
constexpr int strip (int s, int p) { return mixBase + s * StripParams + p; }
constexpr int stripOf (int i) { return i >= mixBase && i < mixBase + numStrips * StripParams ? (i - mixBase) / StripParams : -1; }
constexpr int filterPan (int f) { return mixBase + numStrips * StripParams + f; }
// Then what the four mixes become: main, the two buses, direct.
enum MixStrip : int { MixLevel, MixPan, MixMute, MixParams };
constexpr int mixStripBase = filterPan (numFilters);
constexpr int mixStrip (int m, int p) { return mixStripBase + m * MixParams + p; }
enum : int { BusToMain, BusToMainEffects, BusToOther, BusToDirect, busPlaces }; // where a bus goes after its effects
constexpr int busOut (int b) { return mixStripBase + numMixes * MixParams + b; }

// The arpeggiator: twelve slots of settings, then what they share.
enum Arp : int
{
    ArpShape, ArpSync, ArpRate, ArpDivision, ArpTriplet, ArpDotted, ArpGate, ArpChance, ArpOffset, ArpRepeats, ArpShift, ArpRange, ArpRangeShape,
    ArpVelTime, ArpVelTarget, ArpRestart, ArpEvery, ArpParams
};
constexpr int numArps = 12, arpBase = busOut (2);
constexpr int arp (int slot, int p) { return arpBase + slot * ArpParams + p; }
enum : int
{
    ArpOn = arpBase + numArps * ArpParams, ArpSlot, ArpLatch, ArpOctave, ArpLaunch, ArpLaunchRestart, ArpKeyLow, ArpKeyHigh, ArpVelLow, ArpVelHigh, clipBase
};
enum : int { ShapeUp, ShapeDown, ShapeUpDown, ShapeUpDownTwice, ShapeConverge, ShapeDiverge, ShapeRandom, ShapeShuffle, ShapeChord, ShapePlayed, ShapePattern, arpShapes }; // values of ArpShape
enum : int { RestartSong, RestartFirst, RestartNote };  // of ArpRestart: never, the first note, each note

// The clips, in the same way.
enum ClipParam : int { ClipRate, ClipShift, ClipMode, ClipSlice, ClipLaunch, ClipFromStart, ClipFollow, ClipVelocity, ClipGate, ClipParams };
constexpr int numClips = 12;
constexpr int clip (int slot, int p) { return clipBase + slot * ClipParams + p; }
enum : int { ClipLoops, ClipOnce, ClipShuffles };       // of ClipMode
enum : int
{
    ClipSlot = clipBase + numClips * ClipParams, ClipOctave, MidiOut,
    // The keyboard: what the notes become on their way.
    Transpose, ScaleRoot, ScaleKind, ScaleIn, ScaleOut, SwingAmount, SwingUnit, zoneBase
};
enum : int { OutOff, OutClips, OutAll };                // of MidiOut
enum OscZone : int { ZoneKeyLow, ZoneKeyHigh, ZoneVelLow, ZoneVelHigh, ZoneParams };
constexpr int zone (int osc, int p) { return zoneBase + osc * ZoneParams + p; }

constexpr int Count = zone (numOscs, 0);
}
