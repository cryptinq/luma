#include "ui/Panels.h"

namespace houle
{
using juce::Justification;

// --- WaveView
WaveView::WaveView (Ui& u, int o) : Live (u), osc (o)
{
    setTitle ("Wavetable display");
    setTooltip ("Drag vertically to move through the table");
}
void WaveView::tick()
{
    if (! ui.visible (*this)) return;
    const auto t = ui.patch().tables[size_t (osc)];
    const float n = ui.now (P::osc (osc, P::OscPosition));
    const bool o = ui.p.parameter (P::osc (osc, P::OscOn)).getValue() > 0.5f;
    if (t != table) { table = t; relief = {}; }
    else if (std::fabs (n - shown) < 0.0015f && o == on) return;
    shown = n; on = o;
    repaint();
}
juce::Point<float> WaveView::place (float x, float y, float z) const
{
    const auto a = getLocalBounds().toFloat().reduced (8, 8);
    const float depth = a.getWidth() * 0.22f, rise = a.getHeight() * 0.5f, h = a.getHeight() * 0.2f;
    return { a.getX() + z * depth + x * (a.getWidth() - depth), a.getBottom() - h - z * rise - y * h };
}
void WaveView::drawRelief (const Wavetable& t)
{
    const int scale = 2;
    relief = juce::Image (juce::Image::ARGB, juce::jmax (1, getWidth() * scale), juce::jmax (1, getHeight() * scale), true);
    juce::Graphics g (relief);
    g.addTransform (juce::AffineTransform::scale (float (scale)));
    const int rows = std::min (t.frames(), 40), points = std::max (32, getWidth() / 3);
    for (int k = rows - 1; k >= 0; --k)
    {
        const float z = rows > 1 ? float (k) / float (rows - 1) : 0;
        const float* f = t.frame (rows > 1 ? juce::roundToInt (z * float (t.frames() - 1)) : 0);
        juce::Path p;
        for (int i = 0; i <= points; ++i)
        {
            const auto q = place (float (i) / float (points), f[std::min (kFrameSize - 1, i * kFrameSize / points)], z);
            i == 0 ? p.startNewSubPath (q) : p.lineTo (q);
        }
        auto fill = p;
        fill.lineTo (place (1, -1.2f, z)); fill.lineTo (place (0, -1.2f, z)); fill.closeSubPath();
        g.setColour (theme::panel.interpolatedWith (theme::well, 0.35f + 0.6f * z));
        g.fillPath (fill);
        g.setColour (theme::wave.withAlpha (0.55f - 0.38f * z));
        g.strokePath (p, juce::PathStrokeType (0.9f));
    }
}
void WaveView::paint (juce::Graphics& g)
{
    g.setColour (theme::well);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 3);
    if (! table) return;
    const float pos = std::max (0.0f, shown) * float (table->frames() - 1);
    const bool smooth = ui.p.parameter (P::osc (osc, P::OscSmooth)).getValue() > 0.5f;
    const int i0 = smooth ? int (pos) : juce::roundToInt (pos), i1 = smooth ? std::min (i0 + 1, table->frames() - 1) : i0;
    const float mix = smooth ? pos - float (i0) : 0;
    const float *a = table->frame (i0), *b = table->frame (i1);
    const auto r = getLocalBounds().toFloat().reduced (8);
    if (threeD)
    {
        if (relief.isNull()) drawRelief (*table);
        g.drawImage (relief, getLocalBounds().toFloat());
    }
    else { g.setColour (theme::line); g.drawHorizontalLine (int (r.getCentreY()), r.getX(), r.getRight()); }
    juce::Path p;
    const int points = std::max (32, getWidth());
    const float z = table->frames() > 1 ? pos / float (table->frames() - 1) : 0;
    for (int i = 0; i <= points; ++i)
    {
        const int s = std::min (kFrameSize - 1, i * kFrameSize / points);
        const float y = a[s] + (b[s] - a[s]) * mix, x = float (i) / float (points);
        const auto q = threeD ? place (x, y, z) : juce::Point<float> (r.getX() + x * r.getWidth(), r.getCentreY() - y * r.getHeight() * 0.46f);
        i == 0 ? p.startNewSubPath (q) : p.lineTo (q);
    }
    g.setColour (on ? theme::wave : theme::dim.withAlpha (0.5f));
    g.strokePath (p, juce::PathStrokeType (1.8f));
    if (ui.dragging)
    {
        const bool here = ui.hovered == dropParam();
        g.setColour (sourceColour (ui.dragging).withAlpha (here ? 1.0f : 0.4f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1), 3, here ? 3.0f : 1.2f);
    }
    g.setColour (theme::dim);
    g.setFont (theme::value (10));
    g.drawText (juce::String (juce::roundToInt (pos) + 1) + "/" + juce::String (table->frames()), getLocalBounds().reduced (6, 3), Justification::bottomRight);
}
void WaveView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { parameterMenu (ui, dropParam(), *this); return; }
    start = ui.p.parameter (dropParam()).getValue();
    ui.p.beginEdit();
}
void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) ui.p.parameter (dropParam()).setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, start - float (e.getDistanceFromDragStartY()) * (e.mods.isShiftDown() ? 0.0008f : 0.006f)));
}
void WaveView::mouseUp (const juce::MouseEvent& e) { if (! e.mods.isPopupMenu()) ui.p.endEdit(); }

