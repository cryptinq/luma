#include "ui/Effects.h"
#include "state/ModuleFile.h"
#include "core/Fft.h"
#include "state/SampleFile.h"
#include "state/State.h"
#include "ui/Curves.h"

namespace houle
{
using juce::Justification;
using namespace FxP;

static float frequencyAt (float x) { return 20 * std::pow (1000.0f, x); }
static float placeOf (float hz) { return std::log (hz / 20) / std::log (1000.0f); }
static void drawWell (juce::Graphics& g, juce::Rectangle<float> r) { g.setColour (theme::well); g.fillRoundedRectangle (r, 3); }

namespace
{
// What a display needs from its module: the values as they sound now.
struct View : juce::Component, juce::SettableTooltipClient, Live
{
    View (Ui& u, int s, int t) : Live (u), slot (s), type (t) { values.fill (-1e9f); }
    int param (int k) const { return P::fx (slot, P::FxFirst + k); }
    void tick() override
    {
        if (! ui.visible (*this)) return;
        std::array<float, kFxParams> v {};
        const auto& list = fxTypes()[size_t (type)].params;
        for (size_t i = 0; i < list.size(); ++i) v[i] = list[i].toReal (ui.now (param (int (i))));
        const bool o = ui.p.parameter (P::fx (slot, P::FxOn)).getValue() > 0.5f;
        if (v != values || o != on || moves()) { values = v; on = o; repaint(); }
    }
    virtual bool moves() { return false; }
    juce::Colour colour() const { return on ? theme::wave : theme::dim.withAlpha (0.5f); }
    int slot, type;
    std::array<float, kFxParams> values;
    bool on = true;
};

struct DriveView final : View
{
    using View::View;
    bool moves() override
    {
        const auto& c = ui.patch().fx.slots[size_t (slot)].curves;
        if (tables && c == seen) return false;
        seen = c;
        tables = std::make_unique<FxCurves> (FxCurves { ShapeTable (c[0]), ShapeTable (c[1]), nullptr, nullptr });
        return true;
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawWell (g, r);
        g.setColour (theme::line.withAlpha (0.7f));
        g.drawVerticalLine (int (r.getCentreX()), 0, r.getBottom()); g.drawHorizontalLine (int (r.getCentreY()), 0, r.getRight());
        juce::Path p;
        for (int i = 0; i <= int (r.getWidth()); ++i)
        {
            const float x = 2 * float (i) / r.getWidth() - 1, y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, driveCurve (values.data(), tables.get(), x) * 0.7f) * r.getHeight() * 0.5f;
            i ? p.lineTo (float (i), y) : p.startNewSubPath (0, y);
        }
        g.setColour (colour()); g.strokePath (p, juce::PathStrokeType (1.8f));
    }
    std::array<Shape, 2> seen;
    std::unique_ptr<FxCurves> tables;
};

// Two handles over the spectrum of what comes out.
struct EqView final : View
{
    EqView (Ui& u, int s, int t) : View (u, s, t) { setTitle ("EQ curve"); setTooltip ("Drag a point: frequency and gain. Wheel over it: Q"); }
    static constexpr int size = 2048, bars = 80;
    float y (float db) const { return float (getHeight()) * (0.5f - juce::jlimit (-26.0f, 26.0f, db) / 52); }
    bool moves() override
    {
        if (++age % 3 != 0) return false;
        std::array<float, size> x {};
        const auto fx = ui.p.effect (slot);
        if (! fx || ! fx->scope (x.data(), size)) return false;
        float top = 0; for (float v : x) top = std::max (top, std::fabs (v));
        const bool silent = top < 1e-5f || ! ui.p.engine.heard();
        if (silent && still) return false;
        for (int i = 0; i < size; ++i) work[size_t (i)] = silent ? 0.0 : double (x[size_t (i)]) * (0.5 - 0.5 * std::cos (2 * kPi * i / size));
        fft.forward (work.data());
        float most = 0;
        for (int b = 0; b < bars; ++b)
        {
            const double rate = std::max (1.0, ui.p.getSampleRate()), scale = size / rate;
            const int lo = std::max (1, int (double (frequencyAt (float (b) / bars)) * scale)), hi = std::min (size / 2 - 1, std::max (lo, int (double (frequencyAt (float (b + 1) / bars)) * scale)));
            double m = 0; for (int i = lo; i <= hi; ++i) m = std::max (m, std::abs (work[size_t (i)]));
            const float level = juce::jlimit (0.0f, 1.0f, (float (juce::Decibels::gainToDecibels (m * 4 / size, -90.0)) + 72) / 72);
            level_[size_t (b)] = std::max (level, level_[size_t (b)] * 0.86f);
            most = std::max (most, level_[size_t (b)]);
        }
        still = silent && most < 0.004f;
        return true;
    }
    juce::Point<float> handle (int band) const
    {
        const float* q = values.data() + band * EqHighKind;
        return { placeOf (q[EqLowFreq]) * float (getWidth()), y (q[EqLowKind] > 1.5f ? 0 : q[EqLowGain]) };
    }
    int near (juce::Point<float> p) const { return handle (0).getDistanceFrom (p) <= handle (1).getDistanceFrom (p) ? 0 : 1; }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawWell (g, r);
        g.setColour (theme::line.withAlpha (0.7f));
        for (float hz : { 100.0f, 1000.0f, 10000.0f }) g.drawVerticalLine (int (placeOf (hz) * r.getWidth()), 0, r.getBottom());
        g.drawHorizontalLine (int (y (0)), 0, r.getRight());
        g.setColour (theme::wave.withAlpha (0.16f));
        const float w = r.getWidth() / bars;
        for (int b = 0; b < bars; ++b) if (const float h = level_[size_t (b)] * r.getHeight(); h > 0.5f) g.fillRect (float (b) * w, r.getBottom() - h, w - 0.5f, h);
        std::array<float, 120> f {}, db {};
        for (size_t i = 0; i < f.size(); ++i) f[i] = frequencyAt (float (i) / float (f.size() - 1));
        eqResponse (values.data(), std::max (44100.0, ui.p.getSampleRate()), f.data(), db.data(), int (f.size()));
        juce::Path p;
        for (size_t i = 0; i < f.size(); ++i) { const juce::Point<float> q (r.getWidth() * float (i) / float (f.size() - 1), y (db[i])); i ? p.lineTo (q) : p.startNewSubPath (q); }
        g.setColour (colour()); g.strokePath (p, juce::PathStrokeType (1.8f));
        for (int b = 0; b < 2; ++b)
        {
            const auto h = juce::Rectangle<float> (9, 9).withCentre (handle (b));
            g.setColour (b == held ? theme::action : theme::background); g.fillEllipse (h);
            g.setColour (theme::text); g.drawEllipse (h, 1.4f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        gesture.reset();
        const int b = near (e.position), first = param (b * EqHighKind);
        if (e.mods.isPopupMenu()) { parameterMenu (ui, first + EqLowFreq, *this); return; }
        if (e.mods.isCommandDown()) { ui.p.beginEdit(); for (int k : { EqLowFreq, EqLowQ, EqLowGain }) ui.p.setParam (first + k, ui.p.parameter (first + k).getDefaultValue()); ui.p.endEdit(); return; }
        held = b;
        startX = ui.p.parameter (first + EqLowFreq).getValue(); startY = ui.p.parameter (first + EqLowGain).getValue();
        gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { first + EqLowFreq, first + EqLowGain });
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! gesture) return;
        const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
        const int first = param (held * EqHighKind);
        ui.p.parameter (first + EqLowFreq).change (juce::jlimit (0.0f, 1.0f, startX + float (e.getDistanceFromDragStartX()) / float (getWidth()) * fine));
        ui.p.parameter (first + EqLowGain).change (juce::jlimit (0.0f, 1.0f, startY - float (e.getDistanceFromDragStartY()) / float (getHeight()) * fine * 52 / 48));
    }
    void mouseUp (const juce::MouseEvent&) override { gesture.reset(); held = -1; repaint(); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const float turn = ui.wheel (w);
        if (turn == 0) { juce::Component::mouseWheelMove (e, w); return; }
        const int q = param (near (e.position) * EqHighKind) + EqLowQ;
        ui.p.setParam (q, juce::jlimit (0.0f, 1.0f, ui.p.parameter (q).getValue() + (turn > 0 ? 0.03f : -0.03f)));
    }
    Fft fft { size };
    std::vector<Fft::C> work = std::vector<Fft::C> (size_t (size)); // not with braces: that would be a single value
    std::array<float, bars> level_ {};
    int age = 0, held = -1;
    bool still = false;
    float startX = 0, startY = 0;
    std::unique_ptr<Gesture> gesture;
};

