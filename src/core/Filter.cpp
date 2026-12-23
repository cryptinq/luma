#include "core/Filter.h"
#include "core/Number.h"
#include "core/Fft.h"
#include <atomic>
#include <complex>
#include <cstdio>
#include <cstdlib>

namespace luma
{
namespace
{
enum Kernel { Ladder, Transistor, Acid, Diode, Dirty, Svf, Wasp, Comb, Flange, DistComb, DualComb, Phase, Cluster, Smear, Room, Ring, Ring2, Hold, Hold2, Formant, Scream, Drawn };
enum Part { Lp, Bp, Hp, Pk, Nt, None };          // answers of a two-pole section
enum Mode { Plain, Morph, LowShelf, Bell, HighShelf, Bass, Reject, French, German, Dj, Mix, MixBp };

struct Spec { FilterType type; Kernel kernel; int a = 0, b = 0; Mode mode = Plain; }; // a, b: depend on the kernel

const std::vector<Spec>& specs()
{
    static const auto list = []
    {
        std::vector<Spec> l;
        const auto add = [&] (const char* id, const char* name, const char* family, const char* var, float def, Kernel k, int a = 0, int b = 0, Mode m = Plain) { l.push_back ({ { id, name, family, var, def }, k, a, b, m }); };
        // a: slope in poles
        add ("ladder_lp6", "Tide LP 6", "Ladder", "Sat", 0.25f, Ladder, 1); add ("ladder_lp12", "Tide LP 12", "Ladder", "Sat", 0.25f, Ladder, 2);
        add ("ladder_lp18", "Tide LP 18", "Ladder", "Sat", 0.25f, Ladder, 3); add ("ladder_lp24", "Tide LP 24", "Ladder", "Sat", 0.25f, Ladder, 4);
        // a: answer, b: poles
        add ("lp6", "Low 6", "Clean", "Sat", 0, Svf, Lp, 1); add ("lp12", "Low 12", "Clean", "Sat", 0, Svf, Lp, 2); add ("lp18", "Low 18", "Clean", "Sat", 0, Svf, Lp, 3); add ("lp24", "Low 24", "Clean", "Sat", 0, Svf, Lp, 4);
        add ("hp6", "High 6", "Clean", "Sat", 0, Svf, Hp, 1); add ("hp12", "High 12", "Clean", "Sat", 0, Svf, Hp, 2); add ("hp18", "High 18", "Clean", "Sat", 0, Svf, Hp, 3); add ("hp24", "High 24", "Clean", "Sat", 0, Svf, Hp, 4);
        add ("bp12", "Band 12", "Clean", "Sat", 0, Svf, Bp, 2); add ("bp24", "Band 24", "Clean", "Sat", 0, Svf, Bp, 4);
        add ("peak12", "Peak 12", "Clean", "Sat", 0, Svf, Pk, 2); add ("peak24", "Peak 24", "Clean", "Sat", 0, Svf, Pk, 4);
        add ("notch12", "Notch 12", "Clean", "Sat", 0, Svf, Nt, 2); add ("notch24", "Notch 24", "Clean", "Sat", 0, Svf, Nt, 4);
        // a, b: the two sections. b + 16: the second one has its own frequency
        const auto two = [&] (const char* id, const char* name, int a, int b) { add (id, name, "Dual", "FREQ 2", 0.6f, Svf, a, b + 16); };
        two ("lp_hp", "Low + High", Lp, Hp); two ("lp_bp", "Low + Band", Lp, Bp); two ("lp_peak", "Low + Peak", Lp, Pk); two ("lp_notch", "Low + Notch", Lp, Nt);
        two ("hp_bp", "High + Band", Hp, Bp); two ("hp_peak", "High + Peak", Hp, Pk); two ("hp_notch", "High + Notch", Hp, Nt);
        two ("bp_peak", "Band + Peak", Bp, Pk); two ("bp_notch", "Band + Notch", Bp, Nt); two ("peak_peak", "Peak + Peak", Pk, Pk); two ("peak_notch", "Peak + Notch", Pk, Nt); two ("notch_notch", "Notch + Notch", Nt, Nt);
        // a: which three
        add ("morph_lbh", "Low > Band > High", "Morph", "Morph", 0, Svf, 0, 0, Morph); add ("morph_lph", "Low > Peak > High", "Morph", "Morph", 0, Svf, 1, 0, Morph);
        add ("morph_lnh", "Low > Notch > High", "Morph", "Morph", 0, Svf, 2, 0, Morph); add ("morph_bpn", "Band > Peak > Notch", "Morph", "Morph", 0, Svf, 3, 0, Morph);
        // a: what filters the feedback. 1 low-pass, 2 high-pass, 3 both
        add ("comb_l", "Comb L", "Comb", "Damp", 0.8f, Comb, 1); add ("comb_h", "Comb H", "Comb", "Cut", 0.1f, Comb, 2); add ("comb_hl", "Comb HL", "Comb", "Width", 0.8f, Comb, 3);
        add ("flange_l", "Flange L", "Flanger", "Damp", 0.8f, Flange, 1); add ("flange_h", "Flange H", "Flanger", "Cut", 0.1f, Flange, 2); add ("flange_hl", "Flange HL", "Flanger", "Width", 0.8f, Flange, 3);
        add ("phase_l", "Phase L", "Phaser", "Damp", 0.8f, Phase, 1); add ("phase_h", "Phase H", "Phaser", "Cut", 0.1f, Phase, 2); add ("phase_hl", "Phase HL", "Phaser", "Width", 0.8f, Phase, 3);
        add ("low_shelf", "Low Shelf", "EQ", "Gain", 0.75f, Svf, 0, 0, LowShelf); add ("bell", "Bell", "EQ", "Gain", 0.75f, Svf, 0, 0, Bell); add ("high_shelf", "High Shelf", "EQ", "Gain", 0.75f, Svf, 0, 0, HighShelf);
        add ("ring", "Ring", "Special", "Dry", 0, Ring); add ("ring2", "Ring Pair", "Special", "Dry", 0, Ring2);
        add ("hold", "Hold", "Special", "Dry", 0, Hold); add ("hold2", "Hold Soft", "Special", "Dry", 0, Hold2);
        add ("combs", "Comb Cluster", "Special", "Damp", 0.6f, Cluster); add ("allpasses", "Smear", "Special", "Dry", 0, Smear); add ("room", "Room", "Special", "Damp", 0.5f, Room);
        add ("low_sat", "Velvet Low", "Special", "Sat", 0.6f, Svf, 0, 0, French); add ("low_bite", "Blade Low", "Special", "Sat", 0.4f, Svf, 0, 0, German); add ("add_bass", "Swell Bass", "Special", "Bass", 0.5f, Svf, 0, 0, Bass);
        add ("vowel1", "Vowel Low", "Special", "Shift", 0.5f, Formant, 0); add ("vowel2", "Vowel High", "Special", "Shift", 0.5f, Formant, 1); add ("vowel3", "Vowel Odd", "Special", "Shift", 0.5f, Formant, 2);
        add ("reject", "Band Reject", "Special", "Width", 0.5f, Svf, 0, 0, Reject);
        add ("comb_sat_l", "Rust Comb L", "Special", "Damp", 0.7f, DistComb, 1); add ("comb_sat_b", "Rust Comb B", "Special", "Width", 0.6f, DistComb, 3);
        add ("scream", "Howl Low", "Special", "Howl", 0.4f, Scream, 0); add ("scream_bp", "Howl Band", "Special", "Howl", 0.4f, Scream, 1);
        add ("hornet_lp", "Hornet Low", "Circuit", "Bite", 0.4f, Wasp, Lp); add ("hornet_bp", "Hornet Band", "Circuit", "Bite", 0.4f, Wasp, Bp); add ("hornet_hp", "Hornet High", "Circuit", "Bite", 0.4f, Wasp, Hp); add ("hornet_notch", "Hornet Notch", "Circuit", "Bite", 0.4f, Wasp, Nt);
        add ("dj", "Two-Way", "Circuit", "", 0.5f, Svf, 0, 0, Dj); add ("diffuse", "Diffuse", "Circuit", "Stages", 1, Smear, 1);
        add ("transistor", "Transistor 24", "Circuit", "Sat", 0.4f, Transistor, 4); add ("transistor12", "Transistor 12", "Circuit", "Sat", 0.4f, Transistor, 2);
        add ("acid", "Acid", "Circuit", "Sat", 0.4f, Acid, 4); add ("diode", "Diode", "Circuit", "Sat", 0.4f, Diode, 4); add ("dirty", "Mud", "Circuit", "Dirt", 0.5f, Dirty, 4);
        add ("comb_dual", "Twin Comb", "Circuit", "Ratio", 0.6f, DualComb); add ("poles_mix", "Pole Mix", "Circuit", "Mode", 0, Ladder, 4, 0, Mix); add ("poles_band", "Pole Band", "Circuit", "Mode", 0, Ladder, 4, 0, MixBp);
        add ("drawn", "Drawn", "Drawn", "X", 0.5f, Drawn);
        return l;
    }();
    return list;
}

const int numTypes = int (specs().size());
const Spec* const spec = specs().data(); // the audio thread asks for it several times a step

inline float tanhFast (float x) noexcept { x = clamp (x, -3.0f, 3.0f); const float q = x * x; return x * (27 + q) / (27 + 9 * q); }
inline V sat (V x) noexcept { return { tanhFast (x.l), tanhFast (x.r) }; }
// tanhFast (x) / x
inline float squeeze (float x) noexcept { const float q = std::min (x * x, 9.0f); return (27 + q) / (27 + 9 * q); }
inline float tanhSlope (float x) noexcept { if (std::fabs (x) >= 3) return 0; const float q = x * x, d = 27 + 9 * q; return ((27 + 3 * q) * d - 18 * q * (27 + q)) / (d * d); }
// Uneven saturation, without offset at rest, and which leaves quiet sounds alone. The difference
// tanhFast (x + bias) - tanhFast (bias) is written so that nothing cancels: no offset builds up.
inline float unevenOne (float x, float b, float bb) noexcept { x = clamp (x, -3 - b, 3 - b); const float u = x + b; return x * (1.0f / 9 + (8.0f / 3) * (3 - u * b) / ((3 + u * u) * bb)); }
inline V satUneven (V x, float gain, float b) noexcept
{
    const float bb = 3 + b * b, scale = 1 / (gain * (1.0f / 9 + (8.0f / 3) * (3 - b * b) / (bb * bb)));
    return V (unevenOne (x.l * gain, b, bb), unevenOne (x.r * gain, b, bb)) * scale;
}
// Tangent from 0 to 0.49 pi, right to a few millionths: this one is computed for each step.
inline float tangent (float x) noexcept
{
    const bool high = x > float (kPi) / 4;
    const float y = high ? float (kPi) / 2 - x : x, q = y * y;
    const float t = y * (945 - q * (105 - q)) / (945 - q * (420 - 15 * q)); // continued fraction
    return high ? 1 / t : t;
}
inline V mixV (V a, V b, V t) noexcept { return a + (b - a) * t; }

// Ladder whose poles are at different places: where it oscillates, and with how much feedback.
struct LadderShape
{
    float poles[4], ratio, critical;
    // highPass: corner of a high-pass in the feedback, relative to the frequency where it oscillates.
    LadderShape (float a, float b, float c, float d, double highPass = 0) : poles { a, b, c, d }
    {
        double lo = 0.05, hi = 20;
        for (int i = 0; i < 80; ++i) { const double r = (lo + hi) / 2; double p = -std::atan (highPass); for (float m : poles) p += std::atan (r / m); (p < kPi ? lo : hi) = r; }
        double k = std::sqrt (1 + highPass * highPass);
        for (float m : poles) k *= std::sqrt (1 + lo * lo / (double (m) * m));
        ratio = float (lo); critical = float (k);
    }
};
constexpr float acidCorner = 0.1f; // of the cutoff, 120 Hz at most
const LadderShape even { 1, 1, 1, 1 }, acidShape { 2, 1, 1, 1 }, acidShapeHp { 2, 1, 1, 1, acidCorner }, diodeShape { 1.8f, 1, 0.8f, 0.45f };

const float vowels[3][5][3][2] = { // frequency, level of three formants for A E I O U
    { { { 650, 1 }, { 1080, 0.5f }, { 2650, 0.45f } }, { { 400, 1 }, { 1700, 0.2f }, { 2600, 0.25f } }, { { 290, 1 }, { 1870, 0.18f }, { 2800, 0.13f } }, { { 400, 1 }, { 800, 0.3f }, { 2600, 0.25f } }, { { 350, 1 }, { 600, 0.1f }, { 2700, 0.14f } } },
    { { { 860, 1 }, { 1250, 0.55f }, { 2850, 0.4f } }, { { 530, 1 }, { 1950, 0.35f }, { 2850, 0.3f } }, { { 310, 1 }, { 2550, 0.25f }, { 3150, 0.25f } }, { { 480, 1 }, { 850, 0.4f }, { 2750, 0.2f } }, { { 330, 1 }, { 720, 0.2f }, { 2650, 0.15f } } },
    { { { 240, 1 }, { 1450, 0.7f }, { 3900, 0.5f } }, { { 720, 0.8f }, { 1010, 1 }, { 5200, 0.4f } }, { { 180, 1 }, { 3300, 0.6f }, { 4400, 0.6f } }, { { 900, 1 }, { 2100, 0.6f }, { 2350, 0.6f } }, { { 440, 1 }, { 520, 0.9f }, { 6100, 0.35f } } } };
}

std::shared_ptr<const DrawnFilter> DrawnFilter::make (std::array<std::vector<DrawnElement>, corners> s)
{
    static std::atomic<uint32_t> made { 0 };
    auto d = std::make_shared<DrawnFilter>();
    for (auto& state : s)
    {
        if (state.size() > size_t (most)) state.resize (size_t (most));
        const auto in = [] (float v, float lo, float hi, float otherwise) { return std::isfinite (v) ? clamp (v, lo, hi) : otherwise; };
        for (auto& e : state) e = { clamp (e.kind, 0, int (DrawnElement::Count) - 1), in (e.hz, 20, 20000, 1000), in (e.q, 0.2f, 24, 0.707f), in (e.gain, -24, 24, 0) };
    }
    d->states = std::move (s);
    d->id = ++made;
    return d;
}
const std::vector<std::pair<const char*, std::vector<DrawnElement>>>& DrawnFilter::statePresets()
{
    using E = DrawnElement;
    static const std::vector<std::pair<const char*, std::vector<E>>> all {
        { "Open", {} },
        { "Low-pass 24", { { E::Low, 1000, 0.54f }, { E::Low, 1000, 1.31f } } },
        { "Low-pass with an edge", { { E::Low, 1000, 0.7f }, { E::Low, 1000, 5 } } },
        { "High-pass 24", { { E::High, 1000, 0.54f }, { E::High, 1000, 1.31f } } },
        { "Narrow band", { { E::Band, 1000, 4 }, { E::Band, 1000, 4 } } },
        { "Telephone", { { E::High, 500, 0.9f }, { E::Low, 3000, 0.9f }, { E::Bell, 1700, 2, 9 } } },
        { "Vowel A", { { E::Bell, 700, 7, 18 }, { E::Bell, 1150, 8, 14 }, { E::Bell, 2700, 8, 9 }, { E::Low, 3500, 0.7f } } },
        { "Vowel I", { { E::Bell, 300, 7, 18 }, { E::Bell, 2200, 9, 15 }, { E::Bell, 3000, 9, 12 }, { E::Low, 4500, 0.7f } } },
        { "Vowel O", { { E::Bell, 420, 7, 18 }, { E::Bell, 800, 8, 14 }, { E::Bell, 2600, 8, 4 }, { E::Low, 2600, 0.7f } } },
        { "Vowel U", { { E::Bell, 330, 7, 18 }, { E::Bell, 650, 8, 9 }, { E::Low, 1200, 0.7f } } },
        { "Four notches", { { E::Notch, 350, 1.5f }, { E::Notch, 800, 1.5f }, { E::Notch, 1900, 1.5f }, { E::Notch, 4400, 1.5f } } },
        { "Metal", { { E::Bell, 640, 18, 20 }, { E::Bell, 1510, 20, 18 }, { E::Bell, 2870, 22, 16 }, { E::Bell, 4630, 22, 12 }, { E::High, 300, 0.7f } } },
    };
    return all;
}
const std::vector<std::pair<const char*, std::shared_ptr<const DrawnFilter>>>& DrawnFilter::presets()
{
    static const auto all = []
    {
        const auto state = [] (const char* n) { for (auto& [name, s] : statePresets()) if (std::string (name) == n) return s; return std::vector<DrawnElement>(); };
        const auto four = [&] (const char* a, const char* b, const char* c, const char* d) { return make ({ state (a), state (b), state (c), state (d) }); };
        std::vector<std::pair<const char*, std::shared_ptr<const DrawnFilter>>> v;
        v.push_back ({ "Low, high, band, notches", four ("Low-pass 24", "High-pass 24", "Narrow band", "Four notches") });
        v.push_back ({ "Vowels", four ("Vowel A", "Vowel I", "Vowel O", "Vowel U") });
        v.push_back ({ "Closed to open", four ("Low-pass 24", "Open", "Low-pass with an edge", "Telephone") });
        v.push_back ({ "Bodies", four ("Metal", "Telephone", "Vowel A", "Four notches") });
        return v;
    }();
    return all;
}
std::shared_ptr<const DrawnFilter> DrawnFilter::usual() { return presets()[0].second; }
static const DrawnFilter* const usualDrawn = DrawnFilter::usual().get();

const std::vector<FilterType>& filterTypes()
{
    static const auto t = [] { std::vector<FilterType> v; for (auto& s : specs()) v.push_back (s.type); return v; }();
    return t;
}
int findFilterType (const std::string& id)
{
    for (size_t i = 0; i < specs().size(); ++i) if (id == specs()[i].type.id) return int (i);
    return -1;
}

bool filterVarText (int t, float var, std::string& out)
{
    const auto& sp = specs()[size_t (clamp (t, 0, int (specs().size()) - 1))];
    char s[32];
    if (sp.mode == LowShelf || sp.mode == Bell || sp.mode == HighShelf) std::snprintf (s, sizeof s, "%+.1f dB", double (var * 48 - 24));
    else if (sp.mode == Bass) std::snprintf (s, sizeof s, "%+.1f dB", double (var * 18));
    else if (sp.kernel == Svf && sp.mode == Plain && sp.b >= 16) { const double hz = 20 * same::pow (1000.0, double (var)); std::snprintf (s, sizeof s, hz >= 1000 ? "%.2f kHz" : "%.0f Hz", hz >= 1000 ? hz / 1000 : hz); }
    else if (sp.kernel == DualComb) std::snprintf (s, sizeof s, "%.2f:1", same::pow (4.0, double (var) - 0.5));
    else if (sp.kernel == Smear && sp.a) std::snprintf (s, sizeof s, "%.1f", double (1 + 7 * var));
    else return false;
    for (char& c : s) if (c == ',') c = '.'; // whatever the language of the host
    out = s;
    return true;
}
bool filterVarParse (int t, const std::string& in, float& var)
{
    std::string unit;
    if (! filterVarText (t, 0.5f, unit)) return false;
    char* end = nullptr;
    double v = readNumber (in.c_str(), &end);
    if (end == in.c_str() || ! std::isfinite (v)) return false;
    while (*end == ' ') ++end;
    const auto& sp = specs()[size_t (clamp (t, 0, int (specs().size()) - 1))];
    if (*end == '%') v /= 100;
    else if (sp.mode == Bass) v /= 18;
    else if (sp.mode != Plain) v = (v + 24) / 48;
    else if (sp.kernel == Svf) v = same::log (std::max (v * (*end == 'k' || *end == 'K' ? 1000 : 1), 1.0) / 20) / same::log (1000.0);
    else if (sp.kernel == DualComb) v = same::log (std::max (v, 0.01)) / same::log (4.0) + 0.5;
    else v = (v - 1) / 7;
    var = clamp (float (v), 0.0f, 1.0f);
    return true;
}

// The memory is that of one line down to the lowest cutoff. The types that need more or longer
// lines share it: under `knee`, their cutoff goes down more slowly, to the lowest they can hold.
static constexpr float lowestCutoff = 8;
size_t Filter::memoryNeeded (double rate) { return size_t (rate / double (lowestCutoff) * 1.27 + 64) * 2; } // a high-pass in the loop asks for a longer line
static float lineFrequency (float hz, float share) noexcept
{
    const float lowest = lowestCutoff * share, knee = std::max (40.0f, 1.25f * lowest);
    return hz >= knee ? hz : lowest * same::pow (knee / lowest, same::log (std::max (hz, lowestCutoff) / lowestCutoff) / same::log (knee / lowestCutoff));
}

void Filter::start() noexcept
{
    for (auto& c : cellStates) c[0] = c[1] = 0;
    for (auto& x : s) x = 0;
    // Something for a filter on the edge of oscillation to start from.
    s[0] = 1e-4f;
    sinceCheck = 16;
    head = filled = 0; fresh = true; plain = false; gate = 1; gateStep = 0; type = -1;
    phase[0] = phase[1] = 0;
    random.seed (3);
}

V Filter::read (int which, V delay) const noexcept
{
    const auto one = [&] (float d, int c)
    {
        d = clamp (d, 2.0f, float (length - 4));
        const int i = int (d);
        const float f = d - float (i);
        const auto at = [&] (int back) -> float
        {
            if (back > filled) return 0;
            int p = head - back;
            if (p < 0) p += length;
            return line[size_t (p * lines + which) * 2 + size_t (c)];
        };
        const float a = at (i - 1), b = at (i), e = at (i + 1), g = at (i + 2);
        const float c1 = 0.5f * (e - a), c2 = a - 2.5f * b + 2 * e - 0.5f * g, c3 = 0.5f * (g - a) + 1.5f * (b - e);
        return ((c3 * f + c2) * f + c1) * f + b;
    };
    return { one (delay.l, 0), one (delay.r, 1) };
}

// --- Coefficients at the end of the step
// cutoffOnly: `o` already holds these settings at another cutoff. The usual types then compute no more
// than what follows it: with fast modulation, that is every sample.
void Filter::design (const FilterSettings& p, Coefs& o, bool cutoffOnly) const noexcept
{
    const auto& sp = spec[p.type];
    const bool usual = sp.kernel <= Dirty || (sp.kernel == Svf && sp.mode == Plain && (sp.b == 2 || sp.b == 4));
    cutoffOnly &= usual;
    if (! cutoffOnly) for (auto& c : o.c) c = 0;
    V* c = o.c;
    const float nyquist = float (fs) * 0.49f, res = clamp (p.resonance, 0.0f, 1.0f), var = clamp (p.var, 0.0f, 1.0f);
    const bool same = p.spread == 0;       // left and right: one tangent is enough
    const float down = same ? 1.0f : semitones (-p.spread), up = same ? 1.0f : semitones (p.spread);
    const V f { clamp (p.cutoff * down, 5.0f, nyquist), clamp (p.cutoff * up, 5.0f, nyquist) };
    const auto g1 = [&] (float hz) { return tangent (float (kPi) * std::min (hz, nyquist) / float (fs)); };
    const auto g = [&] (V hz) { const float left = g1 (hz.l); return V (left, hz.r == hz.l ? left : g1 (hz.r)); };
    const auto pole = [&] (float hz) { const float x = g1 (hz); return x / (1 + x); };
    const auto sweep = [] (float x, float lo, float hi) { return lo * same::pow (hi / lo, x); };
    // Answer of a two-pole section: x * m0 + bandpass * m1 + lowpass * m2.
    const auto part = [] (V* m, int which, float k, float r)
    {
        switch (which)
        {
            case Lp: m[0] = 0; m[1] = 0; m[2] = 1; break;
            case Bp: m[0] = 0; m[1] = std::sqrt (1.41421356f * std::max (k, 0.03f)); m[2] = 0; break;
            case Hp: m[0] = 1; m[1] = -k; m[2] = -1; break;
            case Pk: m[0] = 1; m[1] = k * (1 + 7 * r); m[2] = 0; break;
            case Nt: m[0] = 1; m[1] = -k; m[2] = 0; break;
            default: m[0] = 1; m[1] = 0; m[2] = 0; break;
        }
    };
    const auto narrow = [] (int which) { return which == Pk || which == Nt; };
    const auto damping = [] (float r, float open) { return open * (1 - r) - 0.02f * r; }; // below 0: oscillates

    // Divisions done once for the step.
    const auto solve = [&] (int g, int k, int a1, int a3) { c[a1] = V (1) / (V (1) + c[g] * (c[g] + c[k])); c[a3] = c[g] * c[g] * c[a1]; c[g] = c[g] * c[a1]; };
    const auto often = [] (V g, float k) { return V (std::min (1.0f, g.l * k), std::min (1.0f, g.r * k)); };
    const auto sections = [&]
    {
        c[17] = often (c[0], sp.kernel == Wasp ? 6.0f : 14.0f); solve (0, 1, 14, 19);
        if (sp.kernel == Svf) { c[18] = often (c[5], 14); solve (5, 6, 15, 20); }
    };
    if (cutoffOnly && sp.kernel == Svf) { c[0] = c[5] = g (f); sections(); return; }

    switch (sp.kernel)
    {
        case Drawn: break; // designCells()
        case Ladder: case Transistor: case Acid: case Diode: case Dirty:
        {
            const auto& shape = sp.kernel == Acid ? acidShape : sp.kernel == Diode ? diodeShape : even;
            const float corner = std::min (120.0f, acidCorner * p.cutoff), h = sp.kernel == Acid ? corner / std::max (p.cutoff, 5.0f) / acidCorner : 0;
            c[0] = g (f) * (1 / (sp.kernel == Acid ? lerp (shape.ratio, acidShapeHp.ratio, h) : shape.ratio));
            c[1] = (sp.kernel == Acid ? lerp (shape.critical, acidShapeHp.critical, h) : shape.critical) * res * 1.06f;
            c[8] = 1 + c[1].l * 0.35f; // part of the level that the feedback takes away
            if (sp.kernel == Acid) c[9] = pole (corner); // no feedback in the bass
            for (int k = 0; k < 4; ++k) { const V x = c[0] * shape.poles[k]; c[10 + k] = x / (V (1) + x); }
            c[15] = V (1) / (V (1) + c[1] * (V (1) - c[9]) * c[10] * c[11] * c[12] * c[13]);
            if (cutoffOnly) break;
            c[2] = 0.4f + 3.2f * var * var;
            V* w = c + 3; // weights of the input and of the four stages
            if (sp.mode == Mix || sp.mode == MixBp)
            {
                static const float all[2][4][5] = { { { 0, 0, 0, 0, 1 }, { 0, 0, 4, -8, 4 }, { 1, -4, 6, -4, 1 }, { 1, -4, 8, -8, 4 } }, { { 0, 2, -2, 0, 0 }, { 0, 0, 4, -8, 4 }, { 0, 4, -12, 12, -4 }, { 0, 0, 0, 4, -4 } } };
                const float x = var * 3; const int i = std::min (2, int (x));
                const auto& t = all[sp.mode == MixBp];
                for (int k = 0; k < 5; ++k) w[k] = lerp (t[i][k], t[i + 1][k], x - float (i));
                c[2] = 0.7f;
            }
            else w[sp.a] = 1;
            c[14] = V (1) / c[2];
            break;
        }
        case Svf: case Wasp:
        {
            c[0] = g (f); c[5] = c[0];
            c[10] = 0.12f + 2.5f * var * var;
            float k = damping (res, 1.41421356f);
            if (sp.kernel == Wasp) { c[1] = damping (res, 1.6f); part (c + 2, sp.a, c[1].l, res); c[10] = 0.5f + 3 * var; break; }
            switch (sp.mode)
            {
                case Plain:
                    if (sp.b >= 16) // two sections
                    {
                        const float ka = narrow (sp.a) ? lerp (1.41421356f, 0.12f, res) : k, kb = narrow (sp.b - 16) ? lerp (1.41421356f, 0.12f, res) : k;
                        c[1] = ka; c[6] = kb;
                        part (c + 2, sp.a, ka, res); part (c + 7, sp.b - 16, kb, res);
                        const float f2 = sweep (var, 20, 20000);
                        c[5] = g ({ f2 * down, f2 * up });
                        c[10] = 0.12f;
                        break;
                    }
                    if (sp.b == 1) { c[11] = V (pole (f.l), pole (f.r)); c[12] = sp.a == Hp ? 1.0f : 0.0f; c[13] = res * 1.9f; /* 2 would oscillate */ c[10] = 0.5f + 7.5f * var; break; }
                    if (sp.b == 3) { k = damping (res, 1); c[11] = V (pole (f.l), pole (f.r)); c[12] = sp.a == Hp ? 1.0f : 0.0f; }
                    if (sp.b == 4 && (sp.a == Lp || sp.a == Hp)) { c[1] = 1.8477591f; k = damping (res, 0.76536686f); part (c + 2, sp.a, c[1].l, 0); c[6] = k; part (c + 7, sp.a, k, res); break; }
                    if (narrow (sp.a)) k = lerp (1.41421356f, 0.12f, res);
                    c[1] = c[6] = k;
                    part (c + 2, sp.a, k, sp.b == 4 ? res * 0.3f : res); part (c + 7, sp.a, k, res * 0.3f);
                    break;
                case Morph:
                {
                    static const int three[4][3] = { { Lp, Bp, Hp }, { Lp, Pk, Hp }, { Lp, Nt, Hp }, { Bp, Pk, Nt } };
                    V a[3], b[3];
                    const float x = var * 2; const int i = std::min (1, int (x));
                    part (a, three[sp.a][i], k, res); part (b, three[sp.a][i + 1], k, res);
                    c[1] = k;
                    for (int m = 0; m < 3; ++m) c[2 + m] = mixV (a[m], b[m], x - float (i));
                    c[10] = 0.12f;
                    break;
                }
                case LowShelf: case Bell: case HighShelf:
                {
                    const float A = same::pow (10.0f, (var * 48 - 24) / 40), q = 0.5f * same::pow (24.0f, res);
                    c[10] = 0;
                    if (sp.mode == Bell) { k = 1 / (q * A); c[2] = 1; c[3] = k * (A * A - 1); c[4] = 0; }
                    else
                    {
                        k = 1 / std::min (q, 1.5f);
                        c[0] = c[0] * (sp.mode == LowShelf ? 1 / std::sqrt (A) : std::sqrt (A));
                        if (sp.mode == LowShelf) { c[2] = 1; c[3] = k * (A - 1); c[4] = A * A - 1; }
                        else { c[2] = A * A; c[3] = k * (1 - A) * A; c[4] = 1 - A * A; }
                    }
                    c[1] = k;
                    break;
                }
                case Bass: c[1] = k; c[2] = 1; c[3] = 0; c[4] = dbToGain (var * 18) - 1; c[10] = 1.3f; break;
                case Reject: c[1] = 0.05f + 6 * var * var; c[2] = 1; c[3] = -c[1].l; c[4] = 0; c[10] = 0; break;
                case French: c[1] = c[6] = damping (res, 1.2f); c[4] = 1; c[9] = 1; c[6] = 1.6f; c[10] = 0.8f + 5 * var; break;
                case German: c[1] = damping (res, 1.7f); c[4] = 1; c[6] = 1.2f; c[9] = 1; c[5] = g (f * 1.6f); c[10] = 0.4f + 2 * var; break;
                case Dj:
                {
                    // The cutoff knob: left closes the top, right opens the bottom.
                    const float x = same::log (clamp (p.cutoff, 8.0f, 22000.0f) / 8) / same::log (22000.0f / 8);
                    const float lo = sweep (clamp (x * 2, 0.0f, 1.0f), 40, 22000), hi = sweep (clamp (x * 2 - 1, 0.0f, 1.0f), 8, 16000);
                    const float edge = clamp (std::fabs (x - 0.5f) * 12, 0.0f, 1.0f); // nothing at all in the middle
                    c[0] = g ({ lo * down, lo * up }); c[5] = g ({ hi * down, hi * up });
                    c[1] = c[6] = damping (res * 0.97f, 1.41421356f) * edge + 1.41421356f * (1 - edge);
                    part (c + 2, Lp, 0, 0); part (c + 7, Hp, c[6].l, 0);
                    if (x >= 0.5f) { c[2] = 1; c[3] = c[4] = 0; } // the low-pass is out of the way
                    else { c[7] = 1; c[8] = c[9] = 0; }
                    const V a = x < 0.5f ? V (edge) : V (0), b = x >= 0.5f ? V (edge) : V (0);
                    c[2] = mixV (1, c[2], a); c[3] = c[3] * a; c[4] = c[4] * a;
                    c[7] = mixV (1, c[7], b); c[8] = c[8] * b; c[9] = c[9] * b;
                    break;
                }
                default: break;
            }
            break;
        }
        case Comb: case Flange: case DistComb: case DualComb: case Phase: case Cluster: case Smear: case Room:
        {
            // Number of lines times the longest delay, in periods of the cutoff.
            const float share = sp.kernel == Cluster || sp.kernel == Room || sp.kernel == DualComb ? 4.0f : sp.kernel == Smear ? (sp.a ? 16.0f : 8.0f) : 1.0f;
            c[0] = V (float (fs)) / V (lineFrequency (f.l, share), lineFrequency (f.r, share));
            c[1] = res * (sp.kernel == Phase ? 0.95f : 0.985f);
            c[2] = c[3] = 0; // poles of the low-pass and of the high-pass in the loop
            const int kind = sp.kernel == Cluster || sp.kernel == Room ? 1 : sp.kernel == DualComb || sp.kernel == Smear ? 0 : sp.a;
            c[2] = kind == 1 ? pole (sweep (var, 200, 22000)) : kind == 3 ? pole (std::min (22000.0f, 1000 * same::pow (22.0f, var))) : 1.0f;
            c[3] = kind == 2 ? pole (sweep (var, 5, 8000)) : kind == 3 ? pole (1000 * same::pow (0.005f, var)) : 0.0f;
            if (sp.kernel == Phase) { const V x = g (f); c[0] = (x - 1) / (x + 1); }
            if (sp.kernel == DualComb) c[4] = same::pow (4.0f, var - 0.5f);
            if (sp.kernel == Smear) { c[1] = 0.3f + 0.55f * res; c[4] = sp.a ? 0.0f : var; c[5] = sp.a ? 1 + 7 * var : 8.0f; if (sp.a) c[0] = c[0] * 2; }
            if (sp.kernel == Room) c[1] = 0.98f * std::sqrt (res);
            if (sp.kernel == DistComb) c[5] = 1 + 5 * res;
            if (sp.kernel == Comb || sp.kernel == Flange || sp.kernel == DistComb)
            {
                // The filter of the loop has a delay of its own: taken off the line, so that the comb stays in tune.
                const auto trim = [&] (float period)
                {
                    const std::complex<float> z = std::polar (1.0f, -6.2831853f / period), low = c[2].l / (1.0f - (1 - c[2].l) * z);
                    return std::max (2.0f, period + std::arg (low * (1.0f - c[3].l / (1.0f - (1 - c[3].l) * z))) * period / 6.2831853f);
                };
                const float left = trim (c[0].l);
                c[0] = V (left, c[0].r == c[0].l ? left : trim (c[0].r));
            }
            break;
        }
        case Ring: case Ring2: case Hold: case Hold2:
            c[0] = f / V (float (fs)); c[1] = res; c[2] = var;
            break;
        case Formant:
        {
            const float x = clamp (same::log (clamp (p.cutoff, 20.0f, 20000.0f) / 20) / same::log (1000.0f), 0.0f, 1.0f) * 4, shift = same::exp2 ((var - 0.5f) * 3);
            const int i = std::min (3, int (x));
            for (int k = 0; k < 3; ++k)
            {
                const auto &a = vowels[sp.a][i][k], &b = vowels[sp.a][i + 1][k];
                const float hz = a[0] * same::pow (b[0] / a[0], x - float (i)) * shift;
                c[k] = g ({ hz * down, hz * up });
                c[3 + k] = lerp (0.35f, 0.03f, res);
                c[6 + k] = lerp (a[1], b[1], x - float (i)) * lerp (0.7f, 0.35f, res);
            }
            break;
        }
        case Scream:
            c[0] = g (f); c[1] = damping (res * 0.9f, 1.4f); c[2] = 1.6f * var * var * var; c[3] = 1 + 7 * var;
            c[18] = V (pole (f.l * 0.1f), pole (f.r * 0.1f));
            part (c + 4, sp.a ? Bp : Lp, c[1].l, 0);
            break;
    }
    if (sp.kernel == Svf || sp.kernel == Wasp || sp.kernel == Scream) sections();
    if (sp.kernel == Svf) c[16] = c[10].l > 0 ? V (1) / c[10] : V (1);
    if (sp.kernel == Formant) for (int i = 0; i < 3; ++i) solve (i, 3 + i, 14 + i, 17 + i);
}

void Filter::step (const FilterSettings& p, int n) noexcept
{
    const int t = clamp (p.type, 0, numTypes - 1);
    if (t != type && (type < 0 || gate <= 0))
    {
        gate = type < 0 ? 1.0f : 0.0f;
        type = t;
        const auto k = spec[t].kernel;
        for (auto& x : s) x = 0;
        s[0] = 1e-4f;
        split (k == Cluster || k == Room ? 4 : k == DualComb ? 2 : k == Smear ? 8 : 1);
        phase[0] = phase[1] = 0;
        for (auto& c : cellStates) c[0] = c[1] = 0;
        fresh = true;
    }
    // Another type is wanted: this one goes silent first, within 3 ms.
    gateStep = float (t != type ? -1 : 1) / float (fs * 0.003);
    FilterSettings q = p;
    q.type = type;
    const bool drawn = spec[type].kernel == Drawn;
    if (! drawn) q.drawn = nullptr;
    else if (! q.drawn) q.drawn = usualDrawn;
    q.drawnId = q.drawn ? q.drawn->id : 0;
    const bool same = settled && ! fresh && q == designed;
    // A step of a sample or two is not worth interpolating.
    const float w = 1.0f / float (std::max (1, n));
    if (ramping || ! same)
    {
        designed.cutoff = q.cutoff; // compared without it
        const bool cutoffOnly = settled && ! fresh && ! ramping && q == designed;
        ramping = ! fresh && ! same && n > 4;
        if (ramping)
        {
            Coefs to;
            if (cutoffOnly) to = now;
            design (q, to, cutoffOnly);
            for (int i = 0; i < numCoefs; ++i) delta.c[i] = (to.c[i] - now.c[i]) * w;
        }
        else design (q, now, cutoffOnly);
    }
    if (drawn && (! same || cellsMove))
    {
        Cell to[DrawnFilter::most];
        int used = 0;
        designCells (q, to, used);
        const bool jump = fresh;
        for (int i = jump ? 0 : numCells; i < used; ++i) { cells[i].c[0] = to[i].c[0]; cells[i].c[1] = to[i].c[1]; cells[i].c[2] = to[i].c[2]; cells[i].c[3] = 1; cells[i].c[4] = cells[i].c[5] = 0; cellStates[i][0] = cellStates[i][1] = 0; } // comes in from nothing
        for (int i = used; i < numCells; ++i) { to[i] = cells[i]; to[i].c[3] = 1; to[i].c[4] = to[i].c[5] = 0; }
        const bool gone = same && used < numCells; // it went to nothing during the step before
        if (gone || jump) numCells = used; else numCells = std::max (numCells, used);
        cellsMove = ! jump && ! same;
        for (int i = 0; i < numCells; ++i)
            for (int k = 0; k < 6; ++k)
                if (cellsMove) cellSteps[i].c[k] = (to[i].c[k] - cells[i].c[k]) * w; else cells[i].c[k] = to[i].c[k];
    }
    designed = q; settled = true;
    const bool nothing = p.drive <= 0 && ! p.clean && p.mix >= 1 && p.level == 1 && t == type;
    if (! (plain && nothing))
    {
    const float d = clamp (p.drive, 0.0f, 1.0f);
    if (d != driveOf) { driveOf = d; preOf = dbToGain (36 * d); louderOf = dbToGain (24 * d); }
    const V toPre = preOf, toLouder = p.clean || fresh ? louderOf : std::min (louder.l, louderOf), /* no burst while it is being left */ toWet = clamp (p.mix, 0.0f, 1.0f), toGain = p.level;
    const float toDrive = std::min (1.0f, d * 8);
    if (fresh) { pre = toPre; louder = toLouder; cleanly = p.clean ? 1.0f : 0.0f; wet = toWet; gain = toGain; drive = toDrive; fresh = false; }
    dpre = (toPre - pre) * w; dwet = (toWet - wet) * w; dgain = (toGain - gain) * w; ddrive = (toDrive - drive) * w;
    dlouder = (toLouder - louder) * w;
    cleanStep = float (p.clean ? 1 : -1) / float (fs * 0.005);
    const auto one = [] (float x) { return std::fabs (x - 1) < 1e-6f; };
    plain = nothing && one (pre.l) && one (wet.l) && one (gain.l) && drive < 1e-6f && cleanly <= 0 && gate >= 1;
    if (plain) { pre = wet = gain = 1; drive = 0; }
    }
    // Never carries on with a broken state.
    // Steps of a sample or two: now and then is enough.
    if ((sinceCheck += n) >= 16)
    {
        sinceCheck = 0;
        for (auto& x : s) if (! (std::fabs (x.l) < 1e6f && std::fabs (x.r) < 1e6f)) { for (auto& y : s) y = 0; filled = 0; break; }
        for (int i = 0; i < numCells; ++i) for (auto& x : cellStates[i]) if (! (std::fabs (x.l) < 1e6f && std::fabs (x.r) < 1e6f)) { for (auto& c : cellStates) c[0] = c[1] = 0; break; }
    }
}

template <class Tick>
void Filter::loop (float* l, float* r, int n, Tick&& tick) noexcept
{
    if (ramping) run<true> (l, r, n, tick); else run<false> (l, r, n, tick);
}

template <bool Ramp, class Tick>
void Filter::run (float* l, float* r, int n, Tick&& tick) noexcept
{
    std::conditional_t<Ramp, Coefs, const Coefs&> c = now;
    if (plain)
    {
        for (int i = 0; i < n; ++i)
        {
            if constexpr (Ramp) for (int k = 0; k < numCoefs; ++k) c.c[k] += delta.c[k];
            V y;
            if constexpr (std::is_invocable_v<Tick, Filter&, const V*, V>) y = tick (*this, c.c, V (l[i], r[i])); else y = tick (c.c, V (l[i], r[i]));
            l[i] = y.l; r[i] = y.r;
        }
        if constexpr (Ramp) now = c;
        return;
    }
    V p = pre, w = wet, a = gain, more = louder;
    float d = drive;
    const bool fading = gate < 1 || gateStep < 0;
    float open = gate, cl = cleanly;
    for (int i = 0; i < n; ++i)
    {
        if constexpr (Ramp) for (int k = 0; k < numCoefs; ++k) c.c[k] += delta.c[k];
        p += dpre; more += dlouder; w += dwet; a += dgain; d += ddrive;
        const V x { l[i], r[i] };
        V u = x * p;
        if (d > 0) // compensated so that the level rises much less than the drive
        {
            const float comp = 1 / std::sqrt (std::max (1.0f, p.l));
            u = mixV (x, sat (u) * comp, d);
        }
        cl = clamp (cl + cleanStep, 0.0f, 1.0f);
        if (cl > 0) u = mixV (u, x * more, cl * cl * (3 - 2 * cl));
        float g = 1;
        if (fading) { open = clamp (open + gateStep, 0.0f, 1.0f); g = open * open * (3 - 2 * open); u = u * g; } // the input too: a delay would repeat its sudden start
        V wetSound;
        if constexpr (std::is_invocable_v<Tick, Filter&, const V*, V>) wetSound = tick (*this, c.c, u) * g; else wetSound = tick (c.c, u) * g;
        const V y = mixV (x, wetSound, w) * a;
        l[i] = y.l; r[i] = y.r;
    }
    if constexpr (Ramp) now = c;
    pre = p; wet = w; gain = a; drive = d; gate = open; louder = more; cleanly = cl;
}

// Between the four corners: frequencies and widths on a logarithmic scale, what each section gives in a straight line.
void Filter::designCells (const FilterSettings& p, Cell* to, int& used) const noexcept
{
    const auto& d = *p.drawn;
    const float x = clamp (p.var, 0.0f, 1.0f), y = clamp (p.y, 0.0f, 1.0f), w[] = { (1 - x) * (1 - y), x * (1 - y), (1 - x) * y, x * y };
    used = 0;
    for (auto& s : d.states) used = std::max (used, std::min (DrawnFilter::most, int (s.size())));
    const float move = same::log2 (std::max (p.cutoff, 1.0f) / 1000), sharp = 4 * clamp (p.resonance, 0.0f, 1.0f);
    for (int i = 0; i < used; ++i)
    {
        const DrawnElement* first = nullptr;
        for (auto& s : d.states) if (! first && i < int (s.size())) first = &s[size_t (i)];
        float hz = 0, wide = 0, in = 0, band = 0, low = 0;
        for (int c = 0; c < DrawnFilter::corners; ++c)
        {
            // Where a corner has no such element, the section is there but does nothing.
            const auto& s = d.states[size_t (c)];
            const bool there = i < int (s.size());
            const auto& e = there ? s[size_t (i)] : *first;
            const float A = e.kind == DrawnElement::Bell ? same::pow (10.0f, e.gain / 40) : 1.0f;
            hz += w[c] * same::log2 (e.hz); wide -= w[c] * same::log2 (e.q * A);
            const int kind = there ? e.kind : -1;
            in += w[c] * (kind == DrawnElement::Low || kind == DrawnElement::Band ? 0.0f : 1.0f);
            band += w[c] * (kind == DrawnElement::Band ? 1.0f : kind == DrawnElement::High || kind == DrawnElement::Notch ? -1.0f : kind == DrawnElement::Bell ? A * A - 1 : 0.0f);
            low += w[c] * (kind == DrawnElement::Low ? 1.0f : kind == DrawnElement::High ? -1.0f : 0.0f);
        }
        const float k = same::exp2 (wide - sharp), at = same::exp2 (hz + move);
        const auto g = [&] (float semis) { return tangent (float (kPi) * clamp (at * (semis == 0 ? 1.0f : semitones (semis)), 5.0f, float (fs) * 0.49f) / float (fs)); };
        const V t { g (-p.spread), g (p.spread) };
        V* c = to[i].c;
        c[0] = V (1) / (V (1) + t * (t + V (k))); c[1] = t * c[0]; c[2] = t * c[1];
        c[3] = in; c[4] = band * k; c[5] = low;
    }
}

void Filter::render (float* l, float* r, int n) noexcept
{
    if (type < 0) return;
    const auto& sp = spec[type];
    // Two-pole section without delay in its loop. The band-pass state saturates.
    // a1, a2, a3: 1, g and g squared, over 1 + g (g + k). Going from one stable set to another in a
    // straight line stays stable, however far they are. often: share of the saturation for each sample.
    const auto section = [] (V x, V a1, V a2, V a3, float hard, V inverse, V often, V& s1, V& s2, V& bp, V& lp)
    {
        const V v = x - s2;
        bp = s1 * a1 + v * a2;
        lp = s2 + s1 * a2 + v * a3;
        s1 = bp + bp - s1;
        // As much for each turn of the resonance, whatever the cutoff: otherwise low notes go flat.
        if (hard > 0) s1 = mixV (s1, sat (s1 * hard) * inverse, often);
        s2 = lp + lp - s2;
    };
    // The kind is known when it is compiled: nothing is asked again for each sample.
    const auto ladder = [&] (auto fixed)
    {
        using Fixed = decltype (fixed);
        loop (l, r, n, [] (Filter& self, const V* c, V x)
        {
            constexpr int kind = Fixed::value; // in here: MSVC does not see it from outside
            auto& s = self.s;
            V G[4], S = 0;
            for (int i = 0; i < 4; ++i)
            {
                G[i] = c[10 + i];
                S = S * G[i] + s[i] * (V (1) - G[i]);
            }
            // What each stage saturates by, from where the one before it stands: all at once, instead of
            // each waiting for the previous one. The input is truly saturated, so all of it stays bounded.
            V h[3];
            if (kind == Acid || kind == Transistor)
                for (int i = 0; i < 3; ++i) { const V q = s[i] * c[2] * 0.6f; h[i] = V (squeeze (q.l), squeeze (q.r)); }
            // The feedback, solved with its high-pass if there is one.
            V k = c[1], fb = S;
            if (kind == Acid) { k = k * (V (1) - c[9]); fb = S - s[5]; }
            V u = (x * c[8] - k * fb) * c[15];
            u = kind == Dirty ? satUneven (u, c[2].l, 0.35f) : sat (u * c[2]) * c[14];
            V y = c[3] * u, z = u;
            for (int i = 0; i < 4; ++i)
            {
                if (kind != Ladder && i > 0) z = kind == Dirty || kind == Diode ? satUneven (z, c[2].l * 0.7f, 0.1f) : z * h[i - 1];
                const V v = (z - s[i]) * G[i];
                z = v + s[i];
                s[i] = z + v;
                y += c[4 + i] * z;
            }
            if (kind == Acid) { const V v = (z - s[5]) * c[9]; s[5] += v + v; }
            return y;
        });
    };
    // Filter in the loop of combs, flangers and phasers.
    const auto damp = [&] (V x, const V* c, V& a, V& b) { a += (x - a) * c[2]; b += (a - b) * c[3]; return a - b; };

    switch (sp.kernel)
    {
        case Ladder: ladder (std::integral_constant<int, Ladder>()); break;
        case Transistor: ladder (std::integral_constant<int, Transistor>()); break;
        case Acid: ladder (std::integral_constant<int, Acid>()); break;
        case Diode: ladder (std::integral_constant<int, Diode>()); break;
        case Dirty: ladder (std::integral_constant<int, Dirty>()); break;
        case Svf:
        {
            const bool one = sp.mode == Plain && sp.b == 1, extra = sp.mode == Plain && sp.b == 3;
            const bool two = (sp.mode == Plain && (sp.b >= 16 || sp.b == 4)) || sp.mode == French || sp.mode == German || sp.mode == Dj;
            loop (l, r, n, [&] (const V* c, V x)
            {
                if (one || extra)
                {
                    // Even a single pole gets something from the resonance: feedback from the band around it.
                    V in = x;
                    if (one)
                    {
                        const V a = V (1) - c[11], slope = c[13] * a;
                        const V low = (c[11] * (x - slope * s[6]) + a * s[4]) / (V (1) - c[11] * slope), band = a * (low - s[6]);
                        in += sat (band * c[10]) * c[16] * c[13];
                    }
                    const V v = (in - s[4]) * c[11], low = v + s[4];
                    s[4] = low + v;
                    if (one) { const V up = (low - s[6]) * c[11]; s[6] += up + up; }
                    x = mixV (low, in - low, c[12]);
                    if (one) return x;
                }
                V bp, lp;
                section (x, c[14], c[0], c[19], c[10].l, c[16], c[17], s[0], s[1], bp, lp);
                x = c[2] * x + c[3] * bp + c[4] * lp;
                if (! two) return x;
                section (x, c[15], c[5], c[20], c[10].l, c[16], c[18], s[2], s[3], bp, lp);
                return c[7] * x + c[8] * bp + c[9] * lp;
            });
            break;
        }
        case Wasp:
            loop (l, r, n, [&] (const V* c, V x)
            {
                V bp, lp;
                section (x, c[14], c[0], c[19], 0, 0, 0, s[0], s[1], bp, lp);
                // Integrators made of logic gates: both saturate, and not evenly.
                const auto gate = [&] (V v) { return satUneven (v, c[10].l, 0.25f); };
                const V often = c[17];
                s[0] = mixV (s[0], gate (s[0]), often); s[1] = mixV (s[1], gate (s[1]), often);
                return c[2] * x + c[3] * bp + c[4] * lp;
            });
            break;
        case Comb: case Flange: case DistComb:
            loop (l, r, n, [&] (const V* c, V x)
            {
                const V d = read (0, c[0]), f = damp (d, c, s[1], s[2]);
                V w = x + f * c[1];
                if (sp.kernel == DistComb) // less than 1 for quiet sounds: it growls but always dies away
                {
                    w = sat (w * c[5]) / c[5];
                    write (0, w); advance();
                    return w * c[5] / (V (0.4f) + c[5] * 0.6f);
                }
                write (0, w); advance();
                if (sp.kernel == Flange) return (x + d) * V (0.5f);
                return w * (V (1) - c[1] * 0.45f);
            });
            break;
        case DualComb:
            loop (l, r, n, [&] (const V* c, V x)
            {
                const V a = x + read (0, c[0]) * c[1], b = x + read (1, c[0] / c[4]) * c[1];
                write (0, a); write (1, b); advance();
                return (a + b) * (V (0.6f) - c[1] * 0.3f);
            });
            break;
        case Phase:
            loop (l, r, n, [&] (const V* c, V x)
            {
                // The feedback goes through its filter and the eight sections within the sample.
                V S = 0, all = 1;
                // All-pass sections written as rotations: they never add energy, however fast they move.
                const V turn { std::sqrt (std::max (0.0f, 1 - c[0].l * c[0].l)), std::sqrt (std::max (0.0f, 1 - c[0].r * c[0].r)) };
                for (int i = 0; i < 8; ++i) { S = c[0] * S + turn * s[4 + i]; all = all * c[0]; }
                const V P = (V (1) - c[3]) * c[2], Q = (V (1) - c[3]) * ((V (1) - c[2]) * s[1] - s[3]);
                const V out = (all * (x + c[1] * Q) + S) / (V (1) - all * c[1] * P);
                V y = x + c[1] * (P * out + Q);
                for (int i = 0; i < 8; ++i) { const V o = c[0] * y + turn * s[4 + i]; s[4 + i] = turn * y - c[0] * s[4 + i]; y = o; }
                damp (y, c, s[1], s[3]);
                return (x + y) * V (0.5f);
            });
            break;
        case Cluster:
            loop (l, r, n, [&] (const V* c, V x)
            {
                static const float ratio[4] = { 1, 1.335f, 1.498f, 2.003f };
                V y = 0;
                for (int i = 0; i < 4; ++i) { V d = read (i, c[0] / ratio[i]); s[1 + i] += (d - s[1 + i]) * c[2]; const V w = x + s[1 + i] * c[1]; write (i, w); y += w; }
                advance();
                return y * (V (0.4f) - c[1] * 0.2f);
            });
            break;
        case Smear:
            loop (l, r, n, [&] (const V* c, V x)
            {
                static const float ratio[8] = { 1, 0.77f, 0.61f, 0.47f, 0.39f, 0.29f, 0.23f, 0.17f };
                V y = x;
                for (int i = 0; i < 8; ++i)
                {
                    const V d = read (i, c[0] * ratio[i]), w = y + d * c[1];
                    write (i, w);
                    y = mixV (y, d - w * c[1], clamp (c[5].l - float (i), 0.0f, 1.0f));
                }
                advance();
                return mixV (y, x, c[4]);
            });
            break;
        case Room:
            loop (l, r, n, [&] (const V* c, V x)
            {
                static const float ratio[4] = { 1, 0.8537f, 0.7219f, 0.6173f };
                V d[4], sum = 0;
                for (int i = 0; i < 4; ++i) { d[i] = read (i, c[0] * ratio[i]); s[1 + i] += (d[i] - s[1 + i]) * c[2]; d[i] = s[1 + i]; sum += d[i]; }
                for (int i = 0; i < 4; ++i) write (i, x + (d[i] - sum * V (0.5f)) * c[1]);
                advance();
                return (sum * V (0.45f) + x * V (0.35f));
            });
            break;
        case Ring: case Ring2:
            loop (l, r, n, [&] (const V* c, V x)
            {
                V m;
                for (int k = 0; k < 2; ++k)
                {
                    float& f = phase[k];
                    f += k ? c[0].r : c[0].l;
                    f -= std::floor (f);
                    float y = std::sin (f * 6.2831853f);
                    if (sp.kernel == Ring) y = lerp (y, tanhFast (y * 6), c[1].l); // towards a square
                    else { float& e = k ? s[2].r : s[2].l; e += (k ? c[0].r : c[0].l) * (1 + c[1].l); e -= std::floor (e); y *= std::sin (e * 6.2831853f) * 1.4f; }
                    (k ? m.r : m.l) = y;
                }
                return mixV (x * m, x, c[2]);
            });
            break;
        case Hold: case Hold2:
            loop (l, r, n, [&] (const V* c, V x)
            {
                for (int k = 0; k < 2; ++k)
                {
                    float& f = phase[k];
                    f += (k ? c[0].r : c[0].l) * (1 + c[1].l * (k ? s[4].r : s[4].l));
                    if (f >= 1) { f -= std::floor (f); (k ? s[3].r : s[3].l) = k ? s[2].r : s[2].l; (k ? s[2].r : s[2].l) = k ? x.r : x.l; (k ? s[4].r : s[4].l) = random.bi() * 0.9f; }
                }
                const V y = sp.kernel == Hold ? s[2] : mixV (s[3], s[2], V (phase[0], phase[1]));
                return mixV (y, x, c[2]);
            });
            break;
        case Formant:
            loop (l, r, n, [&] (const V* c, V x)
            {
                V y = 0, bp, lp;
                for (int i = 0; i < 3; ++i) { section (x, c[14 + i], c[i], c[17 + i], 0, 0, 0, s[i * 2], s[i * 2 + 1], bp, lp); y += bp * c[6 + i]; }
                return y;
            });
            break;
        case Drawn:
            loop (l, r, n, [&] (const V*, V x)
            {
                for (int i = 0; i < numCells; ++i)
                {
                    V* c = cells[i].c;
                    if (cellsMove) for (int k = 0; k < 6; ++k) c[k] += cellSteps[i].c[k];
                    V &s1 = cellStates[i][0], &s2 = cellStates[i][1];
                    const V v = x - s2, bp = s1 * c[0] + v * c[1], lp = s2 + s1 * c[1] + v * c[2];
                    s1 = bp + bp - s1; s2 = lp + lp - s2;
                    x = x * c[3] + bp * c[4] + lp * c[5];
                }
                return x;
            });
            break;
        case Scream:
            loop (l, r, n, [&] (const V* c, V x)
            {
                V bp, lp;
                // What is fed back depends on the band it makes: two steps of Newton, from the last sample.
                const V v = x - s[1], still = s[0] * c[14] + v * c[0];
                V b = s[4];
                for (int i = 0; i < 2; ++i)
                {
                    const V u = (b - s[5]) * c[3], h = c[0] * c[2];
                    const V slope { std::max (0.3f, 1 - h.l * c[3].l * tanhSlope (u.l)), std::max (0.3f, 1 - h.r * c[3].r * tanhSlope (u.r)) };
                    b = b - (b - still - h * sat (u)) / slope;
                }
                section (x + sat ((b - s[5]) * c[3]) * c[2], c[14], c[0], c[19], 0.5f, 2, c[17], s[0], s[1], bp, lp);
                s[5] += (bp - s[5]) * c[18]; // no feedback of the bass
                s[4] = bp;
                return (c[4] * x + c[5] * bp + c[6] * lp) * (V (1) - c[2] * 0.2f);
            });
            break;
    }
}

void filterResponse (const FilterSettings& p, double rate, const float* freq, float* db, int count, float* right, int most)
{
    // As long as it takes for the answer to die away: low cutoffs ring for long.
    constexpr int part = 1024;
    const int least = std::min (most, int (3 * rate / double (std::max (p.cutoff, 8.0f))));
    std::vector<float> memory (Filter::memoryNeeded (rate)), l (size_t (most), 0.0f), r (size_t (most), 0.0f);
    Filter f;
    f.prepare (rate, memory.data(), memory.size());
    f.step (p, part);
    f.s[0] = 0; // what an oscillation starts from would show in the lowest values
    constexpr float hit = 1e-5f; // small: the answer, not the saturation
    l[0] = r[0] = hit;
    int size = 0;
    for (float loud = hit; size < most && (size < least || loud > hit * 1e-5f);)
    {
        f.render (l.data() + size, r.data() + size, part);
        loud = 0;
        for (int k = size; k < size + part; ++k) loud = std::max ({ loud, std::fabs (l[size_t (k)]), std::fabs (r[size_t (k)]) });
        size += part;
    }
    for (int i = 0; i < count; ++i)
    {
        std::complex<double> sum = 0, other = 0, z = 1;
        const auto turn = std::polar (1.0, -2 * kPi * double (freq[i]) / rate);
        for (int k = 0; k < size; ++k) { sum += double (l[size_t (k)]) * z; other += double (r[size_t (k)]) * z; z *= turn; }
        db[i] = gainToDb (float (std::abs (sum)) / hit);
        if (right) right[i] = gainToDb (float (std::abs (other)) / hit);
    }
}
}
