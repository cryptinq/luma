#include "ui/TableEditor.h"
#include "core/Formula.h"
#include "state/State.h"

namespace luma
{
using juce::Justification;
static constexpr int N = kFrameSize;

const std::vector<NamedFormula>& factoryFormulas()
{
    static const std::vector<NamedFormula> all {
        { "Sine", "sin(pi * x)" }, { "Sine, squared top", "tanh(4 * sin(pi * x))" }, { "Three sines", "(sin(2*pi*w) + sin(6*pi*w)/3 + sin(10*pi*w)/5) * 0.8" },
        { "Parabola", "1 - 2*x^2" }, { "Rounded saw", "x * (1 - x^8)" }, { "Bell", "2*exp(-20*x^2) - 1" }, { "Chirp", "sin(2*pi * w^3 * 12)" },
        { "Stairs", "rint(sin(2*pi*w) * 4) / 4" }, { "Noise", "rand" }, { "Quieter edges", "in * (1 - x^6)" }, { "Every third harmonic", "(q % 3 == 1) ? 1/q : 0" },
        { "Hollow spectrum", "(q == 1 || q == 7 || q == 13) ? 0.4 : 0" },
        { "Pulse width (all)", "z = w < 0.5 + 0.48*y ? 0.9 : -0.9" }, { "Sync (all)", "z = 1 - 2*((w * (1 + 7*y)) % 1)" }, { "FM (all)", "z = sin(2*pi*w + 6*y * sin(4*pi*w))" },
        { "Fold (all)", "z = sin((1 + 9*y) * sin(2*pi*w))" }, { "Low-pass saw (all)", "z = q < 2 + 120*y^2 ? 0.6/q : 0" }, { "Moving peak (all)", "z = 0.5/q + 0.7*exp(-(q - 2 - 30*y)^2 / 6)" },
        { "Sine to noise (all)", "z = (1 - y)*sin(2*pi*w) + y*rand" }, { "Fade in the harmonics (all)", "z = in * (q == 1 ? 1 : y)" } };
    return all;
}
static juce::File formulaFile() { return state::userFolder().getChildFile ("Formulas.txt"); }

// So that it is not taken for the file it comes from.
static std::string edited (const std::string& name) { static const std::string end = " (edited)"; return name.ends_with (end) ? name : name + end; }

// Images copied from any oscillator of any instance.
static table::Frames& clipboard() { static table::Frames f; return f; }

// --- The wave
struct TableEditor::Canvas final : juce::Component, juce::SettableTooltipClient
{
    explicit Canvas (TableEditor& e) : ed (e)
    {
        setTitle ("Image, drawn"); setTooltip ("Draw with the tool chosen on the left. Alt: values between those of the grid. Shift: straight line");
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
    }
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (6, 8); }
    float sampleAt (float x) const { return juce::jlimit (0.0f, float (N) - 0.001f, (x - area().getX()) / area().getWidth() * N); }
    float levelAt (float y, bool free) const
    {
        const float v = juce::jlimit (-1.0f, 1.0f, (area().getCentreY() - y) / (area().getHeight() / 2));
        return free ? v : std::round (v * float (ed.gridY) / 2) / (float (ed.gridY) / 2);
    }
    void paint (juce::Graphics& g) override
    {
        theme::display (g, getLocalBounds().toFloat());
        const auto a = area();
        g.setColour (theme::line.withAlpha (0.6f));
        for (int i = 0; i <= ed.gridX; ++i) g.drawVerticalLine (int (a.getX() + a.getWidth() * float (i) / float (ed.gridX)), a.getY(), a.getBottom());
        for (int i = 0; i <= ed.gridY; ++i) g.drawHorizontalLine (int (a.getY() + a.getHeight() * float (i) / float (ed.gridY)), a.getX(), a.getRight());
        g.setColour (theme::dim.withAlpha (0.6f)); g.drawHorizontalLine (int (a.getCentreY()), a.getX(), a.getRight());
        if (! ed.shown) return;
        const float* x = ed.drawer ? ed.work.data() : ed.shown->frame (ed.selected);
        juce::Path p;
        bool first = true;
        const int points = std::max (2, int (a.getWidth()));
        for (int i = 0; i < points; ++i)
        {
            // Both ends of what a pixel covers, so that no peak is missed.
            const int from = i * N / points, to = std::max (from + 1, (i + 1) * N / points);
            const auto [lo, hi] = std::minmax_element (x + from, x + std::min (N, to));
            const float at = a.getX() + float (i);
            const bool loFirst = lo < hi;
            for (float v : { loFirst ? *lo : *hi, loFirst ? *hi : *lo })
            {
                const juce::Point<float> q (at, a.getCentreY() - juce::jlimit (-1.04f, 1.04f, v) * a.getHeight() / 2);
                if (std::exchange (first, false)) p.startNewSubPath (q); else p.lineTo (q);
            }
        }
        g.setColour (moduleColour (ed.osc)); g.strokePath (p, juce::PathStrokeType (1.6f));
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! ed.shown) return;
        if (! ed.begin (*this)) return;
        before = ed.work; from = lastX = sampleAt (e.position.x); fromY = lastY = levelAt (e.position.y, true);
        stroke (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (ed.drawer == this) stroke (e); }
    void mouseUp (const juce::MouseEvent&) override { if (ed.drawer == this) ed.end(); }
    void stroke (const juce::MouseEvent& e)
    {
        const float x = sampleAt (e.position.x), y = levelAt (e.position.y, ed.tool == Free || e.mods.isAltDown());
        const int cell = N / ed.gridX;
        float* w = ed.work.data();
        if (ed.tool == Free)
        {
            if (e.mods.isShiftDown()) { ed.work = before; w = ed.work.data(); lastX = from; lastY = fromY; } // one line from where it began
            const bool right = x >= lastX;
            table::draw (w, int (right ? lastX : x), int (right ? x : lastX) + 1, table::Pen::Line, right ? lastY : y, right ? y : lastY);
        }
        else if (ed.tool == Join)
        {
            ed.work = before; w = ed.work.data();
            const int a = int (std::min (from, x)) / cell * cell, b = (int (std::max (from, x)) / cell + 1) * cell;
            table::draw (w, a, b, table::Pen::Line, before[size_t (a)], before[size_t (b % N)]);
        }
        else
        {
            // Every cell on the way, even when the mouse is quick.
            const int a = int (std::min (lastX, x)) / cell, b = int (std::max (lastX, x)) / cell, here = int (x) / cell;
            for (int c = a; c <= b; ++c)
                if (c == here || c != int (lastX) / cell || lastX == x)
                    table::draw (w, c * cell, (c + 1) * cell, table::Pen (int (ed.tool)), y, y, juce::uint64 (c) + 1);
        }
        lastX = x; lastY = y;
        ed.drawn (0, N);
    }
    TableEditor& ed;
    table::Frames before;
    float from = 0, fromY = 0, lastX = 0, lastY = 0;
};