// How much each band is turned down, or up.
struct ReductionView final : View
{
    ReductionView (Ui& u, int s, int t) : View (u, s, t) { setTitle ("Gain reduction"); }
    bool moves() override
    {
        bool any = false;
        const auto fx = ui.p.effect (slot);
        const bool sounds = ui.p.engine.heard();
        for (int b = 0; b < 3; ++b)
        {
            const float v = fx && on && sounds ? fx->meter (b) : 0, now = db[b] + (v - db[b]) * 0.5f;
            any |= std::fabs (now - db[b]) > 0.02f;
            db[b] = std::fabs (now) < 0.02f ? 0 : now;
        }
        return any;
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawWell (g, r);
        static const char* const names[] = { "LOW", "MID", "HIGH" };
        const int n = values[CompBands] > 0.5f ? 3 : 1;
        const float h = r.getHeight() / float (n), left = 34, right = r.getWidth() - 44, zero = n == 3 ? (left + right) / 2 : right, unit = (zero - left) / (n == 3 ? 36.0f : 30.0f);
        for (int b = 0; b < n; ++b)
        {
            const juce::Rectangle<float> row (0, float (b) * h, r.getWidth(), h);
            g.setColour (theme::dim); g.setFont (theme::label (10));
            g.drawText (n == 3 ? names[b] : "GR", row.withWidth (left - 4), Justification::centredRight);
            g.setColour (theme::text); g.setFont (theme::value (10));
            g.drawText (juce::String (db[b], 1), row.withLeft (right + 2).withTrimmedRight (4), Justification::centredRight);
            const float x = juce::jlimit (left, right, zero + db[b] * unit), bar = std::min (14.0f, h - 8);
            g.setColour (theme::line); g.fillRect (left, row.getCentreY() - bar / 2, right - left, bar);
            g.setColour (db[b] > 0 ? theme::wave : theme::action); g.fillRect (std::min (x, zero), row.getCentreY() - bar / 2, std::fabs (x - zero), bar);
        }
    }
    float db[3] {};
};

