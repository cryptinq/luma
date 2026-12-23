#pragma once
#include "core/Warp.h"
#include "params/Params.h"
#include <memory>
#include <string_view>
#include <vector>

namespace houle
{
constexpr int kNumMacros = 8, kNumLfos = 10;

namespace Source
{
enum : int
{
    None, Env1, Env4 = Env1 + 3, Lfo1, Lfo10 = Lfo1 + kNumLfos - 1, LfoY1, LfoY10 = LfoY1 + kNumLfos - 1,
    Macro1, Macro8 = Macro1 + kNumMacros - 1,
    Velocity, ReleaseVelocity, NoteNumber, ModWheel, PitchBend, ChannelPressure, PolyPressure, MpeX, MpeY, MpeZ,
    Random1, Random2, RandomEach, Alternate1, Alternate2, VoiceIndex, ActiveVoices, Constant, ArpExpression, ClipExpression1, ClipExpression2,
    OscA, OscB, OscC, Sub, Noise, Filter1, Filter2,
    Count
};
}
struct SourceInfo { const char* id; const char* name; bool audio; bool perVoice; bool available = true; }; // available: something writes it
const SourceInfo& sourceInfo (int source);
int findSource (std::string_view id); // 0 when unknown

struct Route // one line of the matrix, as edited
{
    int source = Source::None, aux = Source::None, dest = -1; // dest: parameter index
    bool on = true, bipolar = false, invert = false;
    Shape curve = straight(), auxCurve = straight();
    static Shape straight() { Shape s; s.points = { { 0, 0, 0 }, { 1, 1, 0 } }; return s; }
    bool used() const { return source != Source::None && dest >= 0; }
    bool operator== (const Route&) const = default;
};

// The matrix and the curves, prepared for the audio thread. Immutable once published.
struct ModPlan
{
    struct Entry { int source, aux, dest, amount; bool bipolar, invert, curved, auxCurved; ShapeTable curve, auxCurve; float eachSeed; };
    std::vector<Entry> voice, global; // sorted by destination, matrix amounts and macros first
    bool audioRate = false;           // an audio source is used: steps of one sample
    uint32_t lfosUsed = 0;
    enum : uint32_t { Other = 1u << 31 };
    uint32_t touched = 0;             // by a route, in each voice: a bit for each oscillator, Other for what the rest of the voice relies on
    std::array<uint8_t, P::Count> toVoice {}, toGlobal {}; // destinations of the two lists
    std::array<LfoCurves, kNumLfos> lfo, path;
    ShapeTable velocity, note;
};
std::shared_ptr<ModPlan> compile (const std::vector<Route>&, const std::array<Shape, kNumLfos>&, const std::array<Path, kNumLfos>&, const Shape& velocity, const Shape& note);
}