// --- OscPanel
OscPanel::OscPanel (Ui& u, int o, std::function<void()> f)
    : Live (u), osc (o), select (std::move (f)), on (u, P::osc (o, P::OscOn), juce::String::charToString (juce::juce_wchar ('A' + o))),
      smooth (u, P::osc (o, P::OscSmooth), "SMOOTH", "glides between the images of the table instead of stepping"),
      track (u, P::osc (o, P::OscKeyTrack), "KEY", "the pitch follows the keyboard"),
      table ("", [this] { select(); }), view ("2D", [this] { wave.threeD ^= true; view.setButtonText (wave.threeD ? "2D" : "3D"); wave.refresh(); }, "Flat or relief display"),
      wave (u, o), law (u, P::osc (o, P::OscDetuneLaw), "MODE", "how the detuning is spread between the voices"), stack (u, P::osc (o, P::OscStack), "STACK", "voices doubled at the octave or the fifth"),
      memory (u, P::osc (o, P::OscPhaseMemory), "MEMORY", "a note takes the phase where the oscillator stopped")
{
    for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &smooth, (juce::Component*) &track, (juce::Component*) &table, (juce::Component*) &view, (juce::Component*) &wave,
                                (juce::Component*) &law, (juce::Component*) &stack, (juce::Component*) &memory }) addAndMakeVisible (c);
    const auto add = [&] (int p, const char* c, const char* help = "") { addAndMakeVisible (knobs.add (new Floater (u, P::osc (o, p), c, help))); };
    add (P::OscOctave, "OCT"); add (P::OscSemi, "SEMI"); add (P::OscFine, "FINE"); add (P::OscCoarse, "COARSE", "continuous pitch, the usual target for modulation");
    add (P::OscPhase, "PHASE", "where a note starts in the cycle"); add (P::OscPhaseRandom, "RANDOM", "how much the starting phase varies");
    add (P::OscUnison, "UNISON", "number of voices"); add (P::OscDetune, "DETUNE"); add (P::OscBlend, "BLEND", "balance between the central voices and the others");
    add (P::OscWidth, "WIDTH", "stereo spread of the voices"); add (P::OscDetuneRange, "RANGE", "detuning reached when Detune is at its maximum"); add (P::OscPosSpread, "SPREAD", "each voice reads another image of the table");
    add (P::OscPosition, "TABLE POS"); add (P::OscPan, "PAN"); add (P::OscLevel, "LEVEL");
}
void OscPanel::setExpanded (bool b)
{
    expanded = b;
    for (int i = 0; i < knobs.size(); ++i) knobs[i]->setVisible (b || i >= 12);
    for (juce::Component* c : { (juce::Component*) &smooth, (juce::Component*) &track, (juce::Component*) &view, (juce::Component*) &law, (juce::Component*) &stack, (juce::Component*) &memory }) c->setVisible (b);
    resized();
    repaint();
}
void OscPanel::tick()
{
    if (const auto& t = ui.patch().tables[size_t (osc)]; t && tableName != juce::String::fromUTF8 (t->name().c_str())) { tableName = juce::String::fromUTF8 (t->name().c_str()); table.setButtonText (tableName); }
}
void OscPanel::mouseDown (const juce::MouseEvent&) { select(); }
void OscPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds());
    if (expanded) { g.setColour (theme::wave.withAlpha (0.6f)); g.fillRoundedRectangle (getLocalBounds().toFloat().removeFromTop (2), 1); }
}
void OscPanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    on.setBounds (top.removeFromLeft (26));
    top.removeFromLeft (4);
    if (expanded)
    {
        view.setBounds (top.removeFromRight (30)); top.removeFromRight (4);
        smooth.setBounds (top.removeFromRight (58)); top.removeFromRight (4);
        track.setBounds (top.removeFromRight (36)); top.removeFromRight (4);
    }
    table.setBounds (top);
    r.removeFromTop (6);
    if (! expanded)
    {
        wave.setBounds (r.removeFromTop (110));
        r.removeFromTop (8);
        const int h = r.getHeight() / 3;
        for (int i = 12; i < 15; ++i) knobs[i]->setBounds (r.removeFromTop (h).withSizeKeepingCentre (76, std::min (h, 72)));
        return;
    }
    const int row = 64;
    auto rows = r.removeFromBottom (row * 3 + 4);
    wave.setBounds (r.withTrimmedBottom (4));
    const int w = rows.getWidth() / 7;
    const auto line = [&] (int first, int count, juce::Component* a, juce::Component* b)
    {
        auto l = rows.removeFromTop (row);
        for (int i = 0; i < count; ++i) knobs[first + i]->setBounds (l.removeFromLeft (w));
        if (a) a->setBounds (l.removeFromTop (30).reduced (2, 0));
        l.removeFromTop (2);
        if (b) b->setBounds (l.removeFromTop (30).reduced (2, 0));
    };
    line (0, 6, &memory, nullptr);
    line (6, 6, &law, &stack);
    line (12, 3, nullptr, nullptr);
}

OscPage::OscPage (Ui& ui)
{
    for (int i = 0; i < P::numOscs; ++i) addAndMakeVisible (oscs.add (new OscPanel (ui, i, [this, i] { choose (i); })));
    choose (0);
}
void OscPage::choose (int i) { chosen = i; for (int k = 0; k < oscs.size(); ++k) oscs[k]->setExpanded (k == i); resized(); }
void OscPage::resized()
{
    auto r = getLocalBounds();
    r.removeFromLeft (128); r.removeFromRight (344); r.removeFromBottom (68);
    for (int i = 0; i < oscs.size(); ++i)
    {
        oscs[i]->setBounds (r.removeFromLeft (i == chosen ? r.getWidth() - (oscs.size() - 1 - i) * 156 : 148));
        r.removeFromLeft (8);
    }
}