// When the repeats of a delay come, or how long a room rings.
struct EchoView final : View
{
    using View::View;
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawWell (g, r);
        const float mid = r.getCentreY();
        g.setColour (theme::line); g.drawHorizontalLine (int (mid), 0, r.getRight());
        g.setColour (colour());
        if (type == FxKind::Reverb)
        {
            const float span = std::max (1.0f, values[ReverbPre] + values[ReverbDecay]), x0 = values[ReverbPre] / span * r.getWidth();
            juce::Path p; p.startNewSubPath (x0, mid);
            for (int s : { -1, 1 }) for (int i = 0; i <= 60; ++i) { const float t = float (s < 0 ? i : 60 - i) / 60, x = x0 + t * values[ReverbDecay] / span * r.getWidth(), a = std::pow (10.0f, -1.2f * t) * (1 - t); p.lineTo (x, mid + float (s) * a * (mid - 4)); }
            p.closeSubPath(); g.setColour (colour().withMultipliedAlpha (0.5f)); g.fillPath (p); g.setColour (colour()); g.strokePath (p, juce::PathStrokeType (1.2f));
            text (g, juce::String (span, 1) + " s");
            return;
        }
        const bool sync = values[DelaySync] > 0.5f, link = values[DelayLink] > 0.5f;
        const int mode = int (values[DelayMode] + 0.5f);
        const auto seconds = [&] (int free, int division, int offset) { return float (fxDelayTime ((sync ? fxDivisionBeats (int (values[size_t (division)] + 0.5f) + delayDivisions) * 60 / std::max (1.0, double (ui.p.engine.bpm())) : double (values[size_t (free)])) * double (values[size_t (offset)]))); };
        const float a = seconds (DelayLeft, DelayDivLeft, DelayOffLeft), b = link ? a : seconds (DelayRight, DelayDivRight, DelayOffRight), f = values[DelayFeedback];
        const float span = 4 * std::max (a, b);
        const auto bar = [&] (float t, float level, bool right) { if (t < span && level > 0.02f) g.fillRect (t / span * (r.getWidth() - 3), right ? mid + 1 : mid - level * (mid - 3), 2.5f, level * (mid - 3)); };
        for (int i = 0; i < 64; ++i)
        {
            if (mode == 0) { bar (a * float (i + 1), std::pow (f, float (i)), false); bar (b * float (i + 1), std::pow (f, float (i)), true); }
            else if (mode == 1) { bar (a + float (i) * (a + b), std::pow (f, float (i)), false); bar (float (i + 1) * (a + b), std::pow (f, float (i)), true); }
            else for (bool side : { false, true }) bar (i == 0 ? a : a + b * float (i), i == 0 ? 1.0f : 0.7f * std::pow (f, float (i - 1)), side);
        }
        text (g, juce::String (span, 2) + " s");
    }
    void text (juce::Graphics& g, const juce::String& s) { g.setColour (theme::dim); g.setFont (theme::value (10)); g.drawText (s, getLocalBounds().reduced (4, 2), Justification::topRight); }
    bool moves() override { const float now = ui.p.engine.bpm(); return std::exchange (bpm, now) != now; }
    float bpm = 0;
};

const char* caption (int type, int k)
{
    static const std::vector<std::vector<const char*>> all {
        { "", "DRIVE", "OFFSET", "BLEND", "Filter: ", "FREQ", "Q", "LP-BP-HP", "LEVEL" },
        { "SYNC", "RATE", "Rate: ", "DEPTH", "FEEDBACK", "PHASE" },
        { "SYNC", "RATE", "Rate: ", "DEPTH", "FEEDBACK", "PHASE", "FREQ", "STAGES" },
        { "SYNC", "RATE", "Rate: ", "DELAY 1", "DELAY 2", "DEPTH", "FEEDBACK", "LP" },
        { "SYNC", "LEFT", "RIGHT", "Left: ", "Right: ", "L OFFSET", "R OFFSET", "LINK", "FEEDBACK", "FREQ", "Q", "", "HQ" },
        { "THRESHOLD", "RATIO", "ATTACK", "RELEASE", "GAIN", "3 BANDS", "LOW", "MID", "HIGH", "UPWARD", "SPLIT 1", "SPLIT 2" },
        { "", "SIZE", "DECAY", "PRE-DELAY", "LOW CUT", "HIGH CUT", "DAMP", "WIDTH", "MOD", "MOD RATE" },
        { "Low: ", "LOW FREQ", "LOW Q", "LOW GAIN", "High: ", "HIGH FREQ", "HIGH Q", "HIGH GAIN" },
        { "", "CUTOFF", "RES", "DRIVE", "CLEAN", "VAR", "OFFSET", "LEVEL", "Y" },
        { "VOICES", "RATE", "DETUNE", "RETRIG", "CHORUS", "SIZE", "WIDE" },
        { "SHIFT", "RANGE", "DOWN > UP", "SPREAD", "SYNC", "TIME", "Time: ", "FEEDBACK", "RETRIG", "LEVEL" },
        { "PRE-DELAY", "LENGTH", "LOW CUT", "HIGH CUT", "GAIN" },
        { "GAIN", "PAN", "WIDTH", "MONO", "MONO <", "INV L", "INV R", "SWAP", "DC", "LOW CUT", "HIGH CUT" },
        { "SPLIT", "LOW", "HIGH", "LEVEL" }, { "SPLIT 1", "SPLIT 2", "LOW", "MID", "HIGH", "LEVEL" }, { "MID", "SIDE", "LEVEL" } };
    static_assert (FxKind::Count == 16);
    return all[size_t (type)][size_t (k)];
}
const char* help (int type, int k)
{
    if (type == FxKind::Drive && k == DriveOffset) return "shifts the wave before the shape: uneven harmonics";
    if (type == FxKind::Drive && k == DriveBlend) return "from the first drawn curve to the second";
    if (type == FxKind::Drive && k == DriveMode) return "from low-pass to band-pass to high-pass";
    if (type == FxKind::Delay && k == DelayHq) return "keeps the top of the sound when the delay moves";
    if (type == FxKind::Compressor && k == CompUp) return "lifts what is under the threshold";
    if (type == FxKind::Reverb && k == ReverbKind) return "Plate, Hall and Vintage are rooms. Abyss climbs by octaves, Fog has no attack";
    if (type == FxKind::Swarm && k == SwarmRetrigger) return "each note starts the voices again from the same place";
    if (type == FxKind::Swarm && k == SwarmSize) return "distance between the four lines of the widener";
    if (type == FxKind::Shifter && k == ShiftAmount) return "how many hertz every partial moves, as a share of the range";
    if (type == FxKind::Shifter && k == ShiftBalance) return "from the partials that go down to those that go up";
    if (type == FxKind::Shifter && k == ShiftSpread) return "the right side shifts the other way";
    if (type == FxKind::Shifter && k == ShiftFeedback) return "what comes back is shifted again: spirals";
    if (type == FxKind::Shifter && k == ShiftRetrigger) return "each note starts from the same place";
    if (type == FxKind::Convolution && k == ConvLength) return "how much of the response is heard";
    if (type == FxKind::Utility && k == UtilWidth) return "0: mono, 100%: as it is, 200%: only wider";
    if (type == FxKind::Utility && k == UtilMono) return "the low end is the same on both sides";
    if (type == FxKind::Utility && k == UtilDc) return "removes a constant offset";
    return "";
}

