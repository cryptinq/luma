#include "ui/Movement.h"

namespace houle
{
using juce::Justification;

const std::vector<std::pair<const char*, Path>>& factoryPaths()
{
    static const auto list = []
    {
        std::vector<std::pair<const char*, Path>> l;
        const auto add = [&] (const char* n, std::vector<PathPoint> p, bool closed = true, bool round = true) { Path q; q.points = std::move (p); q.closed = closed; q.round = round; l.emplace_back (n, q); };
        const auto turn = [] (int n, auto&& radius, auto&& angle) { std::vector<PathPoint> v; for (int i = 0; i < n; ++i) { const float t = float (i) / float (n), r = radius (t, i), a = angle (t) * 6.2831853f; v.push_back ({ 0.5f + r * std::sin (a), 0.5f + r * std::cos (a) }); } return v; };
        add ("Circle", turn (12, [] (float, int) { return 0.46f; }, [] (float t) { return t; }));
        add ("Diamond", { { 0.5f, 0.96f }, { 0.96f, 0.5f }, { 0.5f, 0.04f }, { 0.04f, 0.5f } }, true, false);
        add ("Square", { { 0.05f, 0.95f }, { 0.95f, 0.95f }, { 0.95f, 0.05f }, { 0.05f, 0.05f } }, true, false);
        std::vector<PathPoint> eight;
        for (int i = 0; i < 24; ++i) { const float a = float (i) / 24 * 6.2831853f; eight.push_back ({ 0.5f + 0.46f * std::sin (a), 0.5f + 0.4f * std::sin (2 * a) }); }
        add ("Figure Eight", eight);
        add ("Star", turn (10, [] (float, int i) { return i % 2 ? 0.2f : 0.48f; }, [] (float t) { return t; }), true, false);
        add ("Flower", turn (30, [] (float t, int) { return 0.3f + 0.17f * std::cos (t * 5 * 6.2831853f); }, [] (float t) { return t; }));
        add ("Spiral", turn (36, [] (float t, int) { return 0.03f + 0.44f * t; }, [] (float t) { return t * 3; }), false);
        add ("Coastline", { { 0.04f, 0.3f }, { 0.14f, 0.52f }, { 0.22f, 0.4f }, { 0.34f, 0.72f }, { 0.44f, 0.6f }, { 0.52f, 0.9f }, { 0.66f, 0.55f }, { 0.74f, 0.7f }, { 0.86f, 0.3f }, { 0.96f, 0.45f } }, false, false);
        return l;
    }();
    return list;
}

SquareView::SquareView (Ui& u, int l) : Live (u), lfo (l) { setWantsKeyboardFocus (true); setTitle ("X and Y of the LFO"); path = u.patch().paths[size_t (l)]; }
juce::Rectangle<float> SquareView::square() const
{
    // As wide as there is room for: X and Y are read on their own scales.
    return getLocalBounds().toFloat().reduced (8, 8);
}
juce::Point<float> SquareView::toScreen (PathPoint p) const { const auto a = square(); return { a.getX() + p.x * a.getWidth(), a.getBottom() - p.y * a.getHeight() }; }
PathPoint SquareView::fromScreen (juce::Point<float> p) const { const auto a = square(); return { juce::jlimit (0.0f, 1.0f, (p.x - a.getX()) / a.getWidth()), juce::jlimit (0.0f, 1.0f, (a.getBottom() - p.y) / a.getHeight()) }; }
int SquareView::pointAt (juce::Point<float> p) const
{
    int best = -1; float d = 9;
    for (size_t i = 0; i < path.points.size(); ++i) if (const float k = toScreen (path.points[i]).getDistanceFrom (p); k < d) { d = k; best = int (i); }
    return best;
}
void SquareView::apply (const Path& p) { path = p; ui.p.edit ([&] (Patch& q) { q.paths[size_t (lfo)] = p; }); repaint(); }
void SquareView::tick()
{
    if (! ui.visible (*this)) return;
    if (const auto& p = ui.patch().paths[size_t (lfo)]; ! (p == path)) { path = p; chosen = -1; repaint(); }
    if (std::exchange (drawn, kind) != kind) { trails = 0; repaint(); }
    const bool runs = ui.p.engine.heard() && ui.countFrom (Source::Lfo1 + lfo) + ui.countFrom (Source::LfoY1 + lfo) > 0;
    const float nx = runs ? ui.p.engine.shownLfoOut (lfo, 0) : -1, ny = runs ? ui.p.engine.shownLfoOut (lfo, 1) : -1;
    if (nx == x && ny == y) return;
    if (nx < 0) trails = 0;
    else { for (int i = std::min (trails, int (std::size (trail)) - 1); i > 0; --i) trail[i] = trail[i - 1]; trail[0] = toScreen ({ nx, ny }); trails = std::min (trails + 1, int (std::size (trail))); }
    x = nx; y = ny;
    repaint();
}
void SquareView::paint (juce::Graphics& g)
{
    const auto a = square();
    const auto colour = sourceColour (Source::Lfo1 + lfo);
    g.setColour (theme::well); g.fillRoundedRectangle (getLocalBounds().toFloat(), 3);
    g.setColour (theme::line.withAlpha (0.7f));
    for (int i = 0; i <= 4; ++i) { g.drawVerticalLine (int (a.getX() + a.getWidth() * float (i) / 4), a.getY(), a.getBottom()); g.drawHorizontalLine (int (a.getY() + a.getHeight() * float (i) / 4), a.getX(), a.getRight()); }
    g.setColour (theme::dim); g.setFont (theme::label (10));
    g.drawText ("X", juce::Rectangle<float> (a.getRight() - 14, a.getBottom() - 13, 12, 12), Justification::centred);
    g.drawText ("Y", juce::Rectangle<float> (a.getX() + 2, a.getY() + 1, 12, 12), Justification::centred);
    juce::Path line;
    const auto go = [&] (PathPoint p, bool first) { const auto c = toScreen (p); first ? line.startNewSubPath (c) : line.lineTo (c); };
    if (! stroke.empty()) for (size_t i = 0; i < stroke.size(); ++i) go (stroke[i], i == 0);
    else if (kind == LfoKind::Path) { const auto v = path.line (24); for (size_t i = 0; i < v.size(); ++i) go (v[i], i == 0); }
    else if (kind == LfoKind::Lorenz || kind == LfoKind::Rossler)
        for (int i = 0; i <= 40 * 48; ++i) { PathPoint p; chaosAt (kind, double (i) / 48, p.x, p.y); go (p, i == 0); }
    g.setColour (kind == LfoKind::Path ? colour : colour.withAlpha (0.35f));
    g.strokePath (line, juce::PathStrokeType (kind == LfoKind::Path ? 1.8f : 1.0f, juce::PathStrokeType::curved));
    if (kind == LfoKind::Hold && x < 0) { g.setColour (theme::dim); g.setFont (theme::label (12)); g.drawText ("A new pair of random values at each turn", getLocalBounds(), Justification::centred); }
    if (kind == LfoKind::Path && stroke.empty() && ! freehand && path.points.size() <= 120)
        for (size_t i = 0; i < path.points.size(); ++i)
        {
            const auto c = juce::Rectangle<float> (8, 8).withCentre (toScreen (path.points[i]));
            g.setColour (int (i) == chosen ? theme::action : i == 0 ? colour : theme::background); g.fillEllipse (c); // the first one is where it starts
            g.setColour (int (i) == hover ? theme::text : colour); g.drawEllipse (c, 1.5f);
        }
    for (int i = trails; --i > 0;)
    {
        g.setColour (theme::text.withAlpha (0.6f * (1 - float (i) / float (trails))));
        if (kind == LfoKind::Hold) g.fillEllipse (juce::Rectangle<float> (4, 4).withCentre (trail[i])); else g.drawLine ({ trail[i], trail[i - 1] }, 1.6f);
    }
    if (x >= 0) { g.setColour (theme::text); g.fillEllipse (juce::Rectangle<float> (8, 8).withCentre (toScreen ({ x, y }))); }
    if (hasKeyboardFocus (false)) { g.setColour (theme::action); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 3, 1); }
}
void SquareView::mouseMove (const juce::MouseEvent& e) { if (const int h = kind == LfoKind::Path ? pointAt (e.position) : -1; h != hover) { hover = h; repaint(); } }
void SquareView::mouseDown (const juce::MouseEvent& e)
{
    gesture.reset(); grabbed = -1; stroke.clear();
    if (kind != LfoKind::Path) return;
    if (e.mods.isPopupMenu()) { showMenu (*this); return; }
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> {});
    if (freehand) { stroke.push_back (fromScreen (e.position)); return; }
    grabbed = chosen = pointAt (e.position);
    repaint();
}
void SquareView::mouseDrag (const juce::MouseEvent& e)
{
    if (! gesture) return;
    if (! stroke.empty())
    {
        const auto p = fromScreen (e.position);
        if (toScreen (stroke.back()).getDistanceFrom (toScreen (p)) > 3 && stroke.size() < 4000) { stroke.push_back (p); repaint(); }
        return;
    }
    if (grabbed < 0 || grabbed >= int (path.points.size())) return;
    auto p = path;
    p.points[size_t (grabbed)] = fromScreen (e.position);
    apply (p);
}
void SquareView::mouseUp (const juce::MouseEvent&)
{
    if (stroke.size() > 2)
    {
        // As few points as will do: those where the hand turned, and one now and then between them.
        Path p;
        p.points.clear();
        const auto far = [] (PathPoint a, PathPoint b) { return std::hypot (a.x - b.x, a.y - b.y); };
        const float each = std::max (0.03f, [&] { float d = 0; for (size_t i = 1; i < stroke.size(); ++i) d += far (stroke[i], stroke[i - 1]); return d; }() / 100);
        p.points.push_back (stroke[0]);
        for (auto& q : stroke) if (far (q, p.points.back()) >= each) p.points.push_back (q);
        p.closed = p.points.size() > 3 && far (p.points.back(), p.points.front()) < 0.12f; // back where it began
        if (p.points.size() >= 2) apply (p);
    }
    stroke.clear();
    gesture.reset(); grabbed = -1;
    repaint();
}
void SquareView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (kind != LfoKind::Path || freehand || e.mods.isPopupMenu()) return;
    auto p = path;
    if (const int i = pointAt (e.position); i >= 0) { if (p.points.size() > 2) p.points.erase (p.points.begin() + i); chosen = -1; }
    else if (p.points.size() < 256)
    {
        // Between the two points whose segment is the nearest.
        const auto at = fromScreen (e.position);
        size_t best = p.points.size(); float d = 1e9f;
        const size_t n = p.points.size();
        for (size_t k = 0; k < (p.closed ? n : n - 1); ++k)
        {
            const juce::Line<float> s (toScreen (p.points[k]), toScreen (p.points[(k + 1) % n]));
            juce::Point<float> on;
            if (const float f = s.getDistanceFromPoint (e.position, on); f < d) { d = f; best = k + 1; }
        }
        p.points.insert (p.points.begin() + std::ptrdiff_t (best), at);
        chosen = int (best);
    }
    apply (p);
}
bool SquareView::keyPressed (const juce::KeyPress& k)
{
    if (kind != LfoKind::Path || chosen < 0 || chosen >= int (path.points.size())) return false;
    auto p = path;
    auto& q = p.points[size_t (chosen)];
    const float s = k.getModifiers().isShiftDown() ? 0.005f : 0.03f;
    if (k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey)) { if (p.points.size() <= 2) return true; p.points.erase (p.points.begin() + chosen); chosen = -1; }
    else if (k.isKeyCode (juce::KeyPress::leftKey)) q.x = std::max (0.0f, q.x - s);
    else if (k.isKeyCode (juce::KeyPress::rightKey)) q.x = std::min (1.0f, q.x + s);
    else if (k.isKeyCode (juce::KeyPress::downKey)) q.y = std::max (0.0f, q.y - s);
    else if (k.isKeyCode (juce::KeyPress::upKey)) q.y = std::min (1.0f, q.y + s);
    else return false;
    apply (p);
    return true;
}
void SquareView::showMenu (juce::Component& at)
{
    juce::PopupMenu m;
    for (auto& [name, p] : factoryPaths()) m.addItem (name, true, p == path, [this, &p = p] { apply (p); });
    m.addSeparator();
    m.addItem ("Round", true, path.round, [this] { auto p = path; p.round = ! p.round; apply (p); });
    m.addItem ("Closed", true, path.closed, [this] { auto p = path; p.closed = ! p.closed; apply (p); });
    m.addItem ("The other way round", [this] { auto p = path; std::reverse (p.points.begin(), p.points.end()); apply (p); });
    ui.showMenu (m, at);
}