// --- Macros
struct MacroPanel::Name final : juce::Label
{
    Name (Ui& u, int i) : ui (u), index (i)
    {
        setEditable (false, true);
        setFont (theme::label (10.5f));
        setJustificationType (Justification::centred);
        setColour (textColourId, theme::text);
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        setTooltip ("Drag onto a control to modulate it. Double-click to rename. Right-click for more.");
        setMinimumHorizontalScale (0.8f);
        onTextChange = [this] { const auto t = getText().trim().toStdString(); ui.p.edit ([&] (Patch& p) { p.macroNames[size_t (index)] = t; }); };
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) { Label::mouseDown (e); return; }
        juce::PopupMenu m;
        m.addItem ("Rename", [this] { showEditor(); });
        m.addItem ("Apply to its targets, then remove", ui.countFrom (Source::Macro1 + index) > 0, false, [this] { ui.p.bakeMacro (index); });
        ui.showMenu (m, *this);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        if (! ui.dragging && e.getDistanceFromDragStart() > 4) ui.dragStart (Source::Macro1 + index);
        ui.dragMove (ui.root.getLocalPoint (this, e.getPosition()));
    }
    void mouseUp (const juce::MouseEvent& e) override { if (ui.dragging) ui.dragEnd (ui.root.getLocalPoint (this, e.getPosition())); else Label::mouseUp (e); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::well);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1, 0), 3);
        g.setColour (sourceColour (Source::Macro1));
        g.fillRoundedRectangle (1, 0, 3, float (getHeight()), 1.5f);
        Label::paint (g);
    }
    Ui& ui;
    int index;
};
MacroPanel::MacroPanel (Ui& u) : Live (u)
{
    for (int i = 0; i < P::numMacros; ++i)
    {
        addAndMakeVisible (knobs.add (new Floater (u, P::macro (i), {})));
        addAndMakeVisible (names.add (new Name (u, i)));
    }
}
MacroPanel::~MacroPanel() = default;
void MacroPanel::tick()
{
    for (int i = 0; i < names.size(); ++i)
    {
        const auto& n = ui.patch().macroNames[size_t (i)];
        const auto t = n.empty() ? "Macro " + juce::String (i + 1) : juce::String::fromUTF8 (n.c_str());
        if (names[i]->getText() != t && ! names[i]->isBeingEdited()) names[i]->setText (t, juce::dontSendNotification);
    }
}
void MacroPanel::paint (juce::Graphics& g) { drawPanel (g, getLocalBounds(), "MACROS"); }
void MacroPanel::resized()
{
    auto r = getLocalBounds().withTrimmedTop (24).reduced (4, 2);
    const int h = r.getHeight() / 2, w = r.getWidth() / 4;
    for (int i = 0; i < knobs.size(); ++i)
    {
        auto c = juce::Rectangle<int> (r.getX() + i % 4 * w, r.getY() + i / 4 * h, w, h);
        names[i]->setBounds (c.removeFromBottom (18).reduced (2, 1));
        knobs[i]->setBounds (c);
    }
}

// --- Modulators
struct ModPanel::EnvPane final : juce::Component
{
    EnvPane (Ui& u, int e) : editor (u, e), sync (u, P::env (e, P::EnvSync), "SYNC", "stages last a subdivision of the beat"),
                             legato (u, P::env (e, P::EnvLegatoInvert), "LEGATO INV", "does the opposite of what Legato says")
    {
        addAndMakeVisible (editor); addAndMakeVisible (sync); addAndMakeVisible (legato);
        const auto add = [&] (int p, const char* c) { addAndMakeVisible (knobs.add (new Floater (u, P::env (e, p), c))); };
        add (P::EnvAttack, "ATTACK"); add (P::EnvHold, "HOLD"); add (P::EnvDecay, "DECAY"); add (P::EnvSustain, "SUSTAIN"); add (P::EnvRelease, "RELEASE");
        add (P::EnvCurveA, "A CURVE"); add (P::EnvCurveD, "D CURVE"); add (P::EnvCurveR, "R CURVE");
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto right = r.removeFromRight (330);
        r.removeFromRight (6);
        editor.setBounds (r);
        const int h = right.getHeight() / 2, w = right.getWidth() / 5;
        auto top = right.removeFromTop (h);
        for (int i = 0; i < 5; ++i) knobs[i]->setBounds (top.removeFromLeft (w));
        for (int i = 5; i < 8; ++i) knobs[i]->setBounds (right.removeFromLeft (w));
        right.reduce (4, 8);
        sync.setBounds (right.removeFromTop (24));
        right.removeFromTop (6);
        legato.setBounds (right.removeFromTop (24));
    }
    EnvEditor editor;
    Switch sync, legato;
    juce::OwnedArray<Floater> knobs;
};

