#include "ui/Recordings.h"
#include "state/ClipFile.h"
#include "core/Stop.h"
#include "core/Recording.h"
#include "state/SampleFile.h"
#include "state/TableFile.h"

namespace luma
{
using juce::Justification;
using namespace P;

static const char* const audioFiles = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
static const char* const withPictures = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.png";
// A picture read as a spectrogram: time from left to right, pitch from bottom to top, light is loud.
static std::shared_ptr<const Sample> soundOfPicture (const juce::File& f, juce::String& error)
{
    int w = 0, h = 0;
    const auto light = state::readLight (f, 1024, 512, w, h, error);
    if (light.empty()) return {};
    Spectrogram g; g.columns = w; g.rows = h; g.level.resize (light.size());
    for (int x = 0; x < w; ++x) for (int y = 0; y < h; ++y) g.level[size_t (x) * size_t (h) + size_t (h - 1 - y)] = light[size_t (y) * size_t (w) + size_t (x)];
    return soundOf (g, f.getFileNameWithoutExtension().toStdString(), clamp (double (g.columns) / 100, 1.0, 10.0));
}
static juce::String keyName (int k) { return juce::MidiMessage::getMidiNoteName (k, true, true, 3); }
static juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

// --- RecordingView
RecordingView::RecordingView (Ui& u, int o) : Live (u), osc (o) { setTitle ("Recording display"); }

int RecordingView::type() const { return int (value (P::osc (osc, OscType)) + 0.5f); }
float RecordingView::value (int param) const { const auto& p = ui.p.parameter (param); return p.info().toReal (p.getValue()); }
int RecordingView::paramOf (Mark m) const
{
    switch (m)
    {
        case Start: return P::osc (osc, RecStart);
        case End: return P::osc (osc, RecEnd);
        case LoopStart: case Loop: return P::osc (osc, RecLoopStart);
        case LoopEnd: return P::osc (osc, RecLoopEnd);
        case Low: return P::osc (osc, SpecLow);
        case High: return P::osc (osc, SpecHigh);
        default: return -1;
    }
}
int RecordingView::dropParam() const
{
    const auto at = const_cast<RecordingView*> (this)->getMouseXYRelative().toFloat();
    if (type() == TypeMultisample) return P::osc (osc, SetTimbre);
    float best = 1e9f; int p = P::osc (osc, RecStart);
    const bool loops = value (P::osc (osc, RecMode)) > 0.5f;
    for (auto m : { Start, End, LoopStart, LoopEnd }) if (m < LoopStart || loops) if (const float d = std::fabs (toX (double (value (paramOf (m)))) - at.x); d < best) { best = d; p = paramOf (m); }
    return p;
}

void RecordingView::tick()
{
    if (! ui.visible (*this)) return;
    const auto& r = ui.patch().recordings[size_t (osc)];
    bool other = false;
    const int now = type();
    if (r.sample != seenSample) { seenSample = r.sample; from = 0; to = 1; peaks.clear(); automatic = false; other = true; spectrum = {}; spectrumFrom = spectrumTo = -1; spectrumTurn = 0; }
    if (r.instrument != seenInstrument || now != seenType) { seenInstrument = r.instrument; seenType = now; zone = -1; other = true; setTooltip (now == TypeMultisample ? describe() : "Drag the marks. Elsewhere, drag or turn the wheel to zoom and move. Right-click for more"); }
    if (held != SliceMark && held != Threshold && r.slices != slices) { slices = r.slices; other = true; }
    std::vector<float> marks;
    for (int p : { RecStart, RecEnd, RecLoopStart, RecLoopEnd, RecFade, RecMode, RecSlicing, RecSliceKey, OscOn, SetOwnEnv, SpecLow, SpecHigh }) marks.push_back (ui.now (P::osc (osc, p)));
    const float here = ui.p.engine.shownPlace (osc);
    if (now == TypeMultisample && here >= 0) if (const int z = ui.p.engine.shownZone (osc); z != zone) { zone = z; other = true; }
    if (std::fabs (here - place) > 1e-6f) { place = here; other = true; }
    if (now == TypeGranular)
    {
        std::vector<float> at (GrainPool::most);
        at.resize (size_t (ui.p.engine.shownGrains (osc, at.data(), GrainPool::most)));
        if (at != grains) { grains = std::move (at); other = true; }
    }
    else grains.clear();
    if (now == TypeSpectral) lookAtSpectrum();
    if (marks != shownMarks) { shownMarks = std::move (marks); other = true; }
    if (other) repaint();
}

void RecordingView::paint (juce::Graphics& g)
{
    theme::display (g, getLocalBounds().toFloat());
    if (seenType == TypeMultisample) drawZones (g); else { if (seenType == TypeSpectral) drawSpectrum (g); drawRecording (g); }
    if (ui.dragging)
    {
        const bool here = ui.hovered == dropParam();
        g.setColour (sourceColour (ui.dragging).withAlpha (here ? 1.0f : 0.4f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1), theme::corner, here ? 3.0f : 1.2f);
    }
}

void RecordingView::drawRecording (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const auto s = seenSample;
    g.setFont (theme::label (12));
    if (! s) { g.setColour (theme::dim); g.drawText ("Drop a sound here, or click to choose one", getLocalBounds(), Justification::centred); return; }
    const int columns = std::max (1, getWidth() - 12);
    if (int (peaks.size()) != columns)
    {
        peaks.assign (size_t (columns), { 0, 0 });
        const double n = s->length();
        for (int c = 0; c < columns; ++c)
        {
            const double a = (from + (to - from) * c / columns) * n, b = (from + (to - from) * (c + 1) / columns) * n;
            // A lower rate would miss peaks: when there are many samples in a column, some are read.
            const int i0 = clamp (int (a), 0, s->length() - 1), i1 = clamp (int (std::ceil (b)), i0 + 1, s->length()), jump = std::max (1, (i1 - i0) / 400);
            auto& p = peaks[size_t (c)];
            p = { 1, -1 };
            for (int i = i0; i < i1; i += jump) { const float v = 0.5f * (s->channel (0)[i] + s->channel (1)[i]); p.low = std::min (p.low, v); p.high = std::max (p.high, v); }
        }
    }
    const float mid = r.getCentreY(), half = r.getHeight() * 0.42f;
    const auto now = [&] (int p) { return double (ui.now (P::osc (osc, p))); };
    const double start = std::min (now (RecStart), now (RecEnd)), end = std::max (now (RecStart), now (RecEnd));
    const int slicing = int (value (P::osc (osc, RecSlicing)) + 0.5f), mode = int (value (P::osc (osc, RecMode)) + 0.5f);
    const bool on = value (P::osc (osc, OscOn)) > 0.5f, cut = slicing != SliceOff && ! slices.empty();
    g.setColour (theme::line); g.drawHorizontalLine (int (mid), r.getX() + 6, r.getRight() - 6);
    juce::Path in, out;
    for (int c = 0; c < columns; ++c)
    {
        const double x = from + (to - from) * (c + 0.5) / columns;
        const auto& p = peaks[size_t (c)];
        auto& path = cut || (x >= start && x <= end) ? in : out;
        path.addRectangle (float (c) + 6, mid - p.high * half - 0.5f, 1.0f, std::max (1.0f, (p.high - p.low) * half + 1));
    }
    if (seenType != TypeSpectral)
    {
        g.setColour (theme::dim.withAlpha (0.35f)); g.fillPath (out);
        g.setColour (on ? moduleColour (osc).withAlpha (seenType == TypeGranular ? 0.6f : 1.0f) : theme::dim.withAlpha (0.6f)); g.fillPath (in);
    }
    g.setColour (theme::action);
    for (size_t i = 0; i < grains.size(); ++i) // each at its own height, the same as long as it lasts
        if (const float x = toX (double (grains[i])); x > 6 && x < r.getRight() - 6) g.fillEllipse (x - 2, r.getY() + 14 + float (i * 37 % 64) / 64 * (r.getHeight() - 32), 4, 4);

    const auto line = [&] (double at, juce::Colour c, float width) { const float x = toX (at); if (x >= 3 && x <= r.getRight() - 3) { g.setColour (c); g.fillRect (x - width / 2, r.getY() + 2, width, r.getHeight() - 4); } };
    if (cut)
    {
        const int first = int (value (P::osc (osc, RecSliceKey)) + 0.5f);
        g.setFont (theme::value (9.5f));
        for (size_t i = 0; i < slices.size(); ++i)
        {
            line (double (slices[i]), theme::action.withAlpha (hover == SliceMark && heldSlice == int (i) ? 1.0f : 0.7f), hover == SliceMark && heldSlice == int (i) ? 2.0f : 1.0f);
            const float x = toX (double (slices[i])), next = i + 1 < slices.size() ? toX (double (slices[i + 1])) : r.getRight() - 6;
            if (next - x > 24 && x > -20 && x < r.getRight()) { g.setColour (theme::text); g.drawText (slicing == SliceKeys ? keyName (std::min (127, first + int (i))) : juce::String (i + 1), juce::Rectangle<float> (std::max (6.0f, x) + 2, r.getY() + 3, 34, 11), Justification::topLeft, false); }
        }
        if (automatic) { g.setColour (theme::action.withAlpha (hover == Threshold ? 1.0f : 0.6f)); const float y = r.getBottom() - 6 - threshold * (r.getHeight() - 12); g.fillRect (r.getX() + 6, y - 0.5f, r.getWidth() - 12, hover == Threshold ? 2.0f : 1.0f); }
    }
    else
    {
        if (mode != ReadMode::OneShot && mode != ReadMode::Tail)
        {
            const double a = std::min (now (RecLoopStart), now (RecLoopEnd)), b = std::max (now (RecLoopStart), now (RecLoopEnd)), fade = now (RecFade) * (b - a) * 0.5;
            const auto blue = moduleColour (osc).interpolatedWith (juce::Colours::skyblue, 0.7f);
            g.setColour (blue.withAlpha (hover == Loop ? 0.3f : 0.16f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (std::max (6.0f, toX (a)), r.getY() + 2, std::min (r.getRight() - 6, toX (b)), r.getY() + 12));
            line (a, blue, hover == LoopStart ? 2.5f : 1.3f); line (b, blue, hover == LoopEnd ? 2.5f : 1.3f);
            if (fade > 0)
            {
                juce::Path p;
                p.startNewSubPath (toX (b - fade), r.getY() + 14); p.quadraticTo (toX (b - fade * 0.3), r.getY() + 16, toX (b), r.getBottom() - 4);
                p.startNewSubPath (toX (a), r.getY() + 14); p.quadraticTo (toX (a - fade * 0.7), r.getY() + 16, toX (a - fade), r.getBottom() - 4);
                g.saveState(); g.reduceClipRegion (getLocalBounds().reduced (6, 2));
                g.setColour (blue.withAlpha (0.8f)); g.strokePath (p, juce::PathStrokeType (1.1f)); g.restoreState();
            }
        }
        line (start, theme::text, hover == Start ? 2.5f : 1.3f); line (end, theme::text, hover == End ? 2.5f : 1.3f);
    }
    if (place >= 0) line (double (place), theme::action, 1.5f);
    g.setColour (theme::dim); g.setFont (theme::value (10));
    g.drawText (juce::String (double (s->length()) / s->rate(), 2) + " s", getLocalBounds().reduced (8, 3), Justification::bottomRight, false);
}

// The picture is made away from the interface, for the part in view.
void RecordingView::lookAtSpectrum()
{
    if (! seenSample || getWidth() < 20 || (spectrumFrom == from && spectrumTo == to && spectrum.isValid())) return;
    if (spectrumFrom == from && spectrumTo == to && spectrumTurn < 0) return; // on its way
    if (held == View) return;
    spectrumFrom = from; spectrumTo = to; spectrumTurn = -1;
    ui.inBackground ([colour = moduleColour (osc), s = seenSample, a = from, b = to, w = (getWidth() - 12) / 2, h = std::max (8, getHeight() / 2), self = juce::Component::SafePointer<RecordingView> (this)]() -> std::function<void()>
    {
        const auto g = spectrogram (*s, float (a), float (b), w, h, double (lowest), double (highest));
        juce::Image picture (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        {
            juce::Image::BitmapData d (picture, juce::Image::BitmapData::writeOnly);
            for (int x = 0; x < w; ++x) for (int y = 0; y < h; ++y) { const float v = g.level[size_t (x) * size_t (h) + size_t (h - 1 - y)]; d.setPixelColour (x, y, colour.interpolatedWith (theme::text, v * v * 0.6f).withAlpha (v * v)); }
        }
        return [=] { if (self != nullptr && self->seenSample == s && self->spectrumFrom == a && self->spectrumTo == b) { self->spectrum = picture; self->spectrumTurn = 0; self->repaint(); } };
    }, [self = juce::Component::SafePointer<RecordingView> (this)] { if (self) self->spectrumTurn = 0; });
}
void RecordingView::drawSpectrum (juce::Graphics& g)
{
    if (! seenSample) return;
    const auto r = getLocalBounds().toFloat().reduced (6, 0);
    if (spectrum.isValid())
    {
        // While it is being made for another part, the last one moves along.
        const float a = toX (spectrumFrom), b = toX (spectrumTo);
        g.saveState(); g.reduceClipRegion (getLocalBounds().reduced (6, 0));
        g.setOpacity (value (P::osc (osc, OscOn)) > 0.5f ? 1.0f : 0.5f);
        g.drawImage (spectrum, { a, r.getY(), b - a, r.getHeight() });
        g.restoreState();
    }
    const float low = std::min (ui.now (P::osc (osc, SpecLow)), ui.now (P::osc (osc, SpecHigh))), high = std::max (ui.now (P::osc (osc, SpecLow)), ui.now (P::osc (osc, SpecHigh)));
    g.setColour (theme::well.withAlpha (0.75f));
    g.fillRect (r.withTop (toY (low))); g.fillRect (r.withBottom (toY (high)));
    g.setColour (theme::text.withAlpha (0.8f));
    for (auto [hz, m] : { std::pair { low, Low }, { high, High } }) if (hz > lowest * 1.01f && hz < highest * 0.99f) g.fillRect (r.getX(), toY (hz) - 0.5f, r.getWidth(), hover == m ? 2.0f : 1.0f);
}

juce::Rectangle<float> RecordingView::zoneArea (const Zone& z) const
{
    const auto r = getLocalBounds().toFloat().reduced (6).withTrimmedTop (12);
    const float w = r.getWidth() / 128, h = r.getHeight() / 128;
    return { r.getX() + float (z.lowKey) * w, r.getBottom() - float (z.highVelocity + 1) * h, float (std::max (1, z.highKey - z.lowKey + 1)) * w, float (std::max (1, z.highVelocity - z.lowVelocity + 1)) * h };
}
void RecordingView::drawZones (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (6).withTrimmedTop (12);
    g.setFont (theme::label (12));
    if (! seenInstrument) { g.setColour (theme::dim); g.drawText ("Drop an SFZ file here, or click to choose one", getLocalBounds(), Justification::centred); return; }
    if (seenInstrument->zones.empty()) { g.setColour (theme::text); g.drawFittedText (utf8 (seenInstrument->name) + " was not found:\n" + utf8 (seenInstrument->file), getLocalBounds().reduced (12).withTrimmedBottom (24), Justification::centred, 3); return; }
    g.setColour (theme::line);
    for (int k = 0; k < 128; k += 12) g.drawVerticalLine (int (r.getX() + float (k) * r.getWidth() / 128), r.getY(), r.getBottom());
    const auto& all = seenInstrument->zones;
    for (size_t i = 0; i < all.size(); ++i)
    {
        const auto a = zoneArea (all[i]).reduced (0.5f);
        g.setColour (moduleColour (osc).withAlpha (0.16f)); g.fillRect (a);
        g.setColour (moduleColour (osc).withAlpha (0.55f)); g.drawRect (a, 0.8f);
    }
    if (zone >= 0 && zone < int (all.size()))
    {
        const auto& z = all[size_t (zone)];
        const auto a = zoneArea (z);
        g.setColour (theme::action.withAlpha (place >= 0 ? 0.75f : 0.4f)); g.fillRect (a);
        g.setColour (theme::text); g.setFont (theme::value (10));
        g.drawText (utf8 (z.sample->name()) + "  " + keyName (z.lowKey) + " - " + keyName (z.highKey), getLocalBounds().reduced (6, 3), Justification::topLeft, true);
        return;
    }
    g.setColour (theme::dim); g.setFont (theme::value (10));
    g.drawText (about, getLocalBounds().reduced (6, 3), Justification::topLeft, true);
}

RecordingView::Mark RecordingView::markAt (juce::Point<float> p, int* which) const
{
    if (type() == TypeMultisample || ! seenSample) return None;
    const auto nearby = [&] (double at) { return std::fabs (toX (at) - p.x) < 5; };
    if (type() == TypeSpectral)              // the edges of the view when nothing is cut
        for (auto m : { Low, High }) if (std::fabs (clamp (toY (value (paramOf (m))), 0.0f, float (getHeight())) - p.y) < 4) return m;
    if (value (P::osc (osc, RecSlicing)) > 0.5f && ! slices.empty())
    {
        for (size_t i = 1; i < slices.size(); ++i) if (nearby (double (slices[i]))) { if (which) *which = int (i); return SliceMark; }
        if (automatic && std::fabs (p.y - (float (getHeight()) - 6 - threshold * float (getHeight() - 12))) < 5) return Threshold;
        return View;
    }
    const auto at = [&] (Mark m) { return double (value (paramOf (m))); };
    const int mode = int (value (P::osc (osc, RecMode)) + 0.5f);
    const bool loops = mode != ReadMode::OneShot && mode != ReadMode::Tail;
    // Where they stand on each other, the loop is taken at the top and the ends below.
    if (loops && p.y < float (getHeight()) * 0.5f)
    {
        if (nearby (at (LoopStart)) && ! (nearby (at (LoopEnd)) && toPlace (p.x) > at (LoopEnd))) return LoopStart;
        if (nearby (at (LoopEnd))) return LoopEnd;
        if (p.y < 14 && p.x > toX (std::min (at (LoopStart), at (LoopEnd))) && p.x < toX (std::max (at (LoopStart), at (LoopEnd)))) return Loop;
    }
    if (nearby (at (Start)) && ! (nearby (at (End)) && toPlace (p.x) > at (End))) return Start;
    if (nearby (at (End))) return End;
    if (loops) { if (nearby (at (LoopStart))) return LoopStart; if (nearby (at (LoopEnd))) return LoopEnd; }
    return View;
}
void RecordingView::mouseMove (const juce::MouseEvent& e)
{
    int s = -1;
    const auto m = markAt (e.position, &s);
    if (m != hover || s != heldSlice) { hover = m; heldSlice = s; repaint(); }
    setMouseCursor (m == Threshold || m == Low || m == High ? juce::MouseCursor::UpDownResizeCursor : m == None || m == View ? juce::MouseCursor::NormalCursor : juce::MouseCursor::LeftRightResizeCursor);
}
void RecordingView::put (int param, float real) { auto& p = ui.p.parameter (param); p.change (p.info().toNorm (juce::jlimit (p.info().min, p.info().max, real))); }
void RecordingView::setSlices (std::vector<float> v)
{
    std::sort (v.begin(), v.end());
    if (v.empty() || v[0] > 0) v.insert (v.begin(), 0.0f); // the first one always begins with the recording
    if (v.size() > 128) v.resize (128);
    ui.p.edit ([&] (Patch& p) { p.recordings[size_t (osc)].slices = v; });
}
void RecordingView::mouseDown (const juce::MouseEvent& e)
{
    gesture.reset(); held = None;
    if (e.mods.isPopupMenu()) { showMenu (*this); return; }
    if (type() == TypeMultisample)
    {
        if (seenInstrument) for (size_t i = 0; i < seenInstrument->zones.size(); ++i) if (zoneArea (seenInstrument->zones[i]).contains (e.position)) zone = int (i); // the one on top
        repaint();
        if (! seenInstrument) if (auto* part = dynamic_cast<RecordingPart*> (getParentComponent())) part->showFiles (*this);
        return;
    }
    if (! seenSample) { if (auto* part = dynamic_cast<RecordingPart*> (getParentComponent())) part->showFiles (*this); return; }
    mouseMove (e);
    held = hover;
    grabbed = toPlace (e.position.x); viewFrom = from; viewTo = to;
    if (value (P::osc (osc, RecSlicing)) > 0.5f && e.mods.isAltDown()) // adds a slice, or removes the one under the mouse
    {
        auto v = slices;
        if (held == SliceMark) v.erase (v.begin() + heldSlice);
        else if (v.size() < 128) v.push_back (snap ? recording::nearestZero (*seenSample, float (grabbed)) : float (grabbed));
        held = None; automatic = false;
        setSlices (std::move (v));
        return;
    }
    if (const int p = paramOf (held); p >= 0)
    {
        loopA = value (P::osc (osc, RecLoopStart)); loopB = value (P::osc (osc, RecLoopEnd));
        if (e.mods.isCommandDown()) { ui.p.setParam (p, ui.p.parameter (p).getDefaultValue()); if (held == Loop) ui.p.setParam (P::osc (osc, RecLoopEnd), ui.p.parameter (P::osc (osc, RecLoopEnd)).getDefaultValue()); held = None; return; }
        if (held == Loop) gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { p, P::osc (osc, RecLoopEnd) });
        else gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { p });
    }
}
void RecordingView::mouseDrag (const juce::MouseEvent& e)
{
    if (! seenSample || held == None) return;
    if (held == Low || held == High) { put (paramOf (held), toHertz (e.position.y)); return; }
    if (held == View)
    {
        // Up and down zooms around the place that was taken, left and right moves.
        const double wide = juce::jlimit (std::min (1.0, 200.0 / seenSample->length()), 1.0, (viewTo - viewFrom) * std::exp2 (double (e.getDistanceFromDragStartY()) / 40));
        const double share = double (e.position.x - 6) / std::max (1, getWidth() - 12);
        from = juce::jlimit (0.0, 1 - wide, grabbed - share * wide); to = from + wide;
        peaks.clear(); repaint();
        return;
    }
    const auto snapped = [&] (double at) { const float x = float (juce::jlimit (0.0, 1.0, at)); return snap && ! e.mods.isShiftDown() && x > 0 && x < 1 ? recording::nearestZero (*seenSample, x, std::min (0.02, (to - from) * seenSample->length() / seenSample->rate() * 0.02)) : x; };
    const double at = toPlace (e.position.x);
    if (held == SliceMark && heldSlice > 0 && heldSlice < int (slices.size()))
    {
        slices[size_t (heldSlice)] = juce::jlimit (slices[size_t (heldSlice - 1)] + 1e-4f, (heldSlice + 1 < int (slices.size()) ? slices[size_t (heldSlice + 1)] : 1.0f) - 1e-4f, snapped (at));
        automatic = false; repaint();
    }
    else if (held == Threshold)
    {
        threshold = juce::jlimit (0.0f, 1.0f, (float (getHeight()) - 6 - e.position.y) / float (std::max (1, getHeight() - 12)));
        sliceAtThreshold(); repaint();
    }
    else if (held == Loop)
    {
        const float wide = loopB - loopA, a = snapped (juce::jlimit (0.0, 1.0 - double (std::max (0.0f, wide)), double (loopA) + at - grabbed));
        put (P::osc (osc, RecLoopStart), a); put (P::osc (osc, RecLoopEnd), a + wide);
    }
    else if (const int p = paramOf (held); p >= 0) put (p, snapped (at));
}
void RecordingView::mouseUp (const juce::MouseEvent&)
{
    const auto was = std::exchange (held, None);
    gesture.reset();
    if (was == SliceMark || was == Threshold) { const bool line = automatic; setSlices (slices); automatic = line; }
}
void RecordingView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const int p = paramOf (markAt (e.position)); p >= 0) ui.typeValue (p, *this, getLocalBounds().withSizeKeepingCentre (70, 20));
    else { from = 0; to = 1; peaks.clear(); repaint(); }
}
void RecordingView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (type() == TypeMultisample || ! seenSample) return;
    const double at = toPlace (e.position.x), share = double (e.position.x - 6) / std::max (1, getWidth() - 12);
    double wide = to - from;
    if (std::fabs (w.deltaX) > std::fabs (w.deltaY)) { from = juce::jlimit (0.0, 1 - wide, from - double (w.deltaX) * wide); to = from + wide; }
    else { wide = juce::jlimit (std::min (1.0, 200.0 / seenSample->length()), 1.0, wide * std::exp2 (double (w.deltaY) * -3)); from = juce::jlimit (0.0, 1 - wide, at - share * wide); to = from + wide; }
    peaks.clear(); repaint();
}