// --- The harmonics: heights, or phases
struct TableEditor::Bars final : juce::Component, juce::SettableTooltipClient
{
    Bars (TableEditor& e, bool ph) : ed (e), phase (ph)
    {
        setTitle (ph ? "Phases of the harmonics" : "Levels of the harmonics");
        setTooltip (ph ? "Phase of each harmonic, half a turn each way. Drag to draw, Ctrl-click for zero" : "Level of each harmonic, over 72 dB. Drag to draw, Ctrl-click for none. The wheel shows more or fewer. Right-click for more");
    }
    static constexpr float range = 72;
    float toY (float amplitude) const { return juce::jlimit (0.0f, 1.0f, 1 + juce::Decibels::gainToDecibels (amplitude, -200.0f) / range); }
    int harmonicAt (float x) const { return juce::jlimit (1, count, 1 + int (x / float (getWidth()) * float (count))); }
    void refresh() { if (ed.shown) s = table::analyse (ed.drawer ? ed.work.data() : ed.shown->frame (ed.selected)); repaint(); }
    void paint (juce::Graphics& g) override
    {
        theme::display (g, getLocalBounds().toFloat());
        if (s.amplitude.empty()) return;
        const float w = float (getWidth()) / float (count), h = float (getHeight()), mid = h / 2;
        g.setColour (theme::line);
        if (phase) g.drawHorizontalLine (int (mid), 0, float (getWidth()));
        else for (int k = 1; k < 3; ++k) g.drawHorizontalLine (int (h * float (k) / 3), 0, float (getWidth()));
        for (int i = 1; i <= count; ++i)
        {
            const float a = s.amplitude[size_t (i)], x = float (i - 1) * w, wide = std::max (0.7f, w - (w > 3 ? 1.0f : 0.0f));
            g.setColour ((i % 8 == 1 ? moduleColour (ed.osc) : moduleColour (ed.osc).withMultipliedBrightness (0.75f)).withMultipliedAlpha (! phase || a > 1e-3f ? 1.0f : 0.35f));
            if (phase && a < 1e-5f) continue;
            if (phase) { const float turn = s.phase[size_t (i)] / juce::MathConstants<float>::pi, v = (turn < -0.995f ? 1 : turn) /* half a turn either way is the same */ * (mid - 2); g.fillRect (x, v > 0 ? mid - v : mid, wide, std::max (1.0f, std::fabs (v))); }
            else { const float v = toY (a) * (h - 2); g.fillRect (x, h - v, wide, v); }
        }
        g.setColour (theme::dim); g.setFont (theme::value (10));
        g.drawText (phase ? juce::String ("Phase") : hover > 0 ? "H" + juce::String (hover) + "  " + (s.amplitude[size_t (hover)] > 1e-5f ? juce::String (juce::Decibels::gainToDecibels (s.amplitude[size_t (hover)]), 1) + " dB" : juce::String ("-")) : "1 - " + juce::String (count), getLocalBounds().reduced (5, 3), Justification::topRight);
    }
    void mouseMove (const juce::MouseEvent& e) override { hover = harmonicAt (e.position.x); repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = 0; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! ed.shown) return;
        const int here = harmonicAt (e.position.x);
        if (e.mods.isPopupMenu()) { ed.showHarmonics (here, *this); return; }
        if (! ed.begin (*this)) return;
        last = here;
        stroke (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (ed.drawer == this) stroke (e); }
    void mouseUp (const juce::MouseEvent&) override { if (ed.drawer == this) ed.end(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { if (w.deltaY != 0) { count = juce::jlimit (32, 1024, w.deltaY > 0 ? count / 2 : count * 2); ed.amplitudes->count = ed.phases->count = count; ed.amplitudes->repaint(); ed.phases->repaint(); } }
    void stroke (const juce::MouseEvent& e)
    {
        const int here = harmonicAt (e.position.x);
        hover = here;
        const float up = juce::jlimit (0.0f, 1.0f, 1 - e.position.y / float (getHeight()));
        for (int i = std::min (last, here); i <= std::max (last, here); ++i)
        {
            if (phase) s.phase[size_t (i)] = e.mods.isCommandDown() ? 0 : (up * 2 - 1) * juce::MathConstants<float>::pi;
            else s.amplitude[size_t (i)] = e.mods.isCommandDown() || up < 0.01f ? 0 : juce::Decibels::decibelsToGain ((up - 1) * range);
        }
        last = here;
        table::synthesise (s, ed.work.data());
        // It is heard as it is drawn, and a sweep across the top would add up to 60 dB.
        float peak = 0; for (float v : ed.work) peak = std::max (peak, std::fabs (v));
        if (peak > 2) for (float& v : ed.work) v *= 2 / peak;
        ed.canvas->repaint(); (phase ? ed.amplitudes : ed.phases)->repaint(); repaint();
        ed.publish (false);
    }
    TableEditor& ed;
    const bool phase;
    int count = 128, last = 1, hover = 0;
    table::Spectrum s;
};

// --- All the images
struct TableEditor::Strip final : juce::Component, juce::SettableTooltipClient
{
    explicit Strip (TableEditor& e) : ed (e)
    {
        setTitle ("Images of the table"); setWantsKeyboardFocus (true);
        setTooltip ("Click to see an image, Shift-click to select several, drag to move them. Delete removes, Ctrl-C and Ctrl-V copy and paste");
    }
    static constexpr int step = 52;
    int count() const { return ed.shown ? ed.shown->frames() : 0; }
    int imageAt (float x) const { return juce::jlimit (0, std::max (0, count() - 1), int (x) / step); }
    void paint (juce::Graphics& g) override
    {
        if (! ed.shown) return;
        const auto r = g.getClipBounds();
        const auto range = ed.chosen();
        for (int k = r.getX() / step; k <= std::min (count() - 1, r.getRight() / step); ++k)
        {
            const juce::Rectangle<float> b (float (k * step), 0, step - 3, float (getHeight()));
            const bool in = k >= range.first && k <= range.last;
            g.setColour (in ? theme::line : theme::well); g.fillRoundedRectangle (b, theme::corner);
            if (k == ed.selected) { g.setColour (moduleColour (ed.osc)); g.drawRoundedRectangle (b.reduced (0.75f), theme::corner, 1.5f); }
            const float* x = ed.drawer && k == ed.selected ? ed.work.data() : ed.shown->frame (k);
            juce::Path p;
            const float h = b.getHeight() - 14;
            for (int i = 0; i <= 44; ++i) { const juce::Point<float> q (b.getX() + 2 + float (i), 2 + h / 2 - juce::jlimit (-1.0f, 1.0f, x[std::min (N - 1, i * N / 44)]) * (h / 2 - 1)); i ? p.lineTo (q) : p.startNewSubPath (q); }
            g.setColour (moduleColour (ed.osc).withAlpha (in ? 1.0f : 0.7f)); g.strokePath (p, juce::PathStrokeType (1));
            g.setColour (in ? theme::text : theme::dim); g.setFont (theme::value (10));
            g.drawText (juce::String (k + 1), b.withTop (b.getBottom() - 13), Justification::centred);
        }
        if (mark >= 0) { g.setColour (theme::action); g.fillRect (std::max (0, mark * step - 3), 0, 3, getHeight()); }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int k = imageAt (e.position.x);
        const auto r = ed.chosen();
        if (e.mods.isPopupMenu()) { if (k < r.first || k > r.last) ed.choose (k); ed.showImages(); return; }
        held = ! e.mods.isShiftDown() && k >= r.first && k <= r.last && r.first != r.last; // it may be the start of a move
        if (! held) ed.choose (k, e.mods.isShiftDown());
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 6 || e.mods.isPopupMenu() || e.mods.isShiftDown()) return;
        mark = juce::jlimit (0, count(), int (std::round (e.position.x / float (step))));
        ed.stripView.autoScroll (ed.stripView.getMouseXYRelative().x, 10, 30, 12);
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int to = std::exchange (mark, -1);
        if (to >= 0)
        {
            const auto r = ed.chosen();
            if (to >= r.first && to <= r.last + 1) { repaint(); return; }
            const int now = to > r.last ? to - (r.last - r.first + 1) : to;
            ed.changeThen ([&] (table::Frames& f) { table::move (f, r, to); }, now, now + r.last - r.first);
        }
        else if (held) ed.choose (imageAt (e.position.x));
        held = false;
    }
    TableEditor& ed;
    int mark = -1;
    bool held = false;
};

TableEditor::TableEditor (Ui& u, std::function<void()> c) : Live (u), close (std::move (c))
{
    setTitle ("Wavetable editor");
    setWantsKeyboardFocus (true);
    canvas = std::make_unique<Canvas> (*this); amplitudes = std::make_unique<Bars> (*this, false); phases = std::make_unique<Bars> (*this, true); strip = std::make_unique<Strip> (*this);
    for (juce::Component* x : { (juce::Component*) canvas.get(), (juce::Component*) amplitudes.get(), (juce::Component*) phases.get(), (juce::Component*) &stripView, (juce::Component*) &formula }) addAndMakeVisible (x);
    stripView.setTitle ("Row of images"); stripView.setViewedComponent (strip.get(), false); stripView.setScrollBarsShown (false, true);
    static const char* const names[numTools] = { "Flat", "Ramp up", "Ramp dn", "Free", "Sine", "Half sine", "Curve up", "Curve dn", "Noise", "Smooth", "Join" };
    static const char* const helps[numTools] = { "A level, cell by cell", "Rising ramps, one in each cell", "Falling ramps, one in each cell", "Draws what the mouse does. Shift: a straight line", "A sine in each cell", "Half a sine in each cell", "Rising curves", "Falling curves", "Noise, as loud as the mouse is far from the middle", "Rounds what is there", "Joins the two ends of what is dragged over" };
    for (int i = 0; i < numTools; ++i) addAndMakeVisible (tools.add (new Push (names[i], [this, i] { tool = Tool (i); for (int k = 0; k < tools.size(); ++k) { tools[k]->selected = k == i; tools[k]->repaint(); } }, helps[i])));
    tools[tool]->selected = true;
    const auto add = [this] (const char* n, std::function<void()> f, const char* h) { addAndMakeVisible (buttons.add (new Push (n, std::move (f), h))); };
    add ("Import", [this] { showImport(); }, "A sound, a picture or a wavetable. Files can also be dropped here");
    add ("Export", [this] { showExport(); }, "Saves the table as a WAV file other instruments can read");
    add ("Images", [this] { showImages(); }, "Insert, remove, copy, paste");
    add ("Process", [this] { showProcesses (false); }, "Changes the selected images");
    add ("Process all", [this] { showProcesses (true); }, "Changes every image");
    add ("Morph", [this] { showMorph(); }, "Fills the table with what lies between its images");
    add ("Sort", [this] { showSort(); }, "Another order for the images");
    add ("Capture", [this]
    {
        juce::PopupMenu m;
        m.addItem ("This oscillator, warps included", [this] { capture (false); });
        m.addItem ("The whole sound, effects included", [this] { capture (true); });
        ui.showMenu (m, *buttons[7]);
    }, "Turns the present sound into a wavetable");
    add ("Close", [this] { close(); }, "Back to the oscillators (Escape)");
        add ("Formulas", [this] { showFormulas(); }, "Examples, and the formulas you have kept");
    add ("Apply", [this] { applyFormula (formula.getText()); }, "Computes the image, or all of them when the formula speaks of y or z");
    const auto grid = [this] (bool across)
    {
        juce::PopupMenu m;
        for (int n : { 1, 2, 4, 8, 16, 32, 64, 128 }) m.addItem (juce::String (n), true, n == (across ? gridX : gridY), [this, across, n] { (across ? gridX : gridY) = n; grids[across ? 0 : 1]->setButtonText ((across ? "Grid X " : "Grid Y ") + juce::String (n)); canvas->repaint(); });
        ui.showMenu (m, *grids[across ? 0 : 1]);
    };
    addAndMakeVisible (grids.add (new Push ("Grid X 16", [grid] { grid (true); }, "Cells from left to right. Some processes use their width")));
    addAndMakeVisible (grids.add (new Push ("Grid Y 8", [grid] { grid (false); }, "Levels from bottom to top")));
    formula.setTitle ("Formula");
    formula.setTextToShowWhenEmpty ("Formula, for example  sin(pi*x) * (1 - y)  -  or the size of an image to import, in samples or as a note", theme::dim);
    formula.setFont (theme::label (13)); formula.setJustification (Justification::centredLeft); formula.setInputRestrictions (Formula::longest);
    formula.onReturnKey = [this] { applyFormula (formula.getText()); };
    formula.onEscapeKey = [this] { grabKeyboardFocus(); };
    formula.onTextChange = [this]
    {
        const auto t = formula.getText().trim();
        const juce::String then = awaiting.isEmpty() ? "IMPORT, Constant size, typed" : "Enter: import " + awaiting[0].getFileName();
        if (const double s = typedSize(); s > 0) say ((juce::CharacterFunctions::isLetter (t[0]) ? "Sounds will be cut in turns of the note " + t : "Sounds will be cut every " + juce::String (s, s == std::floor (s) ? 0 : 1) + " samples") + " (" + then + ")");
        else if (! awaiting.isEmpty()) say ("The size of an image, in samples or as a note such as A1, then Enter");
        else say ({});
    };
}
TableEditor::~TableEditor() = default; // a gesture under way ends with its own object
void TableEditor::open (int o)
{
    stop();
    awaiting.clear();
    osc = o; selected = anchor = 0; shown = nullptr;
    if (const auto& t = ui.patch().tables[size_t (osc)]) selected = anchor = juce::roundToInt (ui.p.parameter (P::osc (osc, P::OscPosition)).getValue() * float (t->frames() - 1));
    say ({});
    tick();
    stripView.setViewPosition (std::max (0, selected * Strip::step - stripView.getWidth() / 2), 0);
}
juce::String TableEditor::name() const { return shown ? juce::String::fromUTF8 (shown->name().c_str()) : juce::String(); }
void TableEditor::tick()
{
    if (! isVisible()) return;
    if (waiting) publish (false);
    const auto t = ui.patch().tables[size_t (osc)];
    if (drawer && t != drawnOn) { gesture.reset(); drawer = nullptr; waiting = false; } // it has come from elsewhere: what was drawn is not for this one
    if (t == shown || drawer) return;
    shown = t;
    selected = std::min (selected, shown ? shown->frames() - 1 : 0); anchor = std::min (anchor, shown ? shown->frames() - 1 : 0);
    strip->setSize (std::max (1, strip->count() * Strip::step), stripView.getHeight() - 9);
    amplitudes->refresh(); phases->refresh();
    repaint();
}
void TableEditor::take (std::shared_ptr<const Wavetable> t)
{
    if (! t) return;
    stop();
    ui.p.edit ([&] (Patch& p) { p.tables[size_t (osc)] = std::move (t); });
    tick();
}
void TableEditor::change (const std::function<void (table::Frames&)>& f)
{
    stop();
    const auto now = ui.patch().tables[size_t (osc)];
    if (! now) return;
    auto x = now->source();
    f (x);
    if (x.empty() || x == now->source()) return;
    take (Wavetable::create (edited (now->name()), x, now.get()));
}
void TableEditor::changeThen (const std::function<void (table::Frames&)>& f, int first, int last)
{
    stop();
    const Gesture one (ui, {});
    change (f);
    choose (first);
    if (last >= 0) choose (last, true);
}
void TableEditor::process (table::Process p, bool all)
{
    change ([&] (table::Frames& f) { table::apply (f, all ? table::Range { 0, table::count (f) - 1 } : chosen(), p, N / gridX, selected); });
}
void TableEditor::harmonics (table::Harmonics h, int from)
{
    change ([&] (table::Frames& f) { const auto r = chosen(); for (int k = r.first; k <= r.last; ++k) table::change (table::frame (f, k), h, from, juce::uint64 (juce::Random::getSystemRandom().nextInt64())); });
}
void TableEditor::choose (int k, bool extend)
{
    stop();
    if (! shown) return;
    selected = juce::jlimit (0, shown->frames() - 1, k);
    if (! extend) anchor = selected;
    // The oscillator goes there too: what is seen is what is heard.
    if (shown->frames() > 1) ui.p.setParam (P::osc (osc, P::OscPosition), float (selected) / float (shown->frames() - 1));
    const int x = selected * Strip::step;
    if (x < stripView.getViewPositionX() || x + Strip::step > stripView.getViewPositionX() + stripView.getWidth()) stripView.setViewPosition (std::max (0, x - stripView.getWidth() / 2), 0);
    amplitudes->refresh(); phases->refresh(); canvas->repaint(); strip->repaint(); repaint (0, 0, getWidth(), 30);
}
void TableEditor::copyImages() { if (shown) { const auto r = chosen(); clipboard() = table::Frames (shown->frame (r.first), shown->frame (r.first) + N); for (int k = r.first + 1; k <= r.last; ++k) clipboard().insert (clipboard().end(), shown->frame (k), shown->frame (k) + N); } }
void TableEditor::pasteImages()
{
    if (clipboard().empty() || ! shown) return;
    const int at = chosen().last + 1, before = shown->frames();
    if (before == kMaxFrames) { say ("The table is full: 256 images at most"); return; }
    changeThen ([&] (table::Frames& f) { table::insert (f, at, clipboard()); }, at, std::min (kMaxFrames, before + table::count (clipboard())) - before + at - 1);
}

// --- With the mouse
bool TableEditor::begin (juce::Component& by)
{
    if (drawer) return false;
    tick();
    if (! shown) return false;
    grabKeyboardFocus();
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> {});
    work.assign (shown->frame (selected), shown->frame (selected) + N);
    drawnOn = shown;
    drawer = &by;
    return true;
}
void TableEditor::drawn (int, int) { canvas->repaint(); amplitudes->refresh(); phases->refresh(); publish (false); }
void TableEditor::publish (bool now)
{
    // Heard while it is drawn, a few times a second: each change of table is a short silence.
    const auto time = juce::Time::getMillisecondCounter();
    waiting = ! now && time - published < 160;
    if (waiting || ! drawer) return;
    published = time;
    const auto old = ui.p.patch().tables[size_t (osc)];
    if (old != drawnOn) return; // tick() ends the gesture
    auto x = old->source();
    std::copy (work.begin(), work.end(), table::frame (x, std::min (selected, table::count (x) - 1)));
    auto t = Wavetable::create (edited (old->name()), x, old.get());
    ui.p.edit ([&] (Patch& p) { p.tables[size_t (osc)] = t; });
    drawnOn = t;
    strip->repaint (selected * Strip::step, 0, Strip::step, strip->getHeight());
}
void TableEditor::end()
{
    publish (true);
    gesture.reset();
    drawer = nullptr; waiting = false;
    tick();
}