// The impulse response, as loud as it is at each moment.
struct ImpulseView final : View
{
    using View::View;
    bool moves() override
    {
        const auto& now = ui.patch().fx.slots[size_t (slot)].impulse;
        if (now == shown) return false;
        shown = now;
        peaks.fill (0);
        if (! shown) return true;
        float top = 1e-6f;
        const int n = std::min (shown->length(), int (shown->rate() * Impulse::longest));
        seconds = float (n) / float (shown->rate());
        for (int i = 0; i < n; ++i) { auto& p = peaks[size_t (int64_t (i) * int64_t (peaks.size()) / n)]; p = std::max (p, std::max (std::fabs (shown->channel (0)[i]), std::fabs (shown->channel (1)[i]))); top = std::max (top, p); }
        for (auto& p : peaks) p = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (p / top, -60.0f) + 60) / 60);
        return true;
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawWell (g, r);
        const float mid = r.getCentreY(), w = r.getWidth() / float (peaks.size());
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            g.setColour (float (i) / float (peaks.size()) < values[ConvLength] ? colour() : theme::line);
            g.fillRect (float (i) * w, mid - peaks[i] * (mid - 4), std::max (1.0f, w - 1), 1 + 2 * peaks[i] * (mid - 4));
        }
        g.setColour (theme::dim); g.setFont (theme::value (10));
        g.drawText (juce::String (seconds * values[ConvLength], 2) + " s", getLocalBounds().reduced (4, 2), Justification::topRight);
    }
    std::shared_ptr<const Sample> shown;
    std::array<float, 125> peaks {};
    float seconds = 0;
};
const char* const audioFiles = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
juce::File impulseFolder() { return state::userFolder().getChildFile ("Impulses"); }
}