struct ModPanel::LfoPane final : juce::Component, Live
{
    LfoPane (Ui& u, int l)
        : Live (u), index (l),
          editor (u, [&u, l] { return u.patch().lfos[size_t (l)]; }, [&u, l] (const Shape& s) { u.p.edit ([&] (Patch& p) { p.lfos[size_t (l)] = s; }); }),
          mode (u, P::lfo (l, P::LfoMode), "TRIGGER"), division (u, P::lfo (l, P::LfoDivision), "RATE"), direction (u, P::lfo (l, P::LfoDirection), "DIRECTION"),
          sync (u, P::lfo (l, P::LfoSync), "BPM", "rate in subdivisions of the beat"), triplet (u, P::lfo (l, P::LfoTriplet), "TRIP"), dotted (u, P::lfo (l, P::LfoDotted), "DOT"),
          ten (u, P::lfo (l, P::LfoTimesTen), "x10", "ten times faster, up to 1000 Hz"), host (u, P::lfo (l, P::LfoHost), "ANCHOR", "stays aligned with the song position"),
          mono (u, P::lfo (l, P::LfoMono), "MONO", "one LFO shared by all the voices"),
          rate (u, P::lfo (l, P::LfoRate), "RATE"), phase (u, P::lfo (l, P::LfoPhase), "PHASE"), rise (u, P::lfo (l, P::LfoRise), "RISE", "time to reach full depth"),
          delay (u, P::lfo (l, P::LfoDelay), "DELAY"), smooth (u, P::lfo (l, P::LfoSmooth), "SMOOTH"), menu ("SHAPES", [this] { editor.showMenu (menu); }, "Library of shapes"),
          snap ("SNAP", [this] { editor.snap = snap.selected = ! snap.selected; snap.repaint(); }, "Points stick to the grid. Alt does the opposite while dragging")
    {
        editor.colour = sourceColour (Source::Lfo1 + l);
        editor.position = [&u, l] { return u.countFrom (Source::Lfo1 + l) > 0 ? u.p.engine.shownLfoPosition (l) : -1.0f; };
        for (juce::Component* c : { (juce::Component*) &editor, (juce::Component*) &mode, (juce::Component*) &division, (juce::Component*) &direction, (juce::Component*) &sync, (juce::Component*) &triplet, (juce::Component*) &dotted,
                                    (juce::Component*) &ten, (juce::Component*) &host, (juce::Component*) &mono, (juce::Component*) &rate, (juce::Component*) &phase, (juce::Component*) &rise, (juce::Component*) &delay, (juce::Component*) &smooth,
                                    (juce::Component*) &menu, (juce::Component*) &snap }) addAndMakeVisible (c);
        snap.selected = true;
        const char* names[] = { "EDIT", "STEP", "RAMP", "TRI", "SINE" };
        const char* helps[] = { "Move and add points", "Draw steps", "Draw ramps", "Draw triangles", "Draw sines" };
        for (int i = 0; i < 5; ++i)
        {
            auto* b = tools.add (new Push (names[i], [this, i] { choose (i); }, helps[i]));
            b->colour = editor.colour;
            addAndMakeVisible (b);
        }
        choose (0);
        for (int axis = 0; axis < 2; ++axis)
            addAndMakeVisible (grids.add (new Push ("", [this, axis]
            {
                juce::PopupMenu m;
                for (int n : { 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, 32 }) m.addItem (juce::String (n), true, n == (axis ? editor.gridY : editor.gridX), [this, axis, n] { (axis ? editor.gridY : editor.gridX) = n; labels(); });
                ui.showMenu (m, *grids[axis]);
            }, axis ? "Vertical divisions of the grid" : "Horizontal divisions of the grid")));
        labels();
        tick();
    }
    void labels() { grids[0]->setButtonText ("X " + juce::String (editor.gridX)); grids[1]->setButtonText ("Y " + juce::String (editor.gridY)); editor.repaint(); }
    void choose (int t) { editor.tool = ShapeEditor::Tool (t); for (int i = 0; i < tools.size(); ++i) { tools[i]->selected = i == t; tools[i]->repaint(); } editor.repaint(); }
    void tick() override
    {
        const auto on = [&] (int p) { return ui.p.parameter (P::lfo (index, p)).getValue() > 0.5f; };
        const bool s = on (P::LfoSync), free = ui.p.parameter (P::lfo (index, P::LfoMode)).getValue() < 0.25f;
        division.setVisible (s); triplet.setVisible (s); dotted.setVisible (s);
        rate.setVisible (! s); ten.setVisible (! s);
        host.setEnabled (free); host.setAlpha (free ? 1.0f : 0.4f);
        if (const bool env = ui.p.parameter (P::lfo (index, P::LfoMode)).getValue() > 0.75f; env != editor.canLoop) { editor.canLoop = env; editor.repaint(); }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto right = r.removeFromRight (330);
        r.removeFromRight (6);
        auto bar = r.removeFromTop (20);
        for (auto* t : tools) { t->setBounds (bar.removeFromLeft (46)); bar.removeFromLeft (3); }
        bar.removeFromLeft (8);
        snap.setBounds (bar.removeFromLeft (46)); bar.removeFromLeft (3);
        for (auto* b : grids) { b->setBounds (bar.removeFromLeft (40)); bar.removeFromLeft (3); }
        menu.setBounds (bar.removeFromRight (64));
        r.removeFromTop (4);
        editor.setBounds (r);

        auto left = right.removeFromLeft (110);
        right.removeFromLeft (8);
        mode.setBounds (left.removeFromTop (34)); left.removeFromTop (6);
        auto rateRow = left.removeFromTop (34);
        division.setBounds (rateRow); left.removeFromTop (5);
        auto s = left.removeFromTop (20);
        sync.setBounds (s.removeFromLeft (34)); s.removeFromLeft (3);
        ten.setBounds (s.withWidth (36));
        triplet.setBounds (s.removeFromLeft (36)); s.removeFromLeft (3); dotted.setBounds (s.removeFromLeft (34));
        left.removeFromTop (6);
        direction.setBounds (left.removeFromTop (34)); left.removeFromTop (6);
        auto b = left.removeFromTop (20);
        host.setBounds (b.removeFromLeft (56)); b.removeFromLeft (4); mono.setBounds (b);
        const int h = right.getHeight() / 2, w = right.getWidth() / 3;
        auto top = right.removeFromTop (h);
        phase.setBounds (top.removeFromLeft (w)); rise.setBounds (top.removeFromLeft (w)); delay.setBounds (top.removeFromLeft (w));
        smooth.setBounds (right.removeFromLeft (w)); rate.setBounds (right.removeFromLeft (w));
    }
    int index;
    ShapeEditor editor;
    Choice mode, division, direction;
    Switch sync, triplet, dotted, ten, host, mono;
    Floater rate, phase, rise, delay, smooth;
    Push menu, snap;
    juce::OwnedArray<Push> tools, grids;
};