juce::String RecordingView::describe()
{
    about = {};
    if (! seenInstrument) return "Drop an SFZ file here, or click to choose one";
    const auto& i = *seenInstrument;
    const double bytes = i.memory();
    about << int (i.zones.size()) << (i.zones.size() == 1 ? " zone, " : " zones, ") << std::max (1, int (std::lround (bytes / 1048576))) << " MB";
    juce::String more = "Click a zone to hear about it. Right-click for more";
    if (i.missing > 0) { about << ", " << i.missing << " missing"; more << "\nRecordings that could not be read: " << i.missing; }
    if (! i.ignored.empty())
    {
        about << ", " << int (i.ignored.size()) << " not followed";
        more << "\nNot followed: ";
        for (size_t k = 0; k < i.ignored.size() && k < 12; ++k) more << (k ? ", " : "") << utf8 (i.ignored[k]);
        if (i.ignored.size() > 12) more << "...";
    }
    if (bytes > state::largestEmbedded && ! i.file.empty()) more << "\nToo large to go inside a project, which only says where it is. A preset saved with its content inside and a pack carry it";
    return more;
}
void RecordingView::sliceAtThreshold()
{
    if (attacksOf == seenSample) { slices = recording::slices (*seenSample, *attacks, threshold); return; }
    if (attacksAsked == seenSample) return;
    attacksAsked = seenSample;
    ui.forThisSound (osc, [s = seenSample, self = juce::Component::SafePointer<RecordingView> (this)]() -> std::function<void()>
    {
        auto found = std::make_shared<const recording::Attacks> (recording::attacks (*s));
        return [=]
        {
            if (self == nullptr) return;
            if (self->attacksAsked == s) self->attacksAsked = nullptr; // it may be asked again
            if (self->seenSample != s || self->ui.patch().recordings[size_t (self->osc)].sample != s) return;
            self->attacks = found; self->attacksOf = s;
            self->sliceAtThreshold(); self->repaint();
            if (self->held != Threshold) { self->setSlices (self->slices); self->automatic = true; } // already let go
        };
    }, [self = juce::Component::SafePointer<RecordingView> (this)] { if (self) self->attacksAsked = nullptr; }, [self = juce::Component::SafePointer<RecordingView> (this)] { if (self) self->attacksAsked = nullptr; });
}
// --- What changes the recording. The file is never touched, and undo brings the old one back.
void RecordingView::apply (std::shared_ptr<const Sample> s, bool keepMarks)
{
    ui.p.beginEdit();
    ui.p.edit ([&] (Patch& p) { auto& r = p.recordings[size_t (osc)]; r.sample = s; r.slices.clear(); });
    if (! keepMarks) for (int p : { RecStart, RecEnd, RecLoopStart, RecLoopEnd, RecSlicing }) ui.p.setParam (P::osc (osc, p), ui.p.parameter (P::osc (osc, p)).getDefaultValue());
    else ui.p.setParam (P::osc (osc, RecSlicing), 0);
    ui.p.endEdit();
}
void RecordingView::change (Change c)
{
    const auto s = ui.patch().recordings[size_t (osc)].sample;
    if (! s) return;
    const float a = value (P::osc (osc, RecStart)), b = value (P::osc (osc, RecEnd));
    ui.forThisSound (osc, [s, c, a, b, id = ++working, self = juce::Component::SafePointer<RecordingView> (this)]() -> std::function<void()>
    {
        const auto made = c == Change::Trim ? recording::cut (*s, a, b) : c == Change::Normalise ? recording::normalise (*s) : c == Change::Reverse ? recording::reverse (*s) : recording::fadeEdges (*s, 0.01);
        return [=] { if (self != nullptr && id == self->working && self->ui.patch().recordings[size_t (self->osc)].sample == s) self->apply (made, c == Change::Normalise || c == Change::FadeEdges); };
    }, [] {});
}
void RecordingView::loopItself()
{
    const auto s = ui.patch().recordings[size_t (osc)].sample;
    if (! s) return;
    ui.forThisSound (osc, [s, a = value (P::osc (osc, RecStart)), b = value (P::osc (osc, RecEnd)), id = ++working, self = juce::Component::SafePointer<RecordingView> (this)]() -> std::function<void()>
    {
        const auto l = recording::findLoop (*s, std::min (a, b), std::max (a, b));
        return [=]
        {
            if (self == nullptr || id != self->working || self->ui.patch().recordings[size_t (self->osc)].sample != s) return;
            auto& p = self->ui.p;
            p.beginEdit();
            p.setParam (P::osc (self->osc, RecLoopStart), l.start); p.setParam (P::osc (self->osc, RecLoopEnd), l.end);
            if (self->value (P::osc (self->osc, RecMode)) < 0.5f) p.setParam (P::osc (self->osc, RecMode), p.parameter (P::osc (self->osc, RecMode)).info().toNorm (ReadMode::Forward));
            p.endEdit();
        };
    }, [] {});
}
void RecordingView::slice (int parts)
{
    const auto s = ui.patch().recordings[size_t (osc)].sample;
    if (! s) return;
    ui.forThisSound (osc, [s, parts, t = threshold, id = ++working, self = juce::Component::SafePointer<RecordingView> (this)]() -> std::function<void()>
    {
        const auto v = parts > 0 ? recording::grid (*s, parts) : recording::slices (*s, t);
        return [=]
        {
            if (self == nullptr || id != self->working || self->ui.patch().recordings[size_t (self->osc)].sample != s) return;
            auto& q = self->ui.p.parameter (P::osc (self->osc, RecSlicing));
            self->ui.p.beginEdit();
            self->setSlices (v);
            if (q.getValue() == 0) self->ui.p.setParam (P::osc (self->osc, RecSlicing), q.info().toNorm (SliceKeys));
            self->ui.p.endEdit();
            self->automatic = parts == 0; self->repaint();
        };
    }, [] {});
}
void RecordingView::findRoot()
{
    const auto s = ui.patch().recordings[size_t (osc)].sample;
    if (! s) return;
    ui.forThisSound (osc, [s, id = ++working, self = juce::Component::SafePointer<RecordingView> (this)]() -> std::function<void()>
    {
        const double hz = recording::pitchOf (*s);
        return [=]
        {
            if (self == nullptr || id != self->working) return;
            if (hz <= 0) { tell (self->ui, "No clear pitch in this recording", *self); return; }
            const int p = P::osc (self->osc, RecRoot);
            self->ui.p.setParam (p, self->ui.p.parameter (p).info().toNorm (float (69 + 12 * std::log2 (hz / 440))));
        };
    }, [] {});
}
void RecordingView::toWavetable (table::Import how)
{
    const auto s = ui.patch().recordings[size_t (osc)].sample;
    if (! s) return;
    ui.forThisSound (osc, [s, how, a = value (P::osc (osc, RecStart)), b = value (P::osc (osc, RecEnd)), id = ++working, self = juce::Component::SafePointer<RecordingView> (this)]() -> std::function<void()>
    {
        const int n = s->length(), i0 = clamp (int (std::min (a, b) * float (n)), 0, n - 1), i1 = clamp (int (std::max (a, b) * float (n)), i0 + 1, n);
        // Both sides, or the louder one where they cancel each other.
        std::vector<float> x; double both = 0, side[2] {};
        for (int i = i0; i < i1; ++i) { const float l = s->channel (0)[i], q = s->channel (1)[i]; x.push_back (0.5f * (l + q)); both += double (x.back()) * double (x.back()); side[0] += double (l) * double (l); side[1] += double (q) * double (q); }
        if (const int c = side[1] > side[0]; both < 0.2 * side[c]) x.assign (s->channel (c) + i0, s->channel (c) + i1);
        auto r = table::fromAudio (x, s->rate(), how);
        std::shared_ptr<const Wavetable> t;
        if (r.error.empty()) t = Wavetable::create (s->name(), std::move (r.frames));
        return [=, error = r.error]
        {
            if (self == nullptr || id != self->working) return;
            if (! t) { tell (self->ui, utf8 (error), *self); return; }
            self->ui.p.beginEdit();
            self->ui.p.edit ([&] (Patch& p) { p.tables[size_t (self->osc)] = t; });
            self->ui.p.setParam (P::osc (self->osc, OscType), 0);
            self->ui.p.endEdit();
        };
    }, [] {});
}
void RecordingView::showMenu (juce::Component& at)
{
    juce::PopupMenu m;
    auto* part = dynamic_cast<RecordingPart*> (getParentComponent());
    const auto bends = [this, &m] { m.addItem ("The pitch wheel acts even without key tracking", true, value (P::osc (osc, RecBend)) > 0.5f, [this] { const int p = P::osc (osc, RecBend); ui.p.setParam (p, value (p) > 0.5f ? 0.0f : 1.0f); }); };
    const bool any = seenSample != nullptr;
    if (type() == TypeMultisample)
    {
        const bool one = seenInstrument && zone >= 0 && zone < int (seenInstrument->zones.size());
        m.addItem ("Play this zone alone, as a sample", one, false, [this]
        {
            const auto z = seenInstrument->zones[size_t (zone)];
            ui.p.beginEdit();
            ui.p.edit ([&] (Patch& p) { auto& r = p.recordings[size_t (osc)]; r.sample = z.sample; r.slices.clear(); });
            const auto set = [&] (int p, float v) { const auto& q = ui.p.parameter (P::osc (osc, p)); ui.p.setParam (P::osc (osc, p), q.info().toNorm (v)); };
            set (OscType, TypeSample); set (RecRoot, z.root - z.tune); set (RecStart, z.start); set (RecEnd, z.end); set (RecLoopStart, z.loopStart); set (RecLoopEnd, z.loopEnd);
            set (RecMode, z.loops() ? ReadMode::Forward : ReadMode::OneShot); set (RecSlicing, SliceOff);
            ui.p.endEdit();
        });
        if (part) { m.addItem ("Look for its recordings in a folder...", seenInstrument != nullptr || part->looksForThem(), false, [part] { part->lookElsewhere(); }); m.addItem ("Load an instrument...", [part, this] { part->showFiles (*this); }); }
        m.addSeparator(); bends();
        ui.showMenu (m, at);
        return;
    }
    m.addItem ("Snap to zero crossings", true, snap, [this] { snap ^= true; });
    bends();
    m.addItem ("Show all of it", any && (from > 0 || to < 1), false, [this] { from = 0; to = 1; peaks.clear(); repaint(); });
    m.addSeparator();
    m.addItem ("Find a clean loop", any, false, [this] { loopItself(); });
    m.addItem ("Find its root key", any, false, [this] { findRoot(); });
    m.addSeparator();
    m.addItem ("Trim to the marks", any, false, [this] { change (Change::Trim); });
    m.addItem ("Normalise", any, false, [this] { change (Change::Normalise); });
    m.addItem ("Reverse", any, false, [this] { change (Change::Reverse); });
    m.addItem ("Fade the edges (10 ms)", any, false, [this] { change (Change::FadeEdges); });
    m.addSeparator();
    juce::PopupMenu cut;
    cut.addItem ("At the attacks", [this] { slice (0); });
    for (int n : { 4, 8, 16, 32, 64 }) cut.addItem ("In " + juce::String (n) + " equal parts", [this, n] { slice (n); });
    m.addSubMenu ("Slice", cut, any);
    m.addItem ("No slices", any && value (P::osc (osc, RecSlicing)) > 0.5f, false, [this] { ui.p.setParam (P::osc (osc, RecSlicing), 0); });
    m.addItem ("Play the slices from a clip", any && slices.size() > 1, false, [this]
    {
        // In the selected slot when it is empty, otherwise in the first that is.
        const auto& patch = ui.patch();
        const int chosen = juce::roundToInt (ui.p.parameter (P::ClipSlot).getValue() * (P::numClips - 1));
        int slot = patch.score.clips[size_t (chosen)]->blank() ? chosen : -1;
        for (int i = 0; i < P::numClips && slot < 0; ++i) if (patch.score.clips[size_t (i)]->blank()) slot = i;
        if (slot < 0) { tell (ui, "The twelve clips are taken: empty one first", *this); return; }
        auto c = std::make_shared<const Clip> (state::clipOfSlices (patch.recordings[size_t (osc)], juce::roundToInt (value (P::osc (osc, RecSliceKey))), double (ui.p.engine.bpm())));
        ui.p.beginEdit();
        ui.p.edit ([&] (Patch& p) { p.score.clips[size_t (slot)] = c; });
        ui.p.setParam (P::osc (osc, RecSlicing), ui.p.parameter (P::osc (osc, RecSlicing)).info().toNorm (SliceKeys));
        ui.p.setParam (P::ClipSlot, float (slot) / (P::numClips - 1));
        ui.p.endEdit();
        if (ui.showPage) ui.showPage ("Clip");
    });
    juce::PopupMenu into;
    for (int i = 0; i < int (table::Import::Count); ++i) if (table::Import (i) != table::Import::Fixed) into.addItem (table::name (table::Import (i)), [this, i] { toWavetable (table::Import (i)); });
    m.addSubMenu ("Convert to a wavetable", into, any);
    if (part) { m.addSeparator(); m.addItem ("Load a sound...", [part, this] { part->showFiles (*this); }); }
    ui.showMenu (m, at);
}