// --- A module
EffectPanel::EffectPanel (Ui& u, int s, int t)
    : Live (u), slot (s), type (t), on (u, P::fx (s, P::FxOn), "ON", "effect on or off"), menu (u, module::Fx1 + s),
      remove ("x", [this] { module::removeEffect (ui.p, slot); }, "Removes this effect"),
      mix (u, P::fx (s, P::FxMix), "MIX", "from the original to the effect")
{
    setTitle (fxTypes()[size_t (t)].name);
    remove.flat = true;
    for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &menu, (juce::Component*) &remove, (juce::Component*) &mix }) addAndMakeVisible (c);
    if (type == FxKind::Drive) view = std::make_unique<DriveView> (ui, slot, type);
    if (type == FxKind::Eq) view = std::make_unique<EqView> (ui, slot, type);
    if (type == FxKind::Compressor) view = std::make_unique<ReductionView> (ui, slot, type);
    if (type == FxKind::Delay || type == FxKind::Reverb) view = std::make_unique<EchoView> (ui, slot, type);
    const auto at = [s] (int k) { return P::fx (s, P::FxFirst + k); };
    if (type == FxKind::Filter) view = std::make_unique<FilterView> (ui, FilterParams { P::fx (s, P::FxOn), at (FxFltType), at (FxFltCutoff), at (FxFltRes), at (FxFltDrive), at (FxFltClean), at (FxFltVar), P::fx (s, P::FxMix), at (FxFltLevel), at (FxFltSpread), at (FxFltY) },
        [&u, s] { return u.patch().fx.slots[size_t (s)].drawn; }, [&u, s] (FilterView::Drawn d) { u.p.edit ([&] (Patch& p) { p.fx.slots[size_t (s)].drawn = d; }); });
    if (type == FxKind::Convolution) view = std::make_unique<ImpulseView> (ui, slot, type);
    if (view) addAndMakeVisible (*view);

    const auto& list = fxTypes()[size_t (type)].params;
    for (int k = 0; k < int (list.size()); ++k)
    {
        const char* c = caption (type, k);
        std::unique_ptr<juce::Component> part;
        if (type == FxKind::Filter && k == FxFltType)
        {
            // Too many for one list: by families.
            auto b = std::make_unique<Push> ("", [this, at]
            {
                filterTypeMenu (ui, *controls[0].part, real (FxFltType), [this, at] (int chosen)
                {
                    ui.p.beginEdit();
                    ui.p.setParam (at (FxFltType), ui.p.parameter (at (FxFltType)).info().toNorm (float (chosen)));
                    ui.p.setParam (at (FxFltVar), filterTypes()[size_t (chosen)].varDefault);
                    ui.p.endEdit();
                });
            }, "Type of filter");
            part = std::move (b);
        }
        else if (list[size_t (k)].curve == Curve::Toggle) part = std::make_unique<Switch> (ui, at (k), c, help (type, k));
        else if (list[size_t (k)].curve == Curve::Choice) { auto x = std::make_unique<Choice> (ui, at (k), juce::String(), help (type, k)); x->prefix = c; part = std::move (x); }
        else part = std::make_unique<Floater> (ui, at (k), c, help (type, k));
        addAndMakeVisible (*part);
        controls.push_back ({ k, std::move (part) });
    }
    if (type == FxKind::Drive) for (int i = 0; i < 2; ++i) addAndMakeVisible (curves.add (new Push (i ? "CURVE 2" : "CURVE", [this, i] { editCurve (i); }, "Draw the curve")));
    if (type == FxKind::Convolution) addAndMakeVisible (curves.add (new Push ("", [this] { impulseMenu(); }, "Which impulse response. An audio file can also be dropped on this module")));
    tick();
}
EffectPanel::~EffectPanel() { ui.closePopupOf (this); } // the curve being drawn is its own
int EffectPanel::real (int k) const { auto& q = ui.p.parameter (P::fx (slot, P::FxFirst + k)); return int (std::lround (fxTypes()[size_t (type)].params[size_t (k)].toReal (q.getValue()))); }
bool EffectPanel::useful (int k) const
{
    switch (type)
    {
        case FxKind::Drive: return k == DriveBlend ? real (DriveShape) == 14 : k >= DriveFreq && k <= DriveMode ? real (DriveFilter) != 0 : true;
        case FxKind::Flanger: case FxKind::Phaser: case FxKind::Chorus: return k == FlangerRate ? real (FlangerSync) == 0 : k == FlangerDivision ? real (FlangerSync) != 0 : true;
        case FxKind::Delay:
        {
            const bool sync = real (DelaySync) != 0, link = real (DelayLink) != 0;
            if (k == DelayLeft) return ! sync;
            if (k == DelayDivLeft) return sync;
            if (k == DelayRight) return ! sync && ! link;
            if (k == DelayDivRight) return sync && ! link;
            return k != DelayOffRight || ! link;
        }
        case FxKind::Compressor: return k < CompLow || real (CompBands) != 0;
        case FxKind::Eq: return k == EqLowGain ? real (EqLowKind) != 2 : k == EqHighGain ? real (EqHighKind) != 2 : true;
        case FxKind::Shifter: return k == ShiftTime ? real (ShiftSync) == 0 : k == ShiftDivision ? real (ShiftSync) != 0 : true;
        case FxKind::Utility: return k != UtilMonoFreq || real (UtilMono) != 0;
        case FxKind::Filter: return k == FxFltY ? juce::String (filterTypes()[size_t (real (FxFltType))].id) == "drawn" : k != FxFltVar || *filterTypes()[size_t (real (FxFltType))].var != 0;
        default: return true;
    }
}
void EffectPanel::editCurve (int i)
{
    auto e = std::make_unique<ShapeEditor> (ui, [this, i] { return ui.patch().fx.slots[size_t (slot)].curves[size_t (i)]; },
                                            [this, i] (const Shape& s) { ui.p.edit ([&] (Patch& p) { p.fx.slots[size_t (slot)].curves[size_t (i)] = s; }); });
    e->setSize (220, 180);
    ui.showPopup (std::move (e), ui.root.getLocalArea (this, curves[i]->getBounds()), this);
}
void EffectPanel::impulseMenu()
{
    juce::PopupMenu m;
    for (int i = 0; i < int (Sample::roomNames().size()); ++i)
        m.addItem (Sample::roomNames()[size_t (i)], true, response && response->name() == Sample::roomNames()[size_t (i)], [this, i] { useRoom (i); });
    auto files = impulseFolder().findChildFiles (juce::File::findFiles, true, audioFiles);
    files.sort();
    if (! files.isEmpty()) m.addSeparator();
    for (auto& f : files) m.addItem (f.getRelativePathFrom (impulseFolder()).upToLastOccurrenceOf (".", false, false), [this, f] { loadImpulse (f); });
    m.addSeparator();
    m.addItem ("Load a file...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load an impulse response", impulseFolder(), audioFiles);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) loadImpulse (c.getResult()); });
    });
    ui.showMenu (m, *curves[0]);
}
void EffectPanel::setImpulse (std::shared_ptr<const Sample> s) { ui.p.edit ([&] (Patch& p) { p.fx.slots[size_t (slot)].impulse = s; }); }
void EffectPanel::useRoom (int i) { ui.p.replaced (module()); ++loading; response = nullptr; setImpulse (Sample::room (i)); } // also when it was there already: the name is written again
void EffectPanel::loadImpulse (const juce::File& f)
{
    curves[0]->setButtonText ("Loading...");
    juce::Component::SafePointer<EffectPanel> self (this);
    ui.p.replaced (module()); ++loading;
    const std::function<void()> over = [mine = loading, self] { if (self && mine == self->loading) self->response = nullptr; };
    ui.forThisSound (module(), [f, to = slot, &all = ui, self, rate = ui.p.getSampleRate()]() -> std::function<void()>
    {
        juce::String error;
        auto s = state::loadSample (f, error);
        const auto ready = s && rate > 0 ? Impulse::of (s, rate) : nullptr; // so that the sound does not wait for it
        return [s, ready, error, to, &all, self]
        {
            // The effect may be out of sight by now: its response is for it all the same. Or gone, when adding it was undone.
            if (all.p.patch().fx.slots[size_t (to)].type != FxKind::Convolution) return;
            if (self) self->response = nullptr;            // shows the name again, whatever happened
            if (s) all.p.edit ([&] (Patch& p) { p.fx.slots[size_t (to)].impulse = s; }); else tell (all, error, self ? *self->curves[0] : all.root);
        };
    }, over, over);
}
bool EffectPanel::isInterestedInFileDrag (const juce::StringArray& f) { return type == FxKind::Convolution && f.size() == 1 && juce::File (f[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"); }
void EffectPanel::filesDropped (const juce::StringArray& f, int, int) { loadImpulse (juce::File (f[0])); }
void EffectPanel::tick()
{
    std::vector<bool> now;
    for (auto& c : controls) now.push_back (useful (c.k));
    if (type == FxKind::Drive) { const int s = real (DriveShape); now.push_back (s >= 13); now.push_back (s == 14); }
    if (type == FxKind::Convolution)
    {
        now.push_back (true);
        if (const auto& i = ui.patch().fx.slots[size_t (slot)].impulse; i != response) { response = i; curves[0]->setButtonText (i ? juce::String::fromUTF8 (i->name().c_str()) : "-"); }
    }
    if (type == FxKind::Filter)
    {
        const auto& f = filterTypes()[size_t (real (FxFltType))];
        if (auto* b = static_cast<Push*> (controls[FxFltType].part.get()); b->getButtonText() != f.name)
        {
            b->setButtonText (f.name);
            static_cast<Floater*> (controls[FxFltVar].part.get())->setCaption (f.var);
        }
    }
    if (now == shown) return;
    shown = now;
    for (size_t i = 0; i < controls.size(); ++i) controls[i].part->setVisible (now[i]);
    for (int i = 0; i < curves.size(); ++i) curves[i]->setVisible (now[controls.size() + size_t (i)]);
    resized();
}
void EffectPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds());
    g.setColour (theme::text);
    g.setFont (theme::label (13, true));
    g.drawText (juce::String (fxTypes()[size_t (type)].name).toUpperCase(), 42, 6, 100, 22, Justification::centredLeft);
    drawModuleTarget (g, ui, module(), getLocalBounds());
}
void EffectPanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    on.setBounds (top.removeFromLeft (30)); top.removeFromLeft (110);
    remove.setBounds (top.removeFromRight (20)); menu.setBounds (top.removeFromRight (22));
    r.removeFromTop (6);
    if (view) { view->setBounds (r.removeFromLeft (250)); r.removeFromLeft (8); }
    mix.setBounds (r.removeFromRight (58));
    int knobs = 0;
    for (auto& c : controls) knobs += c.part->isVisible() && dynamic_cast<Floater*> (c.part.get()) != nullptr;
    const int w = std::min (66, r.getWidth() / std::max (1, knobs));
    for (auto& c : controls)
    {
        if (! c.part->isVisible()) continue;
        if (dynamic_cast<Floater*> (c.part.get())) c.part->setBounds (r.removeFromLeft (w));
        else if (dynamic_cast<Switch*> (c.part.get())) { c.part->setBounds (top.removeFromLeft (64)); top.removeFromLeft (6); }
        else { c.part->setBounds (top.removeFromLeft (142)); top.removeFromLeft (6); }
    }
    for (auto* c : curves) if (c->isVisible()) { c->setBounds (top.removeFromLeft (type == FxKind::Convolution ? 150 : 60)); top.removeFromLeft (6); }
}

