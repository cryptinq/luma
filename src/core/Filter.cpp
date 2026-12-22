#include "core/Filter.h"
#include "core/Fft.h"
#include <complex>

namespace houle
{
namespace
{
enum Kernel { Ladder, Transistor, Acid, Diode, Dirty, Svf, Wasp, Comb, Flange, DistComb, DualComb, Phase, Cluster, Smear, Room, Ring, Ring2, Hold, Hold2, Formant, Scream };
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
        add ("ladder_lp6", "Tide LP 6", "Ladder", "SAT", 0.25f, Ladder, 1); add ("ladder_lp12", "Tide LP 12", "Ladder", "SAT", 0.25f, Ladder, 2);
        add ("ladder_lp18", "Tide LP 18", "Ladder", "SAT", 0.25f, Ladder, 3); add ("ladder_lp24", "Tide LP 24", "Ladder", "SAT", 0.25f, Ladder, 4);
        // a: answer, b: poles
        add ("lp6", "Low 6", "Clean", "SAT", 0, Svf, Lp, 1); add ("lp12", "Low 12", "Clean", "SAT", 0, Svf, Lp, 2); add ("lp18", "Low 18", "Clean", "SAT", 0, Svf, Lp, 3); add ("lp24", "Low 24", "Clean", "SAT", 0, Svf, Lp, 4);
        add ("hp6", "High 6", "Clean", "SAT", 0, Svf, Hp, 1); add ("hp12", "High 12", "Clean", "SAT", 0, Svf, Hp, 2); add ("hp18", "High 18", "Clean", "SAT", 0, Svf, Hp, 3); add ("hp24", "High 24", "Clean", "SAT", 0, Svf, Hp, 4);
        add ("bp12", "Band 12", "Clean", "SAT", 0, Svf, Bp, 2); add ("bp24", "Band 24", "Clean", "SAT", 0, Svf, Bp, 4);
        add ("peak12", "Peak 12", "Clean", "SAT", 0, Svf, Pk, 2); add ("peak24", "Peak 24", "Clean", "SAT", 0, Svf, Pk, 4);
        add ("notch12", "Notch 12", "Clean", "SAT", 0, Svf, Nt, 2); add ("notch24", "Notch 24", "Clean", "SAT", 0, Svf, Nt, 4);
        // a, b: the two sections. b + 16: the second one has its own frequency
        const auto two = [&] (const char* id, const char* name, int a, int b) { add (id, name, "Dual", "FREQ 2", 0.6f, Svf, a, b + 16); };
        two ("lp_hp", "Low + High", Lp, Hp); two ("lp_bp", "Low + Band", Lp, Bp); two ("lp_peak", "Low + Peak", Lp, Pk); two ("lp_notch", "Low + Notch", Lp, Nt);
        two ("hp_bp", "High + Band", Hp, Bp); two ("hp_peak", "High + Peak", Hp, Pk); two ("hp_notch", "High + Notch", Hp, Nt);
        two ("bp_peak", "Band + Peak", Bp, Pk); two ("bp_notch", "Band + Notch", Bp, Nt); two ("peak_peak", "Peak + Peak", Pk, Pk); two ("peak_notch", "Peak + Notch", Pk, Nt); two ("notch_notch", "Notch + Notch", Nt, Nt);
        // a: which three
        add ("morph_lbh", "Low > Band > High", "Morph", "MORPH", 0, Svf, 0, 0, Morph); add ("morph_lph", "Low > Peak > High", "Morph", "MORPH", 0, Svf, 1, 0, Morph);
        add ("morph_lnh", "Low > Notch > High", "Morph", "MORPH", 0, Svf, 2, 0, Morph); add ("morph_bpn", "Band > Peak > Notch", "Morph", "MORPH", 0, Svf, 3, 0, Morph);
        // a: what filters the feedback. 1 low-pass, 2 high-pass, 3 both
        add ("comb_l", "Comb L", "Comb", "DAMP", 0.8f, Comb, 1); add ("comb_h", "Comb H", "Comb", "CUT", 0.1f, Comb, 2); add ("comb_hl", "Comb HL", "Comb", "WIDTH", 0.8f, Comb, 3);
        add ("flange_l", "Flange L", "Flanger", "DAMP", 0.8f, Flange, 1); add ("flange_h", "Flange H", "Flanger", "CUT", 0.1f, Flange, 2); add ("flange_hl", "Flange HL", "Flanger", "WIDTH", 0.8f, Flange, 3);
        add ("phase_l", "Phase L", "Phaser", "DAMP", 0.8f, Phase, 1); add ("phase_h", "Phase H", "Phaser", "CUT", 0.1f, Phase, 2); add ("phase_hl", "Phase HL", "Phaser", "WIDTH", 0.8f, Phase, 3);
        add ("low_shelf", "Low Shelf", "EQ", "GAIN", 0.75f, Svf, 0, 0, LowShelf); add ("bell", "Bell", "EQ", "GAIN", 0.75f, Svf, 0, 0, Bell); add ("high_shelf", "High Shelf", "EQ", "GAIN", 0.75f, Svf, 0, 0, HighShelf);
        add ("ring", "Ring", "Special", "DRY", 0, Ring); add ("ring2", "Ring Pair", "Special", "DRY", 0, Ring2);
        add ("hold", "Hold", "Special", "DRY", 0, Hold); add ("hold2", "Hold Soft", "Special", "DRY", 0, Hold2);
        add ("combs", "Comb Cluster", "Special", "DAMP", 0.6f, Cluster); add ("allpasses", "Smear", "Special", "DRY", 0, Smear); add ("room", "Room", "Special", "DAMP", 0.5f, Room);
        add ("low_sat", "Velvet Low", "Special", "SAT", 0.6f, Svf, 0, 0, French); add ("low_bite", "Blade Low", "Special", "SAT", 0.4f, Svf, 0, 0, German); add ("add_bass", "Swell Bass", "Special", "BASS", 0.5f, Svf, 0, 0, Bass);
        add ("vowel1", "Vowel Low", "Special", "SHIFT", 0.5f, Formant, 0); add ("vowel2", "Vowel High", "Special", "SHIFT", 0.5f, Formant, 1); add ("vowel3", "Vowel Odd", "Special", "SHIFT", 0.5f, Formant, 2);
        add ("reject", "Band Reject", "Special", "WIDTH", 0.5f, Svf, 0, 0, Reject);
        add ("comb_sat_l", "Rust Comb L", "Special", "DAMP", 0.7f, DistComb, 1); add ("comb_sat_b", "Rust Comb B", "Special", "WIDTH", 0.6f, DistComb, 3);
        add ("scream", "Howl Low", "Special", "HOWL", 0.4f, Scream, 0); add ("scream_bp", "Howl Band", "Special", "HOWL", 0.4f, Scream, 1);
        add ("hornet_lp", "Hornet Low", "Circuit", "BITE", 0.4f, Wasp, Lp); add ("hornet_bp", "Hornet Band", "Circuit", "BITE", 0.4f, Wasp, Bp); add ("hornet_hp", "Hornet High", "Circuit", "BITE", 0.4f, Wasp, Hp); add ("hornet_notch", "Hornet Notch", "Circuit", "BITE", 0.4f, Wasp, Nt);
        add ("dj", "Two-Way", "Circuit", "", 0.5f, Svf, 0, 0, Dj); add ("diffuse", "Diffuse", "Circuit", "STAGES", 1, Smear, 1);
        add ("transistor", "Transistor 24", "Circuit", "SAT", 0.4f, Transistor, 4); add ("transistor12", "Transistor 12", "Circuit", "SAT", 0.4f, Transistor, 2);
        add ("acid", "Acid", "Circuit", "SAT", 0.4f, Acid, 4); add ("diode", "Diode", "Circuit", "SAT", 0.4f, Diode, 4); add ("dirty", "Mud", "Circuit", "DIRT", 0.5f, Dirty, 4);
        add ("comb_dual", "Twin Comb", "Circuit", "RATIO", 0.6f, DualComb); add ("poles_mix", "Pole Mix", "Circuit", "MODE", 0, Ladder, 4, 0, Mix); add ("poles_band", "Pole Band", "Circuit", "MODE", 0, Ladder, 4, 0, MixBp);
        return l;
    }();
    return list;
}