// --- RecordingPart
RecordingPart::RecordingPart (Ui& u, int o)
    : Live (u), view (u, o), osc (o), mode (u, P::osc (o, RecMode), "Loop", "what happens at the end of the loop"), how (u, P::osc (o, RecSlicing), "Slices", "a slice for each key, or one slice that all the keys play"), window (u, P::osc (o, GrnWindow), "Window", "how each grain comes and goes"),
      leave (u, P::osc (o, RecLeave), "Exit", "once the key is up, plays on to the end"), toEnd (u, P::osc (o, RecSliceToEnd), "To end", "a slice plays on to the end of the recording"),
      ownEnv (u, P::osc (o, SetOwnEnv), "Envelope", "this envelope, instead of those of the instrument"),
      follows (u, P::osc (o, GrnTrack), "Key", "grains are shorter for higher notes"), keeps (u, P::osc (o, SpecKeep), "Keep", "the formants stay where they are, whatever the note"),
      strips { { "Marks", [this] { showStrip (0); }, "Where it begins, ends and turns back" }, { "Grains", [this] { showStrip (1); }, "What the grains are like" }, { "Random", [this] { showStrip (2); }, "By how much each grain differs" } }, locate ("LOOK IN A FOLDER...", [this] { lookElsewhere(); }, "Where the instrument is now, or its recordings")
{
    for (juce::Component* c : { (juce::Component*) &view, (juce::Component*) &mode, (juce::Component*) &how, (juce::Component*) &leave, (juce::Component*) &toEnd, (juce::Component*) &window, (juce::Component*) &follows, (juce::Component*) &keeps, (juce::Component*) &strips[0], (juce::Component*) &strips[1], (juce::Component*) &strips[2], (juce::Component*) &ownEnv, (juce::Component*) &locate }) addChildComponent (c);
    view.setVisible (true);
    const auto add = [&] (juce::OwnedArray<Floater>& to, int p, const char* c, const char* h) { addChildComponent (to.add (new Floater (u, P::osc (o, p), c, h))); };
    add (marks, RecStart, "Start", "where a note begins"); add (marks, RecEnd, "End", "where it stops"); add (marks, RecLoopStart, "In", "where the loop begins"); add (marks, RecLoopEnd, "Out", "where it turns back"); add (marks, RecFade, "Fade", "how long both ends of the loop are heard together");
    add (sliced, RecSliceKey, "Key", "the key of the first slice"); add (sliced, RecSlice, "Slice", "which one is played");
    add (cloud, GrnLength, "Length", "of a grain"); add (cloud, GrnPosition, "Offset", "where grains are taken, from the reading head"); add (cloud, GrnBackwards, "Back", "how many grains play backwards"); add (cloud, GrnShape, "Shape", "of the window: from very soft to nearly square");
    add (chance, GrnRandPosition, "Offset", "where each grain begins"); add (chance, GrnRandLength, "Length", "of each grain"); add (chance, GrnRandPitch, "Pitch", "of each grain"); add (chance, GrnRandPan, "Pan", "of each grain"); add (chance, GrnRandWarp, "Warp", "amount for each grain");
    add (bands, SpecLow, "Low", "nothing is heard below"); add (bands, SpecHigh, "High", "nothing is heard above"); add (bands, SpecFormant, "Formant", "moves the timbre without the pitch"); add (bands, SpecHits, "Transients", "how loud the strokes are, apart from what lasts");
    add (envelope, SetDelay, "Delay", "before the envelope begins"); add (envelope, SetAttack, "Attack", ""); add (envelope, SetHold, "Hold", ""); add (envelope, SetDecay, "Decay", ""); add (envelope, SetSustain, "Sustain", ""); add (envelope, SetRelease, "Release", "");
}
void RecordingPart::tick()
{
    const auto now = [&] (int p) { const auto& q = ui.p.parameter (P::osc (osc, p)); return int (q.info().toReal (q.getValue()) + 0.5f); };
    const auto& i = ui.patch().recordings[size_t (osc)].instrument;
    const bool gone = i && i->zones.empty();
    if (now (OscType) != type || now (RecSlicing) != slicing || (now (SetOwnEnv) != 0) != own || gone != lost)
    {
        if (type >= 0 && now (OscType) != type) { ++request; loading = {}; }
        // Slices are asked for and there are none yet: at the attacks. Only when it is asked here, not when a sound arrives.
        const auto& s = ui.patch().recordings[size_t (osc)];
        const bool wanted = slicing == SliceOff && now (RecSlicing) != SliceOff && s.sample && s.slices.empty() && s.sample == heard;
        type = now (OscType); slicing = now (RecSlicing); own = now (SetOwnEnv) != 0; lost = gone;
        arrange();
        if (wanted) view.slice (0);
    }
    heard = ui.patch().recordings[size_t (osc)].sample;
    if (i != lastInstrument) { lastInstrument = i; if (failed != juce::File()) { failed = juce::File(); arrange(); } }
}
void RecordingPart::showStrip (int s) { strip = s; arrange(); }
void RecordingPart::arrange()
{
    const bool grainy = type == TypeGranular && ! compact, spectral = type == TypeSpectral && ! compact;
    if ((strip == 1 && ! grainy && ! spectral) || (strip == 2 && ! grainy)) strip = 0;
    strips[1].setButtonText (spectral ? "Spectrum" : "Grains");
    for (int i = 0; i < 3; ++i) { strips[i].setVisible (grainy || (spectral && i < 2)); strips[i].selected = strip == i; strips[i].repaint(); }
    for (auto* c : cloud) c->setVisible (grainy && strip == 1);
    for (auto* c : chance) c->setVisible (grainy && strip == 2);
    for (auto* c : bands) c->setVisible (spectral && strip == 1);
    window.setVisible (grainy && strip == 1); follows.setVisible (grainy && strip == 1); keeps.setVisible (spectral && strip == 1);
    const bool one = (type == TypeSample || ((grainy || spectral) && strip == 0)) && ! compact, many = type == TypeMultisample && ! compact;
    for (auto* m : marks) m->setVisible (one && slicing == SliceOff && (m != marks.getLast() || type == TypeSample)); // grains and spectra cross over by themselves
    mode.setVisible (one); how.setVisible (one); leave.setVisible (one && slicing == SliceOff); toEnd.setVisible (one && slicing != SliceOff);
    sliced[0]->setVisible (one && slicing == SliceKeys); sliced[1]->setVisible (one && slicing == SliceOne);
    ownEnv.setVisible (many); for (auto* e : envelope) e->setVisible (many && own);
    locate.setVisible (many && (lost || failed != juce::File()));
    resized();
}
void RecordingPart::resized()
{
    auto r = getLocalBounds();
    auto low = r.removeFromBottom (compact ? 0 : 40).withTrimmedTop (compact ? 0 : 4);
    if (! compact && (type == TypeGranular || type == TypeSpectral)) // three rows of settings for one place: their names above
    {
        auto names = r.removeFromBottom (16); r.removeFromBottom (3);
        for (auto& s : strips) s.setBounds (names.removeFromLeft (76).withTrimmedRight (4));
    }
    view.setBounds (r);
    locate.setBounds (r.removeFromBottom (26).withSizeKeepingCentre (150, 20));
    if (type == TypeMultisample)
    {
        ownEnv.setBounds (low.removeFromLeft (72).withTrimmedTop (14)); low.removeFromLeft (6);
        for (auto* e : envelope) e->setBounds (low.removeFromLeft (low.getWidth() / (envelope.size() - envelope.indexOf (e))).withTrimmedRight (3));
        return;
    }
    if (type == TypeGranular || type == TypeSpectral)
    {
        const auto row = [] (juce::OwnedArray<Floater>& all, juce::Rectangle<int> r2) { for (auto* x : all) x->setBounds (r2.removeFromLeft (r2.getWidth() / (all.size() - all.indexOf (x)))); };
        row (chance, low);
        auto rest = low;
        follows.setBounds (rest.removeFromRight (44).withTrimmedTop (14)); rest.removeFromRight (4);
        window.setBounds (rest.removeFromRight (86)); rest.removeFromRight (4);
        row (cloud, rest);
        rest = low; keeps.setBounds (rest.removeFromRight (48).withTrimmedTop (14)); rest.removeFromRight (4);
        row (bands, rest);
    }
    mode.setBounds (low.removeFromLeft (86)); low.removeFromLeft (4);
    how.setBounds (low.removeFromRight (86)); low.removeFromRight (4);
    const auto switches = low.removeFromRight (52).withTrimmedTop (14);
    leave.setBounds (switches); toEnd.setBounds (switches); low.removeFromRight (4);
    for (auto* s : sliced) s->setBounds (low.withWidth (70));
    for (auto* m : marks) m->setBounds (low.removeFromLeft (low.getWidth() / (marks.size() - marks.indexOf (m))).withTrimmedRight (2));
}
void RecordingPart::paint (juce::Graphics&) {}