// --- The list
struct FxPage::Row final : juce::Component, juce::SettableTooltipClient, Live
{
    Row (Ui& u, FxPage& pg, const Entry& e) : Live (u), page (pg), entry (e), on (u, P::fx (e.slot, P::FxOn), "", "effect on or off"),
        side (e.lane ? "+" : "x", [this] { if (entry.lane) page.addMenu ({ entry.place.rack, entry.slot, entry.index }, side); else module::removeEffect (ui.p, entry.slot); }, e.lane ? "Adds an effect in this lane" : "Removes this effect")
    {
        if (entry.lane) setTitle (juce::String (fxLaneName (e.type, e.index)) + " lane");
        else
        {
            setTitle (juce::String (fxTypes()[size_t (e.type)].name) + ", in the rack");
            setTooltip ("Drag to change the order of the sound. Alt and an arrow do the same");
            setWantsKeyboardFocus (true);
            addAndMakeVisible (on);
        }
        side.flat = true;
        addAndMakeVisible (side);
    }
    void tick() override {}
    int indent() const { return entry.lane ? 12 : entry.place.splitter >= 0 ? 22 : 0; }
    void resized() override { on.setBounds (indent() + 4, 5, 22, getHeight() - 10); side.setBounds (getWidth() - 24, 5, 20, getHeight() - 10); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().withTrimmedLeft (float (indent())).reduced (0.5f, 1.5f);
        if (entry.lane)
        {
            g.setColour (theme::line); g.fillRect (r.getX(), r.getCentreY() - 0.5f, 6.0f, 1.0f); g.fillRect (r.getX(), 0.0f, 1.0f, float (getHeight()));
            g.setColour (theme::dim); g.setFont (theme::label (11));
            g.drawText (fxLaneName (entry.type, entry.index), r.withTrimmedLeft (12), Justification::centredLeft);
            return;
        }
        g.setColour (moving ? theme::line : theme::well); g.fillRoundedRectangle (r, 3);
        g.setColour (hasKeyboardFocus (false) ? theme::action : theme::line); g.drawRoundedRectangle (r, 3, 1);
        g.setColour (theme::text); g.setFont (theme::label (12));
        g.drawText (fxTypes()[size_t (entry.type)].name, indent() + 34, 0, getWidth() - indent() - 76, getHeight(), Justification::centredLeft);
        g.setColour (theme::dim);
        for (int i = -1; i <= 1; ++i) g.fillRect (float (getWidth()) - 38, float (getHeight()) / 2 + float (i) * 4 - 0.75f, 9.0f, 1.5f);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (entry.lane) return;
        if (e.mods.isPopupMenu()) moduleMenu (ui, module::Fx1 + entry.slot, *this); else page.show (entry.slot);
    }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    FxPage& page;
    const Entry entry;
    Switch on;
    Push side;
    bool moving = false;
};
struct FxPage::List final : juce::Component
{
    static constexpr int step = 30;
    // Where something dropped here goes: the gap above a row, in the lane or in the rack around it. A splitter
    // goes in a rack only.
    struct Drop { int gap = -1; module::Place place; int index = 0; };
    Drop dropAt (juce::Point<int> p, bool splitter) const
    {
        const int n = rows.size();
        Drop d;
        d.gap = juce::jlimit (0, n, (p.y + step / 2) / step);
        const auto outside = [&] (int gap) // the place in the rack: before the next module that is not in a lane
        {
            for (int i = gap; i < n; ++i) if (const auto& e = rows[i]->entry; ! e.lane && e.place.splitter < 0) return Drop { i, e.place, e.index };
            int count = 0;
            for (auto* r : rows) count += ! r->entry.lane && r->entry.place.splitter < 0;
            return Drop { n, module::Place (rack), count };
        };
        if (d.gap == 0) return outside (0);
        const auto& above = rows[d.gap - 1]->entry;
        const bool inLane = above.lane || above.place.splitter >= 0, last = d.gap == n || (! rows[d.gap]->entry.lane && rows[d.gap]->entry.place.splitter < 0);
        if (splitter || (! inLane && fxLanes (above.type) == 0) || (inLane && last && p.x < 22)) return outside (d.gap);
        if (! inLane) { d.gap = std::min (n, d.gap + 1); d.place = { above.place.rack, above.slot, 0 }; d.index = 0; return d; } // right under a splitter: its first lane
        if (above.lane) { d.place = { above.place.rack, above.slot, above.index }; d.index = 0; }
        else { d.place = above.place; d.index = above.index + 1; }
        return d;
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (mark.gap < 0) return;
        const int x = mark.place.splitter >= 0 ? 22 : 0;
        g.setColour (theme::action);
        g.fillRect (x, std::max (0, mark.gap * step - 1), getWidth() - x, 3);
    }
    void resized() override { for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * step, getWidth(), step); }
    juce::OwnedArray<Row> rows;
    Drop mark;                           // where the dragged one would go
    int rack = 0;
};
void FxPage::Row::mouseDrag (const juce::MouseEvent& e)
{
    if (entry.lane || (! moving && (e.mods.isPopupMenu() || std::abs (e.getDistanceFromDragStartY()) < 5))) return;
    moving = true;
    auto& list = *page.list;
    page.listView.autoScroll (e.getEventRelativeTo (&page.listView).x, e.getEventRelativeTo (&page.listView).y, 20, 6);
    list.mark = list.dropAt (e.getEventRelativeTo (&list).getPosition(), fxLanes (entry.type) > 0);
    list.repaint();
}
void FxPage::Row::mouseUp (const juce::MouseEvent&)
{
    if (! std::exchange (moving, false)) return;
    const auto to = std::exchange (page.list->mark, {});
    page.list->repaint();
    if (to.gap >= 0 && ! (to.place == entry.place && (to.index == entry.index || to.index == entry.index + 1))) module::moveEffect (ui.p, entry.slot, to.place, to.index); // the page is rebuilt on the next frame
}
bool FxPage::Row::keyPressed (const juce::KeyPress& k)
{
    if (entry.lane) return false;
    const auto fx = ui.patch().fx;
    if (k == juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::altModifier, 0)) { if (entry.index > 0) module::moveEffect (ui.p, entry.slot, entry.place, entry.index - 1); return true; }
    if (k == juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0))
    {
        auto copy = fx;
        if (entry.index + 1 < int (module::listOf (copy, entry.place).size())) module::moveEffect (ui.p, entry.slot, entry.place, entry.index + 2);
        return true;
    }
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { module::removeEffect (ui.p, entry.slot); return true; }
    if (k == juce::KeyPress::returnKey) { page.show (entry.slot); return true; }
    return false;
}