ModPanel::ModPanel (Ui& u) : Live (u)
{
    for (int i = 0; i < P::numEnvs; ++i) tabs.add (new ModTab (u, Source::Env1 + i, "ENV " + juce::String (i + 1), [this, i] { choose (Source::Env1 + i); }));
    for (int i = 0; i < P::numLfos; ++i)
    {
        auto* t = tabs.add (new ModTab (u, Source::Lfo1 + i, "LFO " + juce::String (i + 1), [this, i] { choose (Source::Lfo1 + i); }));
        t->copied = [this, i] (juce::Point<int> at)
        {
            for (int k = 0; k < P::numLfos; ++k)
                if (auto* to = tabs[P::numEnvs + k]; k != i && to->isVisible() && to->getBounds().contains (getLocalPoint (&ui.root, at)))
                {
                    ui.p.beginEdit();
                    ui.p.edit ([&] (Patch& p) { p.lfos[size_t (k)] = p.lfos[size_t (i)]; });
                    for (int q = 0; q < P::LfoParams; ++q) ui.p.setParam (P::lfo (k, q), ui.p.parameter (P::lfo (i, q)).getValue());
                    ui.p.endEdit();
                    choose (Source::Lfo1 + k);
                }
        };
        t->setTooltip (t->getTooltip() + ". With Alt, drop it on another LFO to copy it there");
    }
    for (auto* t : tabs) addAndMakeVisible (t);
    const std::pair<int, const char*> small[] = { { Source::Velocity, "VEL" }, { Source::NoteNumber, "NOTE" }, { Source::ModWheel, "MOD" }, { Source::PitchBend, "BEND" }, { Source::ChannelPressure, "AT" },
                                                  { Source::Random1, "RND 1" }, { Source::Random2, "RND 2" }, { Source::Alternate1, "ALT" } };
    for (auto& [s, n] : small) addAndMakeVisible (others.add (new ModTab (u, s, n)));
    choose (Source::Env1);
}
ModPanel::~ModPanel() = default;
void ModPanel::choose (int s)
{
    chosen = s;
    for (auto* t : tabs) { t->selected = t->source == s; t->repaint(); }
    pane.reset();
    if (s <= Source::Env4) pane = std::make_unique<EnvPane> (ui, s - Source::Env1);
    else pane = std::make_unique<LfoPane> (ui, s - Source::Lfo1);
    addAndMakeVisible (*pane);
    resized();
}
void ModPanel::tick()
{
    // The last LFOs appear when the one before is used.
    int n = 6;
    for (int i = 5; i < P::numLfos; ++i) if (ui.countFrom (Source::Lfo1 + i) > 0 || ui.countFrom (Source::LfoY1 + i) > 0) n = std::min (P::numLfos, i + 2);
    if (n != visibleLfos) { visibleLfos = n; resized(); }
}
void ModPanel::paint (juce::Graphics& g) { drawPanel (g, getLocalBounds()); }
void ModPanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto bar = r.removeFromTop (22);
    auto small = bar.removeFromRight (8 * 41);
    const int w = (bar.getWidth() - 10) / (P::numEnvs + visibleLfos);
    for (int i = 0; i < tabs.size(); ++i)
    {
        const bool shown = i < P::numEnvs + visibleLfos;
        tabs[i]->setVisible (shown);
        if (shown) tabs[i]->setBounds (bar.removeFromLeft (w).withTrimmedRight (3));
    }
    for (auto* t : others) t->setBounds (small.removeFromLeft (41).withTrimmedRight (3));
    r.removeFromTop (6);
    if (pane) pane->setBounds (r);
}

// --- Voices and keyboard
VoicePanel::VoicePanel (Ui& u)
    : ui (u), mono (u, P::Mono, "MONO"), legato (u, P::Legato, "LEGATO", "tied notes do not restart the envelopes"), always (u, P::PortaAlways, "ALWAYS", "glides even between separate notes"),
      scaled (u, P::PortaScaled, "SCALED", "the glide lasts longer for wider intervals"), time (u, P::PortaTime, "PORTA"), curve (u, P::PortaCurve, "CURVE"), voices (u, P::Polyphony, "POLY"),
      keys (u.p.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    for (juce::Component* c : { (juce::Component*) &mono, (juce::Component*) &legato, (juce::Component*) &always, (juce::Component*) &scaled, (juce::Component*) &time, (juce::Component*) &curve, (juce::Component*) &voices, (juce::Component*) &keys }) addAndMakeVisible (c);
    keys.setKeyWidth (17);
    keys.setLowestVisibleKey (24);
    keys.setScrollButtonsVisible (true);
    keys.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffd9e2d0));
    keys.setColour (juce::MidiKeyboardComponent::blackNoteColourId, theme::well);
    keys.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, theme::action);
    keys.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, theme::action.withAlpha (0.3f));
    keys.setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, theme::panel);
    keys.setColour (juce::MidiKeyboardComponent::upDownButtonArrowColourId, theme::text);
    keys.setTitle ("Keyboard");
}
VoicePanel::~VoicePanel() = default;
void VoicePanel::paint (juce::Graphics& g) { drawPanel (g, getLocalBounds()); }
void VoicePanel::resized()
{
    auto r = getLocalBounds().reduced (4, 2);
    for (auto* k : { &voices, &time, &curve }) k->setBounds (r.removeFromLeft (54));
    r.removeFromLeft (4);
    auto b = r.removeFromLeft (120).reduced (0, 5);
    auto top = b.removeFromTop (b.getHeight() / 2);
    mono.setBounds (top.removeFromLeft (58).reduced (0, 1)); legato.setBounds (top.withTrimmedLeft (4).reduced (0, 1));
    always.setBounds (b.removeFromLeft (58).reduced (0, 1)); scaled.setBounds (b.withTrimmedLeft (4).reduced (0, 1));
    r.removeFromLeft (8);
    keys.setBounds (r);
}