juce::String RecordingPart::title() const
{
    if (loading.isNotEmpty()) return loading;
    const auto r = ui.p.patch().recordings[size_t (osc)]; // a copy: the patch is one too, gone at the end of the line
    if (type == TypeMultisample) return r.instrument ? utf8 (r.instrument->name) : "Choose an instrument";
    return r.sample ? utf8 (r.sample->name()) : "Choose a sound";
}
juce::Array<juce::File> RecordingPart::files() const
{
    const bool many = type == TypeMultisample;
    auto f = (many ? state::instrumentFolder() : state::sampleFolder()).findChildFiles (juce::File::findFiles, true, many ? "*.sfz;*.SFZ" : type == TypeSpectral ? withPictures : audioFiles);
    f.sort();
    return f;
}
void RecordingPart::showFiles (juce::Component& at)
{
    const bool many = type == TypeMultisample;
    const auto folder = many ? state::instrumentFolder() : state::sampleFolder();
    const juce::String kinds = many ? "*.sfz" : type == TypeSpectral ? withPictures : audioFiles;
    juce::PopupMenu m;
    const std::function<void (const juce::File&, juce::PopupMenu&, int)> add = [&] (const juce::File& from, juce::PopupMenu& into, int depth)
    {
        if (depth > 6) return;
        auto dirs = from.findChildFiles (juce::File::findDirectories, false); dirs.sort();
        for (auto& d : dirs) { juce::PopupMenu sub; add (d, sub, depth + 1); if (sub.getNumItems() > 0) into.addSubMenu (d.getFileName(), sub); }
        auto all = from.findChildFiles (juce::File::findFiles, false, kinds); all.sort();
        for (auto& f : all) into.addItem (f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == title(), [this, f] { load (f); });
    };
    add (folder, m, 0);
    if (m.getNumItems() > 0) m.addSeparator();
    m.addItem ("Load a file...", [this, folder, kinds, many]
    {
        chooser = std::make_unique<juce::FileChooser> (many ? "Load an instrument" : "Load a sound", folder, kinds);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) load (c.getResult()); });
    });
    m.addItem ("Open the folder", [folder] { folder.createDirectory(); folder.revealToUser(); });
    ui.showMenu (m, at);
}
void RecordingPart::step (int by)
{
    const auto all = files();
    if (all.isEmpty()) return;
    int at = all.indexOf (asked);
    if (at < 0) for (int i = 0; i < all.size(); ++i) if (all[i].getFileNameWithoutExtension() == title()) at = i;
    load (all[at < 0 ? (by > 0 ? 0 : all.size() - 1) : (at + by + all.size()) % all.size()]);
}
void RecordingPart::lookElsewhere()
{
    chooser = std::make_unique<juce::FileChooser> ("Where are its recordings?", state::instrumentFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c)
    {
        lookIn (c.getResult());
    });
}
void RecordingPart::lookIn (const juce::File& folder)
{
    const auto i = ui.p.patch().recordings[size_t (osc)].instrument;
    if (! folder.isDirectory() || (! i && failed == juce::File())) return;
    also = folder;
    if (failed != juce::File()) { load (failed); return; }
    const auto name = utf8 (i->file).replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    auto f = state::findInstrument (utf8 (i->file));
    if (! f.existsAsFile()) if (const auto found = folder.findChildFiles (juce::File::findFiles, true, name); ! found.isEmpty()) f = found[0];
    if (f.existsAsFile()) load (f); else tell (ui, name + " is not in " + folder.getFileName() + " either", *this);
}
void RecordingPart::load (const juce::File& f)
{
    asked = f;
    const bool many = f.hasFileExtension ("sfz");
    loading = "Loading " + f.getFileNameWithoutExtension() + "...";
    struct Read { std::shared_ptr<const Sample> sample; state::LoadedInstrument set; juce::String error; sfz::Loop said; std::shared_ptr<const Spectrum> ready; };
    ui.p.replaced (osc); ++request; // the last thing asked for wins
    ui.forThisSound (osc, [f, many, spectral = type == TypeSpectral, also = std::exchange (also, {}), id = request, self = juce::Component::SafePointer<RecordingPart> (this)]() -> std::function<void()>
    {
        auto r = std::make_shared<Read>();
        if (many) { r->set = state::loadInstrument (f, also); r->error = r->set.error; }
        else if (f.hasFileExtension ("png")) r->sample = soundOfPicture (f, r->error);
        else r->sample = state::loadSample (f, r->error, state::longestSample, &r->said);
        if (spectral) r->ready = Spectrum::of (r->sample, stopFlag); // so that nothing waits for it later
        return [=]
        {
            if (self == nullptr || id != self->request) return;
            self->loading = {};
            auto& p = self->ui.p;
            const int o = self->osc;
            const auto set = [&] (int q, float v) { p.setParam (P::osc (o, q), p.parameter (P::osc (o, q)).info().toNorm (v)); };
            if (r->sample)
            {
                const double n = std::max (1, r->sample->length());
                p.beginEdit();
                p.edit ([&] (Patch& x) { auto& y = x.recordings[size_t (o)]; y.sample = r->sample; y.slices.clear(); });
                for (int q : { RecStart, RecEnd, RecLoopStart, RecLoopEnd, RecSlicing }) p.setParam (P::osc (o, q), p.parameter (P::osc (o, q)).getDefaultValue());
                if (self->type != TypeGranular && self->type != TypeSpectral) set (OscType, f.hasFileExtension ("png") ? TypeSpectral : TypeSample);
                // The key it was played at: as the file says, or its name, or the usual one.
                const int named = recording::noteInName (r->sample->name());
                set (RecRoot, r->said.root >= 0 ? float (r->said.root - r->said.tune / 100) : named >= 0 ? float (named) : 60.0f);
                if (r->said.end > r->said.start && r->said.start >= 0) { set (RecLoopStart, float (r->said.start / n)); set (RecLoopEnd, float ((r->said.end + 1) / n)); set (RecMode, ReadMode::Forward); }
                p.endEdit();
                return;
            }
            if (r->set.instrument)
            {
                if (std::exchange (self->failed, juce::File()) != juce::File()) self->arrange();
                p.beginEdit();
                p.edit ([&] (Patch& x) { x.recordings[size_t (o)].instrument = r->set.instrument; });
                set (OscType, TypeMultisample);
                p.endEdit();
                if (const auto& gone = r->set.missing; ! gone.isEmpty())
                    tell (self->ui, juce::String (gone.size()) + (gone.size() == 1 ? " recording of " : " recordings of ") + f.getFileName() + " could not be read (" + gone[0] + (gone.size() > 1 ? ", ..." : "") + "). Right-click the display to look for them in another folder", *self);
                return;
            }
            if (! r->set.missing.isEmpty()) { self->failed = f; self->ui.p.setParam (P::osc (o, OscType), self->ui.p.parameter (P::osc (o, OscType)).info().toNorm (TypeMultisample)); self->arrange(); }
            tell (self->ui, r->error + (self->failed == f ? " Choose the folder they are in with LOOK IN A FOLDER" : ""), *self);
        };
    }, [mine = request, self = juce::Component::SafePointer<RecordingPart> (this)] { if (self && mine == self->request) { self->loading = {}; tell (self->ui, "There is not enough memory for this file", *self); } },
    [mine = request, self = juce::Component::SafePointer<RecordingPart> (this)] { if (self && mine == self->request) self->loading = {}; });
}
}