// --- Formula
double TableEditor::typedSize() const { return table::sizeFromText (formula.getText().toStdString()); }
void TableEditor::say (const juce::String& s, int at)
{
    said = s;
    if (at >= 0) { formula.setCaretPosition (at); formula.setHighlightedRegion ({ at, std::min (formula.getTotalNumChars(), at + 1) }); }
    repaint();
}
static juce::String elsewhere (int osc) { return juce::String (module::name (osc)) + ": "; } // a message about one that is not shown
bool TableEditor::applyFormula (const juce::String& text)
{
    if (formula.getText() != text) formula.setText (text, false);
    if (table::sizeFromText (text.toStdString()) > 0) // the size of an import: said below the field
    {
        if (! awaiting.isEmpty()) import (std::exchange (awaiting, {}), table::Import::Fixed);
        return true;
    }
    const Formula f (text.toStdString());
    if (! f.ok()) { say (juce::String (f.error) + ", at character " + juce::String (f.at + 1), f.at); return false; }
    say ({});
    const auto seed = juce::uint64 (juce::Random::getSystemRandom().nextInt64());
    stop();
    const auto from = ui.patch().tables[size_t (osc)];
    if (! from) return true;
    const double work = double (f.length()) * N * (f.wholeTable() ? from->frames() == 1 ? kMaxFrames : from->frames() : 1);
    if (work < 4e6) { changeThen ([&] (table::Frames& x) { table::apply (x, f, selected, seed); }, chosen().first, chosen().last); return true; }
    // Longer than a frame or two: elsewhere, and only if nothing else has changed the table meanwhile.
    say ("Computing...");
    ui.p.replaced (osc); ++loading;
    ui.forThisSound (osc, [from, f, seed, o = osc, at = selected, id = loading, self = juce::Component::SafePointer<TableEditor> (this)]() -> std::function<void()>
    {
        auto x = from->source();
        table::apply (x, f, at, seed);
        return [t = Wavetable::create (edited (from->name()), x, from.get()), from, o, id, self]
        {
            if (self == nullptr) return;
            const bool here = self->osc == o;
            if (here) self->stop();
            if (self->ui.patch().tables[size_t (o)] != from) { if (here) self->say ("The table has changed in the meantime: apply the formula again"); return; }
            const Gesture one (self->ui, {});
            if (! here) { self->ui.p.edit ([&] (Patch& p) { p.tables[size_t (o)] = t; }); return; }
            const auto r = self->chosen();
            self->take (t);
            self->choose (r.first); self->choose (r.last, true);
            self->say ({});
        };
    }, failed(), [mine = loading, self = juce::Component::SafePointer<TableEditor> (this)] { if (self && mine == self->loading) self->say ({}); });
    return true;
}
void TableEditor::showFormulas()
{
    juce::PopupMenu m, one, all;
    for (auto& f : factoryFormulas()) (Formula (f.text.toStdString()).wholeTable() ? all : one).addItem (f.name.upToFirstOccurrenceOf (" (all)", false, false), [this, f] { applyFormula (f.text); });
    m.addSubMenu ("One image", one); m.addSubMenu ("Whole table", all);
    const auto kept = juce::StringArray::fromLines (formulaFile().loadFileAsString());
    juce::PopupMenu mine, forget;
    for (auto& line : kept)
        if (line.contains ("\t"))
        {
            const auto n = line.upToFirstOccurrenceOf ("\t", false, false), t = line.fromFirstOccurrenceOf ("\t", false, false);
            mine.addItem (n, [this, t] { applyFormula (t); });
            forget.addItem (n, [line, this] { auto l = juce::StringArray::fromLines (formulaFile().loadFileAsString()); l.removeString (line); l.removeEmptyStrings(); if (! formulaFile().replaceWithText (l.joinIntoString ("\n") + "\n")) say ("The formulas could not be saved"); });
        }
    if (mine.getNumItems() > 0) { m.addSubMenu ("Yours", mine); m.addSubMenu ("Forget one of yours", forget); }
    m.addSeparator();
    const auto now = formula.getText().trim();
    m.addItem ("Keep this formula", now.isNotEmpty() && Formula (now.toStdString()).ok(), false, [this, now]
    {
        // Its text is also its name: nothing to type, and nothing to look up.
        const auto line = now.substring (0, 60) + "\t" + now;
        const auto old = formulaFile().loadFileAsString();
        if (juce::StringArray::fromLines (old).contains (line)) { say ("This formula is already kept"); return; }
        if (! formulaFile().getParentDirectory().createDirectory() || ! formulaFile().replaceWithText (old + line + "\n")) say ("The formulas could not be saved");
    });
    ui.showMenu (m, *buttons[9]);
}