// --- Matrix
static void sourceMenu (Ui& ui, juce::Component& at, int now, std::function<void (int)> chosen)
{
    juce::PopupMenu m, audio;
    m.addItem ("None", true, now == 0, [chosen] { chosen (0); });
    for (int s = 1; s < Source::Count; ++s) (sourceInfo (s).audio ? audio : m).addItem (sourceInfo (s).name, true, s == now, [chosen, s] { chosen (s); });
    m.addSubMenu ("Audio", audio);
    ui.showMenu (m, at);
}
static void destinationMenu (Ui& ui, juce::Component& at, int now, std::function<void (int)> chosen)
{
    // Grouped by the first words of the names: "Osc A", "LFO 3", "Env 1"...
    juce::PopupMenu m;
    std::vector<std::pair<juce::String, juce::PopupMenu>> groups;
    for (int i = 0; i < P::Count; ++i)
    {
        const auto& info = registry()[size_t (i)];
        if (! info.modulatable) continue;
        const juce::String name (info.name);
        const auto words = juce::StringArray::fromTokens (name, " ", "");
        const juce::String group = P::isMatrix (i) ? "Matrix" : P::isMacro (i) ? "Macros" : i < P::GlobalCount ? "Global" : words[0] + (words[1].length() < 3 ? " " + words[1] : juce::String());
        auto g = std::find_if (groups.begin(), groups.end(), [&] (auto& x) { return x.first == group; });
        if (g == groups.end()) g = groups.insert (groups.end(), { group, {} });
        g->second.addItem (name.startsWith (group) && name != group ? name.substring (group.length()).trim() : name, true, i == now, [chosen, i] { chosen (i); });
    }
    m.addItem ("None", true, now < 0, [chosen] { chosen (-1); });
    for (auto& [n, g] : groups) m.addSubMenu (n, g);
    ui.showMenu (m, at);
}