// --- The page
FxPage::FxPage (Ui& u) : Live (u), add ("+ ADD", [this] { addMenu (shownRack, add); }, "Adds an effect at the end of the rack"), rack ("...", [this] { rackMenu(); }, "Presets of the whole rack, lock"), list (std::make_unique<List>())
{
    static const char* const names[] = { "MAIN", "BUS 1", "BUS 2" };
    for (int i = 0; i < kRacks; ++i) { addAndMakeVisible (racks.add (new Push (names[i], [this, i] { showRack (i); }, "The effects of this mix"))); racks.getLast()->colour = theme::wave; }
    racks[0]->selected = true;
    rack.setTitle ("Rack menu"); addAndMakeVisible (rack);
    addAndMakeVisible (add); addAndMakeVisible (listView); addAndMakeVisible (view);
    listView.setTitle ("List of the effects"); listView.setViewedComponent (list.get(), false); listView.setScrollBarsShown (true, false); listView.setScrollBarThickness (8);
    view.setTitle ("Settings of the effects"); view.setViewedComponent (&stack, false); view.setScrollBarsShown (true, false); view.setScrollBarThickness (10);
}
FxPage::~FxPage() { panels.clear(); list->rows.clear(); }
void FxPage::showRack (int r)
{
    shownRack = r;
    for (int i = 0; i < racks.size(); ++i) { racks[i]->selected = i == r; racks[i]->repaint(); }
    tick();
}
void FxPage::rackMenu()
{
    juce::PopupMenu m;
    addPresets (ui, m, state::rackFolder(), rack, [this] (juce::File f)
    {
        juce::StringArray missing;
        if (const auto r = state::loadRack (f, ui.p, shownRack, missing); r.failed()) tell (ui, r.getErrorMessage(), rack);
    }, [this] (juce::File f) { return state::saveRack (f, ui.p.sound(), shownRack); });
    m.addSeparator();
    addLock (ui, m, module::Effects);
    ui.showMenu (m, rack);
}
void FxPage::addMenu (const module::Place& place, juce::Component& at)
{
    juce::PopupMenu m;
    const auto& fx = ui.patch().fx;
    const bool room = std::any_of (fx.slots.begin(), fx.slots.end(), [] (auto& s) { return s.type < 0; });
    for (int t = 0; t < FxKind::Count; ++t)
    {
        if (t == FxKind::SplitLowHigh) { if (place.splitter >= 0) break; m.addSectionHeader ("Splitters"); }
        m.addItem (fxTypes()[size_t (t)].name, room, false, [this, t, place] { if (const int s = module::addEffect (ui.p, place, t); s >= 0) { tick(); show (s); } });
    }
    ui.showMenu (m, at);
}
std::vector<FxPage::Entry> FxPage::entries() const
{
    std::vector<Entry> v;
    const auto& fx = ui.patch().fx;
    const auto type = [&] (int s) { return fx.slots[size_t (s)].type; };
    const auto& top = fx.racks[size_t (shownRack)];
    for (size_t i = 0; i < top.size(); ++i)
    {
        const int s = top[i];
        v.push_back ({ s, type (s), module::Place (shownRack), int (i), false });
        for (int l = 0; l < fxLanes (type (s)); ++l)
        {
            v.push_back ({ s, type (s), module::Place (shownRack), l, true });
            const auto& lane = fx.slots[size_t (s)].lanes[size_t (l)];
            for (size_t k = 0; k < lane.size(); ++k) v.push_back ({ lane[k], type (lane[k]), { shownRack, s, l }, int (k), false });
        }
    }
    return v;
}
void FxPage::tick() { if (std::exchange (never, false) || entries() != built) rebuild(); }
void FxPage::rebuild()
{
    built = entries();
    // The panels that stay are kept: a module that is moved does not flicker.
    juce::OwnedArray<EffectPanel> old;
    old.swapWith (panels);
    int focus = -1;
    for (auto* r : list->rows) if (r->hasKeyboardFocus (true)) focus = r->entry.slot;
    list->rows.clear();
    list->rack = shownRack;
    for (auto& e : built)
    {
        list->addAndMakeVisible (list->rows.add (new Row (ui, *this, e)));
        if (e.lane) continue;
        EffectPanel* p = nullptr;
        for (int j = 0; j < old.size() && ! p; ++j) if (old[j]->slot == e.slot && old[j]->type == e.type) p = old.removeAndReturn (j);
        if (! p) stack.addAndMakeVisible (p = new EffectPanel (ui, e.slot, e.type));
        panels.add (p);
        if (e.slot == focus && isShowing()) list->rows.getLast()->grabKeyboardFocus();
    }
    old.clear();
    resized();
    repaint();
}
void FxPage::show (int slot)
{
    for (auto* p : panels)
        if (p->slot == slot && (p->getY() < view.getViewPositionY() || p->getBottom() > view.getViewPositionY() + view.getViewHeight()))
            view.setViewPosition (0, p->getY() < view.getViewPositionY() ? p->getY() : p->getBottom() - view.getViewHeight());
}
void FxPage::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().removeFromLeft (210));
    if (! built.empty()) return;
    g.setColour (theme::dim); g.setFont (theme::label (13));
    g.drawText (shownRack == 0 ? "No effect yet. ADD puts one here." : "No effect here. What sources and filters send to this bus goes through as it is.", getLocalBounds().withTrimmedLeft (218), Justification::centred);
}
void FxPage::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft (210).reduced (6);
    auto tabs = left.removeFromTop (22);
    for (auto* t : racks) { t->setBounds (tabs.removeFromLeft (64)); tabs.removeFromLeft (3); }
    left.removeFromTop (6);
    auto bar = left.removeFromTop (22);
    rack.setBounds (bar.removeFromRight (26)); bar.removeFromRight (4); add.setBounds (bar);
    left.removeFromTop (6);
    listView.setBounds (left);
    const int rows = list->rows.size();
    list->setSize (left.getWidth() - (rows * List::step > left.getHeight() ? 10 : 0), rows * List::step);
    list->resized();
    r.removeFromLeft (8);
    view.setBounds (r);
    const int total = panels.size() * (EffectPanel::height + 6), w = r.getWidth() - (total > r.getHeight() + 6 ? 14 : 0);
    stack.setSize (w, std::max (0, total - 6));
    for (int i = 0, k = 0; i < int (built.size()); ++i)
    {
        if (built[size_t (i)].lane) continue;
        const int in = built[size_t (i)].place.splitter >= 0 ? 20 : 0; // what a lane holds
        panels[k]->setBounds (in, k * (EffectPanel::height + 6), w - in, EffectPanel::height); ++k;
    }
}
}