// --- Drawn filter
static const char* const kindNames[] = { "Low-pass", "High-pass", "Band-pass", "Notch", "Bell" };
static float across (float hz) { return std::log (hz / 20) / std::log (1000.0f); }
static constexpr float span = 30; // dB, up and down

DrawnFilterEditor::DrawnFilterEditor (Ui& u, std::function<std::shared_ptr<const DrawnFilter>()> g, std::function<void (std::shared_ptr<const DrawnFilter>)> s, int px_, int py_)
    : Live (u), get (std::move (g)), set (std::move (s)), filter (get()), x (px_), y (py_),
      add ("+ ADD", [this] { edit ([] (auto& e) { if (e.size() < size_t (DrawnFilter::most)) e.push_back ({ DrawnElement::Bell, 1000, 2, 9 }); }); chosen = int (state().size()) - 1; }, "Adds an element, eight at most"),
      kinds ("", [this] { if (chosen >= 0) kindMenu (chosen, kinds); }, "What the chosen element does"),
      states ("STATE", [this]
      {
          juce::PopupMenu m;
          for (auto& [n, e] : DrawnFilter::statePresets()) m.addItem (n, [this, &e = e] { edit ([&] (auto& to) { to = e; }); });
          ui.showMenu (m, states);
      }, "Puts a ready-made filter in this corner"),
      presets ("ALL FOUR", [this]
      {
          juce::PopupMenu m;
          for (auto& [n, d] : DrawnFilter::presets()) m.addItem (n, true, *d == *filter, [this, &d = d] { set (d); });
          ui.showMenu (m, presets);
      }, "Ready-made sets of four")
{
    setTitle ("Drawn filter");
    setWantsKeyboardFocus (true);
    static const char* const names[] = { "1", "2", "3", "4" };
    static const char* const helps[] = { "The filter at the bottom left", "The filter at the bottom right", "The filter at the top left", "The filter at the top right" };
    for (int i = 0; i < DrawnFilter::corners; ++i) addAndMakeVisible (corners.add (new Push (names[i], [this, i] { choose (i); }, helps[i])));
    for (auto* b : { &add, &kinds, &states, &presets }) addAndMakeVisible (b);
    choose (0);
}
void DrawnFilterEditor::choose (int i) { corner = i; chosen = -1; for (int k = 0; k < corners.size(); ++k) { corners[k]->selected = k == i; corners[k]->repaint(); } repaint(); }
void DrawnFilterEditor::edit (const std::function<void (std::vector<DrawnElement>&)>& f)
{
    auto s = filter->states;
    f (s[size_t (corner)]);
    set (filter = DrawnFilter::make (std::move (s)));
    repaint();
}
void DrawnFilterEditor::tick()
{
    if (auto now = get(); now && ! (*now == *filter)) { filter = now; repaint(); }
    if (chosen >= int (state().size())) chosen = -1;
    kinds.setVisible (chosen >= 0);
    if (chosen >= 0) kinds.setButtonText (kindNames[state()[size_t (chosen)].kind]);
    const float nx = ui.now (x), ny = ui.now (y);
    if (nx != px || ny != py) { px = nx; py = ny; repaint(); }
}
juce::Point<float> DrawnFilterEditor::handle (const DrawnElement& e) const
{
    const auto r = graph();
    const float up = e.kind == DrawnElement::Bell ? e.gain : juce::Decibels::gainToDecibels (e.q);
    return { r.getX() + across (e.hz) * r.getWidth(), r.getCentreY() - juce::jlimit (-span, span, up) / span * r.getHeight() / 2 };
}
int DrawnFilterEditor::elementAt (juce::Point<float> p) const
{
    int best = -1; float d = 11;
    for (size_t i = 0; i < state().size(); ++i) if (const float k = handle (state()[i]).getDistanceFrom (p); k < d) { d = k; best = int (i); }
    return best;
}
void DrawnFilterEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    const auto r = graph();
    g.setColour (theme::well); g.fillRoundedRectangle (r, 3);
    g.setColour (theme::line.withAlpha (0.7f));
    for (float hz : { 100.0f, 1000.0f, 10000.0f }) g.drawVerticalLine (int (r.getX() + across (hz) * r.getWidth()), r.getY(), r.getBottom());
    for (int db : { -20, -10, 0, 10, 20 }) g.drawHorizontalLine (int (r.getCentreY() - float (db) / span * r.getHeight() / 2), r.getX(), r.getRight());
    constexpr int points = 160;
    std::array<float, points> f, db;
    for (int i = 0; i < points; ++i) f[size_t (i)] = 20 * std::pow (1000.0f, float (i) / (points - 1));
    const auto curve = [&] (float vx, float vy, juce::Colour c, float w)
    {
        FilterSettings s;
        s.type = findFilterType ("drawn"); s.cutoff = 1000; s.resonance = 0; s.var = vx; s.y = vy; s.drawn = filter.get();
        filterResponse (s, 96000, f.data(), db.data(), points, nullptr, 8192);
        juce::Path p;
        for (int i = 0; i < points; ++i) { const juce::Point<float> q (r.getX() + r.getWidth() * float (i) / (points - 1), r.getCentreY() - juce::jlimit (-span, span, db[size_t (i)]) / span * r.getHeight() / 2); i ? p.lineTo (q) : p.startNewSubPath (q); }
        g.setColour (c); g.strokePath (p, juce::PathStrokeType (w));
    };
    curve (px, py, theme::dim, 1.2f);            // what is heard, with the cutoff at 1 kHz
    curve (float (corner & 1), float (corner >> 1), theme::wave, 1.8f);
    for (size_t i = 0; i < state().size(); ++i)
    {
        const auto c = juce::Rectangle<float> (10, 10).withCentre (handle (state()[i]));
        g.setColour (int (i) == chosen ? theme::action : theme::background); g.fillEllipse (c);
        g.setColour (theme::text); g.drawEllipse (c, 1.4f);
    }
    g.setColour (theme::dim); g.setFont (theme::value (10));
    if (chosen >= 0)
    {
        const auto& e = state()[size_t (chosen)];
        g.drawText (juce::String (int (e.hz)) + " Hz   Q " + juce::String (e.q, 2) + (e.kind == DrawnElement::Bell ? "   " + juce::String (e.gain, 1) + " dB" : juce::String()), r.reduced (6, 4), Justification::bottomLeft);
    }
    else g.drawText (state().empty() ? "Nothing here: the sound goes through. ADD puts an element" : "Drag an element. Wheel: Q. Double-click: another kind", r.reduced (6, 4), Justification::bottomLeft);
    const auto p = pad();
    g.setColour (theme::well); g.fillRoundedRectangle (p, 3);
    g.setColour (theme::line); g.drawVerticalLine (int (p.getCentreX()), p.getY(), p.getBottom()); g.drawHorizontalLine (int (p.getCentreY()), p.getX(), p.getRight());
    g.setFont (theme::label (11, true));
    for (int i = 0; i < 4; ++i)
    {
        g.setColour (i == corner ? theme::action : theme::dim);
        g.drawText (juce::String (i + 1), juce::Rectangle<float> (14, 14).withCentre ({ i & 1 ? p.getRight() - 9 : p.getX() + 9, i >> 1 ? p.getY() + 9 : p.getBottom() - 9 }), Justification::centred);
    }
    g.setColour (theme::text); g.fillEllipse (juce::Rectangle<float> (9, 9).withCentre ({ p.getX() + px * p.getWidth(), p.getBottom() - py * p.getHeight() }));
}
void DrawnFilterEditor::resized()
{
    int cx = 8;
    for (auto* c : corners) { c->setBounds (cx, 7, 26, 21); cx += 29; }
    add.setBounds (cx + 8, 7, 52, 21); states.setBounds (cx + 64, 7, 52, 21); kinds.setBounds (cx + 124, 7, 84, 21);
    presets.setBounds (getWidth() - 130, 7, 122, 21);
}
void DrawnFilterEditor::mouseDown (const juce::MouseEvent& e)
{
    gesture.reset(); onPad = pad().contains (e.position);
    if (onPad)
    {
        if (e.mods.isPopupMenu()) { juce::PopupMenu m; m.addItem ("X...", [this] { parameterMenu (ui, x, *this); }); m.addItem ("Y...", [this] { parameterMenu (ui, y, *this); }); ui.showMenu (m, *this); onPad = false; return; }
        gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { x, y });
        mouseDrag (e);
        return;
    }
    chosen = elementAt (e.position);
    if (chosen >= 0 && e.mods.isPopupMenu()) kindMenu (chosen, *this);
    else if (chosen >= 0) gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> {});
    repaint();
}
void DrawnFilterEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (! gesture) return;
    if (onPad)
    {
        const auto p = pad();
        ui.p.parameter (x).change (juce::jlimit (0.0f, 1.0f, (e.position.x - p.getX()) / p.getWidth()));
        ui.p.parameter (y).change (juce::jlimit (0.0f, 1.0f, (p.getBottom() - e.position.y) / p.getHeight()));
        return;
    }
    if (chosen < 0 || chosen >= int (state().size())) return;
    const auto r = graph();
    const float hz = 20 * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / r.getWidth())), up = (r.getCentreY() - e.position.y) / (r.getHeight() / 2) * span;
    edit ([&] (auto& s) { auto& k = s[size_t (chosen)]; k.hz = hz; if (k.kind == DrawnElement::Bell) k.gain = up; else k.q = juce::Decibels::decibelsToGain (up); });
}
void DrawnFilterEditor::mouseUp (const juce::MouseEvent&) { gesture.reset(); onPad = false; }
void DrawnFilterEditor::mouseDoubleClick (const juce::MouseEvent& e) { if (const int i = elementAt (e.position); i >= 0) edit ([&] (auto& s) { s[size_t (i)].kind = (s[size_t (i)].kind + 1) % DrawnElement::Count; }); }
void DrawnFilterEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float turn = ui.wheel (w);
    const int i = elementAt (e.position) >= 0 ? elementAt (e.position) : chosen;
    if (turn == 0) juce::Component::mouseWheelMove (e, w);
    else if (i >= 0) edit ([&] (auto& s) { s[size_t (i)].q *= turn > 0 ? 1.12f : 1 / 1.12f; });
}
bool DrawnFilterEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0)) { choose ((corner + 1) % 4); return true; }
    if (chosen < 0 && ! state().empty() && k.isKeyCode (juce::KeyPress::returnKey)) { chosen = 0; repaint(); return true; }
    if (chosen < 0) return false;
    if (k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey)) { const int i = std::exchange (chosen, -1); edit ([&] (auto& s) { s.erase (s.begin() + i); }); return true; }
    const float s = k.getModifiers().isShiftDown() ? 1.01f : 1.06f, db = k.getModifiers().isShiftDown() ? 0.2f : 1.0f;
    const int i = chosen;
    const auto up = [&] (float d) { edit ([&] (auto& a) { auto& e = a[size_t (i)]; if (e.kind == DrawnElement::Bell) e.gain += d; else e.q *= juce::Decibels::decibelsToGain (d); }); };
    if (k.isKeyCode (juce::KeyPress::leftKey)) edit ([&] (auto& a) { a[size_t (i)].hz /= s; });
    else if (k.isKeyCode (juce::KeyPress::rightKey)) edit ([&] (auto& a) { a[size_t (i)].hz *= s; });
    else if (k.isKeyCode (juce::KeyPress::upKey)) up (db);
    else if (k.isKeyCode (juce::KeyPress::downKey)) up (-db);
    else return false;
    return true;
}
void DrawnFilterEditor::kindMenu (int i, juce::Component& at)
{
    juce::PopupMenu m;
    for (int k = 0; k < DrawnElement::Count; ++k) m.addItem (kindNames[k], true, state()[size_t (i)].kind == k, [this, i, k] { edit ([&] (auto& s) { if (i < int (s.size())) s[size_t (i)].kind = k; }); });
    m.addSeparator();
    m.addItem ("Remove", [this, i] { chosen = -1; edit ([&] (auto& s) { if (i < int (s.size())) s.erase (s.begin() + i); }); });
    ui.showMenu (m, at);
}
}