struct MatrixPage::Row final : juce::Component, Live
{
    Row (Ui& u, int l)
        : Live (u), line (l),
          on ("", [this] { change ([] (Route& r) { r.on ^= true; }); }, "Line on or off"),
          source ("", [this] { sourceMenu (ui, source, route().source, [this] (int s) { change ([s] (Route& r) { r.source = s; }); }); }, "Source"),
          curve ("", [this] { editCurve (false); }, "Curve applied to the source"),
          polarity ("", [this] { change ([] (Route& r) { r.bipolar ^= true; }); }, "One way, or both sides of the control"),
          dest ("", [this] { destinationMenu (ui, dest, route().dest, [this] (int d) { change ([d] (Route& r) { r.dest = d; }); }); }, "Destination"),
          aux ("", [this] { sourceMenu (ui, aux, route().aux, [this] (int s) { change ([s] (Route& r) { r.aux = s; }); }); }, "Auxiliary source: it multiplies the first one"),
          auxCurve ("", [this] { editCurve (true); }, "Curve applied to the auxiliary source"),
          invert ("INV", [this] { change ([] (Route& r) { r.invert ^= true; }); }, "Inverts the auxiliary source"),
          remove ("x", [this] { ui.p.removeRoute (line); }, "Clears the line")
    {
        for (auto* c : { &on, &source, &curve, &polarity, &dest, &aux, &auxCurve, &invert, &remove }) addAndMakeVisible (c);
        remove.flat = true;
        refresh();
    }
    const Route& route() const { return const_cast<Row*> (this)->ui.patch().routes[size_t (line)]; }
    void change (std::function<void (Route&)> f) { ui.p.edit ([this, f] (Patch& p) { f (p.routes[size_t (line)]); }); }
    void editCurve (bool second)
    {
        auto e = std::make_unique<ShapeEditor> (ui, [this, second] { const auto& r = route(); return second ? r.auxCurve : r.curve; },
                                                [this, second] (const Shape& s) { change ([&] (Route& r) { (second ? r.auxCurve : r.curve) = s; }); });
        e->setSize (220, 180);
        e->colour = sourceColour (second ? route().aux : route().source);
        juce::CallOutBox::launchAsynchronously (std::move (e), ui.root.getLocalArea (this, (second ? auxCurve : curve).getBounds()), &ui.root);
    }
    void refresh()
    {
        const auto& r = route();
        on.setButtonText (juce::String (line + 1)); on.selected = r.used() && r.on; on.colour = sourceColour (r.source);
        source.setButtonText (r.source ? sourceInfo (r.source).name : "-");
        dest.setButtonText (r.dest >= 0 ? juce::String (registry()[size_t (r.dest)].name) : juce::String ("-"));
        aux.setButtonText (r.aux ? sourceInfo (r.aux).name : "-");
        polarity.setButtonText (r.bipolar ? "BI" : "UNI");
        invert.selected = r.invert;
        repaint();
    }
    void tick() override
    {
        if (! ui.visible (*this)) return;
        if (version != ui.p.version()) { version = ui.p.version(); refresh(); }
        const float a = ui.p.parameter (P::matrix (line)).getValue(), l = route().used() ? ui.p.engine.shownSource (route().source) : 0;
        if (a != amount || std::fabs (l - level) > 0.01f) { amount = a; level = l; repaint (bar()); }
    }
    juce::Rectangle<int> bar() const { return { 268, 2, 190, getHeight() - 4 }; }
    void drawCurve (juce::Graphics& g, juce::Rectangle<int> b, const Shape& s, juce::Colour c)
    {
        juce::Path p;
        const auto r = b.toFloat().reduced (5, 4);
        for (int i = 0; i <= 20; ++i) { const float x = float (i) / 20; const juce::Point<float> q (r.getX() + x * r.getWidth(), r.getBottom() - s.at (x) * r.getHeight()); i ? p.lineTo (q) : p.startNewSubPath (q); }
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (1.4f));
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (line % 2 ? theme::panel : theme::panel.darker (0.12f));
        if (highlighted) { g.setColour (theme::action.withAlpha (0.25f)); g.fillAll(); }
        g.setColour (theme::dim.withAlpha (0.7f));
        for (int i = 0; i < 3; ++i) g.fillRect (6, 8 + i * 4, 9, 1);
        const auto b = bar().toFloat();
        g.setColour (theme::well);
        g.fillRoundedRectangle (b, 3);
        const auto& r = route();
        const float mid = b.getCentreX(), x = b.getX() + ui.p.parameter (P::matrix (line)).getValue() * b.getWidth();
        const auto c = r.used() ? sourceColour (r.source).withAlpha (r.on ? 0.85f : 0.3f) : theme::line;
        g.setColour (c.withMultipliedAlpha (0.6f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (std::min (mid, x), b.getY() + 2, std::max (mid, x), b.getBottom() - 2));
        if (r.used() && r.on) // what the line adds right now
        {
            const float s = level - (r.bipolar ? 0.5f : 0.0f);
            g.setColour (theme::text);
            g.fillRect (mid + (x - mid) * s - 1, b.getY() + 2, 2.0f, b.getHeight() - 4);
        }
        g.setColour (theme::line); g.drawVerticalLine (int (mid), b.getY(), b.getBottom());
        g.setColour (theme::text);
        g.setFont (theme::value (11));
        g.drawText (ui.p.parameter (P::matrix (line)).getText (ui.p.parameter (P::matrix (line)).getValue(), 0), bar().reduced (6, 0), Justification::centredRight);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        const auto& r = route();
        drawCurve (g, curve.getBounds(), r.curve, r.source ? sourceColour (r.source) : theme::line);
        drawCurve (g, auxCurve.getBounds(), r.auxCurve, r.aux ? sourceColour (r.aux) : theme::line);
    }
    void resized() override
    {
        const int h = getHeight() - 4;
        on.setBounds (22, 2, 28, h); source.setBounds (56, 2, 150, h); curve.setBounds (212, 2, 50, h);
        polarity.setBounds (464, 2, 40, h); dest.setBounds (510, 2, 260, h); aux.setBounds (776, 2, 150, h);
        auxCurve.setBounds (932, 2, 50, h); invert.setBounds (988, 2, 40, h); remove.setBounds (1034, 2, 24, h);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = false; moving = false;
        if (bar().contains (e.getPosition()))
        {
            if (e.mods.isPopupMenu()) { parameterMenu (ui, P::matrix (line), *this); return; }
            if (e.mods.isCommandDown()) { ui.p.setParam (P::matrix (line), 0.5f); return; }
            dragging = true; from = ui.p.parameter (P::matrix (line)).getValue();
            ui.p.beginEdit();
        }
        else moving = e.x < 20;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging) ui.p.parameter (P::matrix (line)).setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, from + float (e.getDistanceFromDragStartX()) / float (bar().getWidth()) * (e.mods.isShiftDown() ? 0.1f : 1.0f)));
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging) ui.p.endEdit();
        if (moving) if (const int to = juce::jlimit (0, P::numRoutes - 1, (getY() + e.y) / getHeight()); to != line) ui.p.moveRoute (line, to);
        dragging = moving = false;
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! bar().contains (e.getPosition())) return;
        field = std::make_unique<juce::TextEditor>();
        addAndMakeVisible (*field);
        field->setBounds (bar().withTrimmedLeft (100));
        field->setFont (theme::value (11));
        field->setText (ui.p.parameter (P::matrix (line)).getText (ui.p.parameter (P::matrix (line)).getValue(), 0), false);
        field->selectAll(); field->grabKeyboardFocus();
        const auto close = [this] { juce::MessageManager::callAsync ([s = SafePointer<Row> (this)] { if (s) s->field.reset(); }); };
        field->onReturnKey = [this, close] { float n; if (registry()[size_t (P::matrix (line))].parse (field->getText().toStdString(), n)) ui.p.setParam (P::matrix (line), n); close(); };
        field->onEscapeKey = close; field->onFocusLost = close;
    }
    int line, version = -1;
    float amount = -1, level = 0, from = 0;
    bool dragging = false, moving = false, highlighted = false;
    Push on, source, curve, polarity, dest, aux, auxCurve, invert, remove;
    std::unique_ptr<juce::TextEditor> field;
};