void TableEditor::removeChosen()
{
    const auto r = chosen();
    if (shown && shown->frames() > r.last - r.first + 1) changeThen ([r] (table::Frames& f) { table::remove (f, r); }, r.first);
    else say ("A table keeps one image at least");
}
std::function<void()> TableEditor::failed() { return [self = juce::Component::SafePointer<TableEditor> (this)] { if (self) self->say ("There is not enough memory for this"); }; }

// --- Menus
void TableEditor::showImages()
{
    juce::PopupMenu m, thin;
    const int n = shown ? shown->frames() : 1;
    const auto r = chosen();
    m.addItem ("Insert an empty image", n < kMaxFrames, false, [this] { const int at = selected + 1; changeThen ([at] (table::Frames& f) { table::insert (f, at, table::Frames (size_t (N), 0.0f)); }, at); });
    m.addItem ("Insert a copy", n < kMaxFrames, false, [this] { const int at = selected; changeThen ([at] (table::Frames& f) { table::insert (f, at + 1, table::Frames (table::frame (f, at), table::frame (f, at) + N)); }, at + 1); });
    m.addSeparator();
    m.addItem ("Copy", [this] { copyImages(); });
    m.addItem ("Paste after", ! clipboard().empty() && n < kMaxFrames, false, [this] { pasteImages(); });
    m.addItem ("Paste over", ! clipboard().empty(), false, [this] { change ([&] (table::Frames& f) { const int a = chosen().first, k = std::min (table::count (clipboard()), table::count (f) - a); std::copy (clipboard().begin(), clipboard().begin() + k * N, table::frame (f, a)); }); });
    m.addSeparator();
    m.addItem (r.first == r.last ? "Remove" : "Remove the " + juce::String (r.last - r.first + 1) + " selected", n > r.last - r.first + 1, false, [this] { removeChosen(); });
    m.addItem ("Remove from the first to this one", selected > 0 && selected < n - 1, false, [this] { changeThen ([to = selected] (table::Frames& f) { table::remove (f, { 0, to }); }, 0); });
    m.addItem ("Remove from this one to the last", selected > 0, false, [this] { const int at = selected; changeThen ([at] (table::Frames& f) { table::remove (f, { at, table::count (f) - 1 }); }, at - 1); });
    m.addItem ("Keep only the selected", n > 1, false, [this] { changeThen ([r = chosen()] (table::Frames& f) { table::keep (f, r); }, 0); });
    for (int k : { 128, 64, 32, 16, 8, 4, 2 }) if (k < n) thin.addItem (juce::String (k) + " images", [this, k] { changeThen ([k] (table::Frames& f) { table::reduce (f, k); }, 0); });
    m.addSubMenu ("Reduce to", thin, thin.getNumItems() > 0);
    m.addSeparator();
    m.addItem ("Start again from a saw", [this] { changeThen ([] (table::Frames& f) { f.assign (size_t (N), 0.0f); table::change (f.data(), table::Harmonics::Saw, 1); }, 0); });
    ui.showMenu (m, *buttons[2]);
}
void TableEditor::showProcesses (bool all)
{
    using table::Process;
    juce::PopupMenu m;
    const auto add = [&] (const char* n, Process p) { m.addItem (n, [this, p, all] { process (p, all); }); };
    const juce::String grid = " (grid: " + juce::String (N / gridX) + " samples)";
    const auto withGrid = [&] (const char* n, Process p) { m.addItem (n + grid, [this, p, all] { process (p, all); }); };
    add (all ? "Normalise each" : "Normalise", Process::Normalise);
    if (all || chosen().first != chosen().last) add ("Normalise together", Process::NormaliseTogether);
    add ("Remove the offset", Process::RemoveOffset); add ("Remove the fundamental", Process::RemoveFundamental);
    m.addSeparator();
    withGrid ("Fade the edges", Process::FadeEdges); withGrid ("Crossfade the edges", Process::CrossfadeEdges);
    m.addItem ("Crossfade the edges (16 samples)", [this, all] { change ([&] (table::Frames& f) { table::apply (f, all ? table::Range { 0, table::count (f) - 1 } : chosen(), Process::CrossfadeEdges, 16, selected); }); });
    add ("Start at a zero crossing", Process::ZeroCrossing);
    m.addSeparator();
    add ("Flip upside down", Process::FlipVertical); add ("Flip left to right", Process::FlipHorizontal);
    withGrid ("Low-pass", Process::LowPass); withGrid ("High-pass", Process::HighPass); withGrid ("Coarser samples", Process::Reduce);
    m.addSeparator();
    add ("Align the phases on the fundamental", Process::AlignPhases); add ("Give all the phases of this image", Process::SamePhases); add ("Give all the harmonics of this image", Process::SameSpectrum);
    withGrid ("Blur between harmonics", Process::BlurHarmonics); withGrid ("Blur between images", Process::BlurFrames);
    if (all)
    {
        m.addSeparator();
        add ("Cut each image in two", Process::Halve); add ("Join the images two by two", Process::Double); add ("Pulse width from this image", Process::Pwm);
    }
    m.addSeparator();
    add ("Silence", Process::Silence);
    ui.showMenu (m, *buttons[all ? 4 : 3]);
}
void TableEditor::showMorph()
{
    juce::PopupMenu m;
    static const char* const names[] = { "Crossfade", "Spectral", "Spectral, fundamental at zero phase", "Spectral, all phases at zero" };
    const bool can = shown && shown->frames() > 1 && shown->frames() < kMaxFrames;
    if (! can) m.addSectionHeader ("Needs 2 to 255 images");
    for (int i = 0; i < int (table::Morph::Count); ++i) m.addItem (names[i], can, false, [this, i] { const int n = shown->frames(), at = selected; changeThen ([i] (table::Frames& f) { table::morph (f, table::Morph (i)); }, at * 255 / std::max (1, n - 1)); });
    ui.showMenu (m, *buttons[5]);
}
void TableEditor::showSort()
{
    juce::PopupMenu m;
    static const char* const names[] = { "By loudest harmonic", "From dull to bright", "By level of the loudest harmonic", "By number of harmonics", "By highest harmonic", "By level of the fundamental", "At random" };
    for (int i = 0; i < int (table::SortBy::Count); ++i) m.addItem (names[i], [this, i] { change ([&] (table::Frames& f) { table::sort (f, table::SortBy (i), juce::uint64 (juce::Random::getSystemRandom().nextInt64())); }); });
    m.addSeparator();
    m.addItem ("Reverse the order", [this] { change ([] (table::Frames& f) { table::reverse (f); }); });
    ui.showMenu (m, *buttons[6]);
}
void TableEditor::showHarmonics (int h, juce::Component& at)
{
    using table::Harmonics;
    juce::PopupMenu m;
    const auto add = [&] (const juce::String& n, Harmonics what) { m.addItem (n, [this, what, h] { harmonics (what, h); }); };
    add ("Make a saw", Harmonics::Saw);
    m.addSeparator();
    add ("Remove 1 to " + juce::String (h), Harmonics::ClearLow); add ("Remove " + juce::String (h) + " and above", Harmonics::ClearHigh);
    add ("Keep the odd ones", Harmonics::KeepOdd); add ("Keep the even ones", Harmonics::KeepEven); add ("Up an octave", Harmonics::OctaveUp);
    m.addSeparator();
    add ("Random levels", Harmonics::RandomAmplitude); add ("Random phases", Harmonics::RandomPhase); add ("Phases to zero", Harmonics::ZeroPhase); add ("Softer and softer upwards", Harmonics::Fade);
    ui.showMenu (m, at);
}