inline float tanhFast (float x) noexcept { x = clamp (x, -3.0f, 3.0f); const float q = x * x; return x * (27 + q) / (27 + 9 * q); }
inline V sat (V x) noexcept { return { tanhFast (x.l), tanhFast (x.r) }; }
// Uneven saturation, without offset at rest, and which leaves quiet sounds alone.
inline float tanhSlope (float x) noexcept { const float q = x * x, d = 27 + 9 * q; return ((27 + 3 * q) * d - 18 * q * (27 + q)) / (d * d); }
inline V satUneven (V x, float gain, float bias) noexcept { return (sat (x * gain + V (bias)) - V (tanhFast (bias))) / (gain * tanhSlope (bias)); }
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

static constexpr float lowestTuned = 20; // Hz: longest line of the combs
size_t Filter::memoryNeeded (double rate) { return size_t (rate / double (lowestTuned) * 2 + 16) * 2; }

void Filter::start() noexcept
{
    for (auto& x : s) x = 0;
    // Something for a filter on the edge of oscillation to start from.
    s[0] = 1e-4f;
    head = filled = 0; fresh = true; gate = 1; gateStep = 0; type = -1;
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
void Filter::design (const FilterSettings& p, Coefs& o) const noexcept
{
    const auto& sp = specs()[size_t (p.type)];
    for (auto& c : o.c) c = 0;
    V* c = o.c;
    const float nyquist = float (fs) * 0.49f, res = clamp (p.resonance, 0.0f, 1.0f), var = clamp (p.var, 0.0f, 1.0f);
    const float down = semitones (-p.spread), up = semitones (p.spread);
    const V f { clamp (p.cutoff * down, 5.0f, nyquist), clamp (p.cutoff * up, 5.0f, nyquist) };
    const auto g1 = [&] (float hz) { return std::tan (float (kPi) * std::min (hz, nyquist) / float (fs)); };
    const auto g = [&] (V hz) { return V (g1 (hz.l), g1 (hz.r)); };
    const auto pole = [&] (float hz) { const float x = g1 (hz); return x / (1 + x); };
    const auto sweep = [] (float x, float lo, float hi) { return lo * std::pow (hi / lo, x); };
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

    switch (sp.kernel)
    {
        case Ladder: case Transistor: case Acid: case Diode: case Dirty:
        {
            const auto& shape = sp.kernel == Acid ? acidShape : sp.kernel == Diode ? diodeShape : even;
            const float corner = std::min (120.0f, acidCorner * p.cutoff), h = sp.kernel == Acid ? corner / std::max (p.cutoff, 5.0f) / acidCorner : 0;
            c[0] = g (f) * (1 / (sp.kernel == Acid ? lerp (shape.ratio, acidShapeHp.ratio, h) : shape.ratio));
            c[1] = (sp.kernel == Acid ? lerp (shape.critical, acidShapeHp.critical, h) : shape.critical) * res * 1.06f;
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
            c[8] = 1 + c[1].l * 0.35f; // part of the level that the feedback takes away
            c[9] = pole (corner);         // Acid: no feedback in the bass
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
                    if (sp.b == 1) { c[11] = V (pole (f.l), pole (f.r)); c[12] = sp.a == Hp ? 1.0f : 0.0f; c[13] = res * 0.98f; break; }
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
                    const float A = std::pow (10.0f, (var * 48 - 24) / 40), q = 0.5f * std::pow (24.0f, res);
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
                case Bass: c[1] = k; c[2] = 1; c[3] = 0; c[4] = dbToGain (var * 18) - 1; c[10] = 0.8f; break;
                case Reject: c[1] = 0.05f + 6 * var * var; c[2] = 1; c[3] = -c[1].l; c[4] = 0; c[10] = 0; break;
                case French: c[1] = c[6] = damping (res, 1.2f); c[4] = 1; c[9] = 1; c[6] = 1.6f; c[10] = 0.8f + 5 * var; break;
                case German: c[1] = damping (res, 1.7f); c[4] = 1; c[6] = 1.2f; c[9] = 1; c[5] = g (f * 1.6f); c[10] = 0.4f + 2 * var; break;
                case Dj:
                {
                    // The cutoff knob: left closes the top, right opens the bottom.
                    const float x = std::log (clamp (p.cutoff, 8.0f, 22000.0f) / 8) / std::log (22000.0f / 8);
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
            const V fl { std::max (f.l, lowestTuned), std::max (f.r, lowestTuned) };
            c[0] = V (float (fs)) / fl;
            c[1] = res * (sp.kernel == Phase ? 0.95f : 0.985f);
            c[2] = c[3] = 0; // poles of the low-pass and of the high-pass in the loop
            const int kind = sp.kernel == Cluster || sp.kernel == Room ? 1 : sp.kernel == DualComb || sp.kernel == Smear ? 0 : sp.a;
            c[2] = kind == 1 ? pole (sweep (var, 200, 22000)) : kind == 3 ? pole (std::min (22000.0f, 1000 * std::pow (22.0f, var))) : 1.0f;
            c[3] = kind == 2 ? pole (sweep (var, 5, 8000)) : kind == 3 ? pole (1000 * std::pow (0.005f, var)) : 0.0f;
            if (sp.kernel == Phase) { const V x = g (f); c[0] = (x - 1) / (x + 1); }
            if (sp.kernel == DualComb) c[4] = std::pow (4.0f, var - 0.5f);
            if (sp.kernel == Smear) { c[1] = 0.3f + 0.55f * res; c[4] = sp.a ? 0.0f : var; c[5] = sp.a ? 1 + 7 * var : 8.0f; if (sp.a) c[0] = c[0] * 2; }
            if (sp.kernel == Room) c[1] = 0.98f * std::sqrt (res);
            if (sp.kernel == DistComb) c[5] = 1 + 5 * res;
            break;
        }
        case Ring: case Ring2: case Hold: case Hold2:
            c[0] = f / V (float (fs)); c[1] = res; c[2] = var;
            break;
        case Formant:
        {
            const float x = clamp (std::log (clamp (p.cutoff, 20.0f, 20000.0f) / 20) / std::log (1000.0f), 0.0f, 1.0f) * 4, shift = std::exp2 ((var - 0.5f) * 3);
            const int i = std::min (3, int (x));
            for (int k = 0; k < 3; ++k)
            {
                const auto &a = vowels[sp.a][i][k], &b = vowels[sp.a][i + 1][k];
                const float hz = a[0] * std::pow (b[0] / a[0], x - float (i)) * shift;
                c[k] = g ({ hz * down, hz * up });
                c[3 + k] = lerp (0.35f, 0.03f, res);
                c[6 + k] = lerp (a[1], b[1], x - float (i)) * lerp (0.7f, 0.35f, res);
            }
            break;
        }
        case Scream:
            c[0] = g (f); c[1] = damping (res * 0.9f, 1.4f); c[2] = 1.6f * var * var * var; c[3] = 1 + 7 * var;
            part (c + 4, sp.a ? Bp : Lp, c[1].l, 0);
            break;
    }
}

void Filter::step (const FilterSettings& p, int n) noexcept
{
    const int t = clamp (p.type, 0, int (specs().size()) - 1);
    if (t != type && (type < 0 || gate <= 0))
    {
        gate = type < 0 ? 1.0f : 0.0f;
        type = t;
        const auto k = specs()[size_t (t)].kernel;
        for (auto& x : s) x = 0;
        s[0] = 1e-4f;
        split (k == Cluster || k == Room ? 4 : k == DualComb ? 2 : k == Smear ? 8 : 1);
        phase[0] = phase[1] = 0;
        fresh = true;
    }
    // Another type is wanted: this one goes silent first, within 3 ms.
    gateStep = float (t != type ? -1 : 1) / float (fs * 0.003);
    FilterSettings q = p;
    q.type = type;
    Coefs to;
    design (q, to);
    const float d = clamp (p.drive, 0.0f, 1.0f);
    const V toPre = p.clean ? dbToGain (24 * d) : dbToGain (36 * d), toWet = clamp (p.mix, 0.0f, 1.0f), toGain = p.level;
    const float toDrive = p.clean ? 0.0f : std::min (1.0f, d * 8);
    if (fresh) { now = to; pre = toPre; wet = toWet; gain = toGain; drive = toDrive; fresh = false; }
    const float w = 1.0f / float (std::max (1, n));
    for (int i = 0; i < numCoefs; ++i) delta.c[i] = (to.c[i] - now.c[i]) * w;
    dpre = (toPre - pre) * w; dwet = (toWet - wet) * w; dgain = (toGain - gain) * w; ddrive = (toDrive - drive) * w;
    clean = p.clean;
    // Never carries on with a broken state.
    for (auto& x : s) if (! (std::fabs (x.l) < 1e6f && std::fabs (x.r) < 1e6f)) { for (auto& y : s) y = 0; filled = 0; break; }
}

template <class Tick>
void Filter::loop (float* l, float* r, int n, Tick&& tick) noexcept
{
    Coefs c = now;
    V p = pre, w = wet, a = gain;
    float d = drive;
    const bool fading = gate < 1 || gateStep < 0;
    float open = gate;
    for (int i = 0; i < n; ++i)
    {
        for (int k = 0; k < numCoefs; ++k) c.c[k] += delta.c[k];
        p += dpre; w += dwet; a += dgain; d += ddrive;
        const V x { l[i], r[i] };
        V u = x * p;
        if (d > 0) // compensated so that the level rises much less than the drive
        {
            const float comp = 1 / std::sqrt (std::max (1.0f, p.l));
            u = mixV (x, sat (u) * comp, d);
        }
        V wetSound = tick (c.c, u);
        if (fading) { open = clamp (open + gateStep, 0.0f, 1.0f); wetSound = wetSound * (open * open * (3 - 2 * open)); }
        const V y = mixV (x, wetSound, w) * a;
        l[i] = y.l; r[i] = y.r;
    }
    now = c; pre = p; wet = w; gain = a; drive = d; gate = open;
}

void Filter::render (float* l, float* r, int n) noexcept
{
    if (type < 0) return;
    const auto& sp = specs()[size_t (type)];
    // Two-pole section without delay in its loop. The band-pass state saturates.
    const auto section = [] (V x, V g, V k, V hard, V& s1, V& s2, V& bp, V& lp)
    {
        const V v3 = x - s2, d = V (1) + g * (g + k);
        bp = (s1 + g * v3) / d;
        lp = s2 + g * bp;
        s1 = bp + bp - s1;
        if (hard.l > 0) s1 = sat (s1 * hard) / hard;
        s2 = lp + lp - s2;
    };
    const auto ladder = [&] (const LadderShape& shape, int kind)
    {
        loop (l, r, n, [&] (const V* c, V x)
        {
            V G[4], S = 0, all = 1;
            for (int i = 0; i < 4; ++i)
            {
                const V g = c[0] * shape.poles[i];
                G[i] = g / (V (1) + g);
                S = S * G[i] + s[i] * (V (1) - G[i]);
                all = all * G[i];
            }
            // The feedback, solved with its high-pass if there is one.
            V k = c[1], fb = S;
            if (kind == Acid) { k = k * (V (1) - c[9]); fb = S - s[5]; }
            V u = (x * c[8] - k * fb) / (V (1) + k * all);
            u = kind == Dirty ? satUneven (u, c[2].l, 0.35f) : sat (u * c[2]) / c[2];
            V y = c[3] * u, z = u;
            for (int i = 0; i < 4; ++i)
            {
                if (kind != Ladder && i > 0) z = kind == Dirty || kind == Diode ? satUneven (z, c[2].l * 0.7f, 0.1f) : sat (z * c[2] * 0.6f) / (c[2] * 0.6f);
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
        case Ladder: ladder (even, Ladder); break;
        case Transistor: ladder (even, Transistor); break;
        case Acid: ladder (acidShape, Acid); break;
        case Diode: ladder (diodeShape, Diode); break;
        case Dirty: ladder (even, Dirty); break;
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
                    if (one) { in += (s[5] - s[6]) * c[13]; }
                    const V v = (in - s[4]) * c[11], low = v + s[4];
                    s[4] = low + v;
                    if (one) { s[5] = sat (low); s[6] += (s[5] - s[6]) * c[11]; }
                    x = mixV (low, in - low, c[12]);
                    if (one) return x;
                }
                V bp, lp;
                section (x, c[0], c[1], c[10], s[0], s[1], bp, lp);
                x = c[2] * x + c[3] * bp + c[4] * lp;
                if (! two) return x;
                section (x, c[5], c[6], c[10], s[2], s[3], bp, lp);
                return c[7] * x + c[8] * bp + c[9] * lp;
            });
            break;
        }
        case Wasp:
            loop (l, r, n, [&] (const V* c, V x)
            {
                V bp, lp;
                section (x, c[0], c[1], 0, s[0], s[1], bp, lp);
                // Integrators made of logic gates: both saturate, and not evenly.
                const auto gate = [&] (V v) { return satUneven (v, c[10].l, 0.25f); };
                s[0] = gate (s[0]); s[1] = gate (s[1]);
                return c[2] * x + c[3] * bp + c[4] * lp;
            });
            break;
        case Comb: case Flange: case DistComb:
            loop (l, r, n, [&] (const V* c, V x)
            {
                const V d = read (0, c[0]), f = damp (d, c, s[1], s[2]);
                V w = x + f * c[1];
                if (sp.kernel == DistComb) w = sat (w * c[5]) / (V (0.4f) + c[5] * 0.6f);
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
                V y = x + s[2] * c[1];
                // All-pass sections written as rotations: they never add energy, however fast they move.
                const V turn { std::sqrt (std::max (0.0f, 1 - c[0].l * c[0].l)), std::sqrt (std::max (0.0f, 1 - c[0].r * c[0].r)) };
                for (int i = 0; i < 8; ++i) { const V o = c[0] * y + turn * s[4 + i]; s[4 + i] = turn * y - c[0] * s[4 + i]; y = o; }
                s[2] = damp (y, c, s[1], s[3]);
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
                for (int i = 0; i < 3; ++i) { section (x, c[i], c[3 + i], 0, s[i * 2], s[i * 2 + 1], bp, lp); y += bp * c[6 + i]; }
                return y;
            });
            break;
        case Scream:
            loop (l, r, n, [&] (const V* c, V x)
            {
                V bp, lp;
                section (x + sat (s[4] * c[3]) * c[2], c[0], c[1], 0.5f, s[0], s[1], bp, lp);
                s[5] += (bp - s[5]) * V (0.02f); // no feedback of the bass
                s[4] = bp - s[5];
                return (c[4] * x + c[5] * bp + c[6] * lp) * (V (1) - c[2] * 0.2f);
            });
            break;
    }
}

void filterResponse (const FilterSettings& p, double rate, const float* freq, float* db, int count)
{
    constexpr int size = 4096;
    std::vector<float> memory (Filter::memoryNeeded (rate)), l (size), r (size);
    Filter f;
    f.prepare (rate, memory.data(), memory.size());
    f.step (p, size);
    f.s[0] = 0; // what an oscillation starts from would show in the lowest values
    l[0] = 0.02f;
    f.render (l.data(), r.data(), size);
    for (int i = 0; i < count; ++i)
    {
        std::complex<double> sum = 0, z = 1;
        const auto turn = std::polar (1.0, -2 * kPi * double (freq[i]) / rate);
        for (int k = 0; k < size; ++k) { sum += double (l[size_t (k)]) * z; z *= turn; }
        db[i] = gainToDb (float (std::abs (sum)) / 0.02f);
    }
}
}