MatrixPage::MatrixPage (Ui& u) : ui (u)
{
    for (int i = 0; i < P::numRoutes; ++i) list.addAndMakeVisible (rows.add (new Row (u, i)));
    view.setViewedComponent (&list, false);
    view.setScrollBarsShown (true, false);
    addAndMakeVisible (view);
    using Order = Processor::RouteOrder;
    for (auto& [n, o] : { std::pair { "SOURCE", Order::Source }, { "AMOUNT", Order::Amount }, { "DESTINATION", Order::Dest } })
    {
        addAndMakeVisible (headers.add (new Push (n, [&u, o = o] { u.p.sortRoutes (o); }, "Sort the lines by this column")));
        headers.getLast()->flat = true;
    }
}
MatrixPage::~MatrixPage() = default;
void MatrixPage::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds());
    g.setColour (theme::dim);
    g.setFont (theme::label (11));
    const int x = view.getX();
    g.drawText ("CURVE", x + 212, 4, 50, 20, Justification::centred);
    g.drawText ("AUX SOURCE", x + 776, 4, 150, 20, Justification::centred);
    g.drawText ("CURVE", x + 932, 4, 50, 20, Justification::centred);
}
void MatrixPage::resized()
{
    auto r = getLocalBounds().reduced (8, 4);
    r = r.withSizeKeepingCentre (1076, r.getHeight());
    auto top = r.removeFromTop (22);
    view.setBounds (r);
    headers[0]->setBounds (top.getX() + 56, top.getY(), 150, 20);
    headers[1]->setBounds (top.getX() + 268, top.getY(), 190, 20);
    headers[2]->setBounds (top.getX() + 510, top.getY(), 260, 20);
    list.setSize (1062, P::numRoutes * 25);
    for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * 25, 1062, 25);
}
void MatrixPage::show (int line)
{
    for (auto* r : rows) { r->highlighted = r->line == line; r->repaint(); }
    view.setViewPosition (0, std::max (0, line * 25 - view.getHeight() / 2));
}

// --- Global
GlobalPage::GlobalPage (Ui& u)
    : ui (u), quality (u, P::Quality, "OVERSAMPLING", "more is cleaner and costs more"), offline (u, P::OfflineQuality, "WHEN EXPORTING", "oversampling used when the host renders faster than real time"),
      steal (u, P::StealPriority, "VOICE STEALING", "which note stops when there are too many"), same (u, P::SameNote, "ONE VOICE PER NOTE", "playing a note again replaces it"),
      velocity (u, [&u] { return u.patch().velocity; }, [&u] (const Shape& s) { u.p.edit ([&] (Patch& p) { p.velocity = s; }); }),
      note (u, [&u] { return u.patch().note; }, [&u] (const Shape& s) { u.p.edit ([&] (Patch& p) { p.note = s; }); })
{
    for (juce::Component* c : { (juce::Component*) &quality, (juce::Component*) &offline, (juce::Component*) &steal, (juce::Component*) &same, (juce::Component*) &velocity, (juce::Component*) &note, (juce::Component*) &calm }) addAndMakeVisible (c);
    velocity.colour = sourceColour (Source::Velocity); velocity.setTitle ("Velocity curve");
    note.colour = sourceColour (Source::NoteNumber); note.setTitle ("Note curve");
    const auto add = [&] (int p, const char* c, const char* h = "") { addAndMakeVisible (knobs.add (new Floater (u, p, c, h))); };
    add (P::Polyphony, "POLYPHONY"); add (P::MainTuning, "TUNING"); add (P::Amp, "AMP", "level of the voices, before the effects"); add (P::BendUp, "BEND UP"); add (P::BendDown, "BEND DOWN");
    for (int z : { 75, 100, 125, 150, 200 })
        addAndMakeVisible (zooms.add (new Push (juce::String (z) + " %", [this, z]
        {
            if (auto* e = findParentComponentOfClass<juce::AudioProcessorEditor>()) e->setSize (1200 * z / 100, 760 * z / 100);
        }, "Size of the window")));
    calm.setToggleState (u.reducedMotion, juce::dontSendNotification);
    calm.setColour (juce::ToggleButton::textColourId, theme::text);
    calm.setTooltip ("Displays are refreshed four times per second instead of sixty");
    calm.onClick = [this] { ui.reducedMotion = calm.getToggleState(); };
}
GlobalPage::~GlobalPage() = default;
void GlobalPage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    drawPanel (g, r.removeFromLeft (380), "VOICES"); r.removeFromLeft (8);
    drawPanel (g, r.removeFromLeft (390), "VELOCITY AND NOTE CURVES"); r.removeFromLeft (8);
    drawPanel (g, r, "WINDOW");
    g.setColour (theme::dim);
    g.setFont (theme::label (11));
    g.drawText ("Velocity", velocity.getX(), velocity.getY() - 16, 100, 14, Justification::centredLeft);
    g.drawText ("Note", note.getX(), note.getY() - 16, 100, 14, Justification::centredLeft);
}
void GlobalPage::resized()
{
    auto r = getLocalBounds();
    auto a = r.removeFromLeft (380).withTrimmedTop (28).reduced (10, 4); r.removeFromLeft (8);
    auto row = a.removeFromTop (84);
    for (auto* k : knobs) k->setBounds (row.removeFromLeft (72));
    a.removeFromTop (14);
    for (auto* c : { &quality, &offline, &steal }) { c->setBounds (a.removeFromTop (36).withWidth (220)); a.removeFromTop (10); }
    same.setBounds (a.removeFromTop (24).withWidth (220));
    auto b = r.removeFromLeft (390).withTrimmedTop (44).reduced (10, 6); r.removeFromLeft (8);
    const int h = (b.getHeight() - 24) / 2;
    velocity.setBounds (b.removeFromTop (h)); b.removeFromTop (24); note.setBounds (b);
    auto c = r.withTrimmedTop (28).reduced (10, 4);
    auto z = c.removeFromTop (26);
    for (auto* p : zooms) { p->setBounds (z.removeFromLeft (62)); z.removeFromLeft (6); }
    c.removeFromTop (12);
    calm.setBounds (c.removeFromTop (24));
}
}