// --- Files
void TableEditor::showImport()
{
    juce::PopupMenu m;
    const auto ask = [this] (bool several, std::function<void (const juce::Array<juce::File>&)> then)
    {
        chooser = std::make_unique<juce::FileChooser> ("Import", state::tableFolder(), state::tableFiles);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | (several ? juce::FileBrowserComponent::canSelectMultipleItems : 0), [then] (const juce::FileChooser& c) { if (! c.getResults().isEmpty()) then (c.getResults()); });
    };
    m.addItem ("Wavetable, picture, or several files of one turn each...", [this, ask] { ask (true, [this] (auto& f) { askImport (f); }); });
    m.addSectionHeader ("A sound, cut into turns");
    for (int i = 0; i < int (table::Import::Count); ++i)
        m.addItem (juce::String (table::name (table::Import (i))) + "...", [this, i, ask] { ask (false, [this, i] (auto& f) { importAs (f, table::Import (i)); }); });
    ui.showMenu (m, *buttons[0]);
}
bool TableEditor::isInterestedInFileDrag (const juce::StringArray& f) { return ! f.isEmpty() && std::all_of (f.begin(), f.end(), [] (auto& x) { return state::isTableFile (x); }); }
void TableEditor::filesDropped (const juce::StringArray& names, int x, int y)
{
    juce::Array<juce::File> files;
    for (auto& n : names) files.add (juce::File (n));
    // A single turn on an image replaces that one only; a whole table replaces the table.
    if (files.size() == 1 && ! files[0].hasFileExtension ("png") && stripView.getBounds().contains (x, y) && state::plainImages (files[0]) < 2)
        replaceImage (files[0], strip->imageAt (float (x - stripView.getX() + stripView.getViewPositionX())));
    else askImport (files);
}
void TableEditor::replaceImage (const juce::File& file, int k)
{
    say ("Loading...");
    ui.p.replaced (osc); ++loading;
    ui.forThisSound (osc, [file, k, o = osc, from = ui.patch().tables[size_t (osc)], id = loading, self = juce::Component::SafePointer<TableEditor> (this)]() -> std::function<void()>
    {
        auto r = state::importCycles ({ file });
        return [r, k, o, from, id, self]
        {
            if (self == nullptr) return;
            const bool here = self->osc == o;
            if (! r.table) { self->say (here ? r.error : elsewhere (o) + r.error); return; }
            if (here) self->stop();
            if (self->ui.patch().tables[size_t (o)] != from) { if (here) self->say ("The table has changed in the meantime: drop the file again"); return; }
            const auto put = [&] (table::Frames& f) { std::copy (r.table->frame (0), r.table->frame (0) + N, table::frame (f, k)); };
            if (here) self->changeThen (put, k);
            else if (from) { auto x = from->source(); put (x); self->ui.p.edit ([&] (Patch& p) { p.tables[size_t (o)] = Wavetable::create (edited (from->name()), x, from.get()); }); }
            if (id == self->loading) self->say ({});
        };
    }, failed(), [mine = loading, self = juce::Component::SafePointer<TableEditor> (this)] { if (self && mine == self->loading) self->say ({}); });
}
void TableEditor::importAs (const juce::Array<juce::File>& files, table::Import how)
{
    if (how == table::Import::Fixed && typedSize() <= 0) importTyped (files); else import (files, how);
}
void TableEditor::importTyped (const juce::Array<juce::File>& files)
{
    awaiting = files;
    formula.setText ({}, true);
    formula.onTextChange();
    if (formula.isShowing()) formula.grabKeyboardFocus();
}
void TableEditor::askImport (const juce::Array<juce::File>& files)
{
    if (files.size() > 1 || state::plainImages (files[0]) > 0) { import (files, table::Import::Count); return; }
    juce::PopupMenu m;
    m.addSectionHeader ("Import " + files[0].getFileName());
    for (int i = 0; i < int (table::Import::Count); ++i) m.addItem (table::name (table::Import (i)), [this, i, files] { importAs (files, table::Import (i)); });
    ui.showMenu (m, *buttons[0]);
}
void TableEditor::import (const juce::Array<juce::File>& files, table::Import how)
{
    awaiting.clear();
    say ("Loading...");
    ui.p.replaced (osc); ++loading;
    ui.forThisSound (osc, [files, how, size = typedSize() > 0 ? formula.getText() : juce::String(), o = osc, id = loading, self = juce::Component::SafePointer<TableEditor> (this)]() -> std::function<void()>
    {
        auto r = files.size() > 1 ? state::importCycles (files) : how == table::Import::Count ? state::loadTable (files[0]) : state::importTable (files[0], how, size);
        return [r, o, id, self]
        {
            if (self == nullptr) return;
            if (! r.table) { self->say (o == self->osc ? r.error : elsewhere (o) + r.error); return; }
            // The oscillator it was asked for, even when another is shown now.
            if (o == self->osc) self->stop();
            const Gesture one (self->ui, {});
            self->ui.p.edit ([&] (Patch& p) { p.tables[size_t (o)] = r.table; });
            self->tick();
            if (o == self->osc) self->choose (0);
            if (id == self->loading) self->say (r.period > 0 && r.period != N ? "Cut every " + juce::String (r.period, 1) + " samples, " + juce::String (r.table->frames()) + " images" : juce::String());
        };
    }, failed(), [mine = loading, self = juce::Component::SafePointer<TableEditor> (this)] { if (self && mine == self->loading) self->say ({}); });
}
void TableEditor::showExport()
{
    juce::PopupMenu m;
    const auto save = [this] (bool all)
    {
        const auto r = all ? table::Range { 0, shown->frames() - 1 } : chosen();
        auto f = std::make_shared<table::Frames> (shown->frame (r.first), shown->frame (r.first) + N);
        for (int k = r.first + 1; k <= r.last; ++k) f->insert (f->end(), shown->frame (k), shown->frame (k) + N);
        state::tableFolder().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Export", state::tableFolder().getChildFile (juce::File::createLegalFileName (name().replace (" (edited)", "")) + ".wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this, f, all] (const juce::FileChooser& c)
        {
            if (c.getResult() == juce::File()) return;
            const auto to = state::withWav (c.getResult());
            // The dialog has asked about the name that was typed, not about this one.
            if (to != c.getResult() && to.exists()) { say (to.getFileName() + " already exists: choose it in the list to replace it"); return; }
            if (! state::saveTable (to, *f)) { say ("This file could not be written: " + to.getFullPathName()); return; }
            // The table is now that file, unless it has changed in the meantime.
            const auto now = ui.patch().tables[size_t (osc)];
            if (all && now && now->source() == *f) take (Wavetable::create (to.getFileNameWithoutExtension().toStdString(), *f, now.get()));
            say ("Saved as " + to.getFileName());
        });
    };
    m.addItem ("All the images...", shown != nullptr, false, [save] { save (true); });
    m.addItem ("The selected ones...", shown != nullptr, false, [save] { save (false); });
    ui.showMenu (m, *buttons[1]);
}
void TableEditor::capture (bool whole)
{
    say ("Listening...");
    ui.p.replaced (osc); ++loading;
    ui.forThisSound (osc, [sound = ui.p.sound(), whole, o = osc, id = loading, self = juce::Component::SafePointer<TableEditor> (this)]() -> std::function<void()>
    {
        auto t = state::capture (sound, whole ? -1 : o);
        return [t, o, whole, id, self]
        {
            if (self == nullptr) return;
            if (o == self->osc) self->stop();
            const Gesture one (self->ui, {});
            self->ui.p.edit ([&] (Patch& p) { p.tables[size_t (o)] = t; });
            if (! whole) for (int w = 0; w < 2; ++w) self->ui.p.setParam (P::osc (o, P::warp (w, P::WarpKind)), 0); // they are in the table now
            self->tick();
            if (o == self->osc) self->choose (0);
            if (id == self->loading) self->say ({});
        };
    }, failed(), [mine = loading, self = juce::Component::SafePointer<TableEditor> (this)] { if (self && mine == self->loading) self->say ({}); });
}

bool TableEditor::keyPressed (const juce::KeyPress& k)
{
    const auto cmd = juce::ModifierKeys::commandModifier;
    if (k == juce::KeyPress::escapeKey) return close(), true;
    if (k.isKeyCode (juce::KeyPress::leftKey)) return choose (selected - 1, k.getModifiers().isShiftDown()), true;
    if (k.isKeyCode (juce::KeyPress::rightKey)) return choose (selected + 1, k.getModifiers().isShiftDown()), true;
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) return removeChosen(), true;
    if (k == juce::KeyPress ('c', cmd, 0)) return copyImages(), true;
    if (k == juce::KeyPress ('v', cmd, 0)) return pasteImages(), true;
    if (k == juce::KeyPress ('a', cmd, 0)) return anchor = 0, choose (strip->count() - 1, true), true;
    return false;
}
void TableEditor::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds());
    g.setColour (theme::text); g.setFont (theme::label (14, true));
    g.drawText ("Wavetable " + juce::String::charToString (juce::juce_wchar ('A' + osc)), 12, 7, 120, 24, Justification::centredLeft);
    g.setColour (theme::dim); g.setFont (theme::label (12));
    const auto r = chosen();
    if (shown) g.drawText (name() + "   " + (r.first == r.last ? juce::String (r.first + 1) : juce::String (r.first + 1) + "-" + juce::String (r.last + 1)) + " / " + juce::String (shown->frames()), 126, 7, 220, 24, Justification::centredLeft);
    g.setColour (said.isNotEmpty() ? theme::action : theme::dim); g.setFont (theme::label (11.5f));
    g.drawText (said, formula.getX() + 4, formula.getBottom() + 1, formula.getWidth(), 15, Justification::centredLeft);
}
void TableEditor::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    auto top = r.removeFromTop (24);
    top.removeFromLeft (340);
    const int widths[] = { 66, 66, 66, 72, 96, 62, 52, 72, 62 };
    for (int i = 0; i < 9; ++i) { if (i == 8) top.removeFromLeft (std::max (0, top.getWidth() - widths[i])); buttons[i]->setBounds (top.removeFromLeft (widths[i])); top.removeFromLeft (4); }
    r.removeFromTop (6);
    auto line = r.removeFromTop (24);
    buttons[10]->setBounds (line.removeFromRight (66)); line.removeFromRight (4);
    buttons[9]->setBounds (line.removeFromRight (80)); line.removeFromRight (4);
    formula.setBounds (line);
    r.removeFromTop (17);
    stripView.setBounds (r.removeFromBottom (74)); r.removeFromBottom (6);
    strip->setSize (std::max (1, strip->count() * Strip::step), stripView.getHeight() - 9);
    auto left = r.removeFromLeft (78); r.removeFromLeft (6);
    for (auto* g : grids) { g->setBounds (left.removeFromTop (22)); left.removeFromTop (3); }
    left.removeFromTop (5);
    for (auto* t : tools) { t->setBounds (left.removeFromTop (22)); left.removeFromTop (3); }
    phases->setBounds (r.removeFromBottom (64)); r.removeFromBottom (5);
    amplitudes->setBounds (r.removeFromBottom (110)); r.removeFromBottom (5);
    canvas->setBounds (r);
}
}
