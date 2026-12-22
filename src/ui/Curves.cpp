#include "ui/Curves.h"
#include "state/State.h"

namespace houle
{
static juce::File shapeFolder() { return state::userFolder().getChildFile ("Shapes"); }

const std::vector<std::pair<juce::String, Shape>>& factoryShapes()
{
    static const auto list = []
    {
        std::vector<std::pair<juce::String, Shape>> l;
        const auto add = [&] (const char* n, std::vector<ShapePoint> p) { Shape s; s.points = std::move (p); l.emplace_back (n, s); };
        add ("Triangle", { { 0, 0, 0 }, { 0.5f, 1, 0 }, { 1, 0, 0 } });
        std::vector<ShapePoint> sine;
        for (int i = 0; i <= 16; ++i) sine.push_back ({ float (i) / 16, 0.5f - 0.5f * std::cos (float (i) / 16 * 6.2831853f), 0 });
        add ("Sine", sine);
        add ("Saw Down", { { 0, 1, 0 }, { 1, 0, 0 } });
        add ("Saw Up", { { 0, 0, 0 }, { 1, 1, 0 } });
        add ("Square", { { 0, 1, 0 }, { 0.5f, 1, 0 }, { 0.5f, 0, 0 }, { 1, 0, 0 } });
        add ("Pulse 25%", { { 0, 1, 0 }, { 0.25f, 1, 0 }, { 0.25f, 0, 0 }, { 1, 0, 0 } });
        add ("Pluck", { { 0, 1, 0.6f }, { 1, 0, 0 } });
        add ("Swell", { { 0, 0, -0.6f }, { 1, 1, 0 } });
        add ("Duck", { { 0, 0, 0.35f }, { 0.75f, 1, 0 }, { 1, 1, 0 } });
        add ("Double Peak", { { 0, 0, 0.2f }, { 0.15f, 1, 0.4f }, { 0.5f, 0, 0.2f }, { 0.65f, 0.6f, 0.4f }, { 1, 0, 0 } });
        const auto steps = [&] (const char* n, std::vector<float> v)
        {
            std::vector<ShapePoint> p;
            for (size_t i = 0; i < v.size(); ++i) { p.push_back ({ float (i) / float (v.size()), v[i], 0 }); p.push_back ({ float (i + 1) / float (v.size()), v[i], 0 }); }
            add (n, p);
        };
        steps ("Stairs Up", { 0, 0.143f, 0.286f, 0.429f, 0.571f, 0.714f, 0.857f, 1 });
        steps ("Gate Pattern", { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0 });
        steps ("Wander", { 0.4f, 0.9f, 0.1f, 0.6f, 0.75f, 0.2f, 1, 0.35f });

        // Of a formula, by segments.
        const auto curve = [&] (const char* n, int parts, const std::function<float (float)>& f)
        {
            std::vector<ShapePoint> p;
            for (int i = 0; i <= parts; ++i) p.push_back ({ float (i) / float (parts), juce::jlimit (0.0f, 1.0f, f (float (i) / float (parts))), 0 });
            add (n, p);
        };
        constexpr float turn = 6.2831853f;
        // Waves
        curve ("Cosine", 16, [] (float x) { return 0.5f + 0.5f * std::cos (x * turn); });
        curve ("Half Sine", 16, [] (float x) { return std::sin (x * turn / 2); });
        curve ("Two Sines", 32, [] (float x) { return 0.5f - 0.25f * std::cos (x * turn) - 0.25f * std::cos (x * turn * 2); });
        curve ("Three Sines", 48, [] (float x) { return 0.5f - 0.25f * std::cos (x * turn) - 0.25f * std::cos (x * turn * 3); });
        curve ("Growing Waves", 64, [] (float x) { return 0.5f + 0.5f * x * std::sin (x * turn * 4); });
        curve ("Fading Waves", 64, [] (float x) { return 0.5f + 0.5f * (1 - x) * std::cos (x * turn * 4); });
        curve ("Hurrying", 64, [] (float x) { return 0.5f - 0.5f * std::cos (x * x * turn * 6); });
        curve ("Slowing", 64, [] (float x) { return 0.5f - 0.5f * std::cos ((1 - (1 - x) * (1 - x)) * turn * 6); });
        curve ("Flat Tops", 32, [] (float x) { return 0.5f - 0.6f * std::cos (x * turn); });
        add ("Leaning Triangle", { { 0, 0, 0 }, { 0.2f, 1, 0 }, { 1, 0, 0 } });
        add ("Late Triangle", { { 0, 0, 0 }, { 0.8f, 1, 0 }, { 1, 0, 0 } });
        add ("Trapeze", { { 0, 0, 0 }, { 0.2f, 1, 0 }, { 0.5f, 1, 0 }, { 0.7f, 0, 0 }, { 1, 0, 0 } });
        add ("Sharp Peaks", { { 0, 0, -0.7f }, { 0.5f, 1, 0.7f }, { 1, 0, 0 } });
        add ("Round Peaks", { { 0, 0, 0.7f }, { 0.5f, 1, -0.7f }, { 1, 0, 0 } });
        add ("Two Saws", { { 0, 1, 0 }, { 0.5f, 0, 0 }, { 0.5f, 1, 0 }, { 1, 0, 0 } });
        add ("Four Saws", { { 0, 1, 0 }, { 0.25f, 0, 0 }, { 0.25f, 1, 0 }, { 0.5f, 0, 0 }, { 0.5f, 1, 0 }, { 0.75f, 0, 0 }, { 0.75f, 1, 0 }, { 1, 0, 0 } });
        add ("Pulse 12%", { { 0, 1, 0 }, { 0.125f, 1, 0 }, { 0.125f, 0, 0 }, { 1, 0, 0 } });
        add ("Pulse 75%", { { 0, 1, 0 }, { 0.75f, 1, 0 }, { 0.75f, 0, 0 }, { 1, 0, 0 } });
        curve ("Shiver", 64, [] (float x) { return 0.5f - 0.35f * std::cos (x * turn) + 0.12f * std::sin (x * turn * 13); });
        // Movements played once
        add ("Fast Pluck", { { 0, 1, 0.9f }, { 0.5f, 0, 0 }, { 1, 0, 0 } });
        add ("Two Plucks", { { 0, 1, 0.7f }, { 0.5f, 0, 0 }, { 0.5f, 0.6f, 0.7f }, { 1, 0, 0 } });
        add ("Bounce", { { 0, 1, 0.5f }, { 0.4f, 0, 0 }, { 0.4f, 0.6f, 0.5f }, { 0.65f, 0, 0 }, { 0.65f, 0.35f, 0.5f }, { 0.82f, 0, 0 }, { 0.82f, 0.18f, 0.5f }, { 0.93f, 0, 0 }, { 1, 0, 0 } });
        add ("Late Rise", { { 0, 0, 0 }, { 0.5f, 0, -0.5f }, { 1, 1, 0 } });
        add ("Rise and Hold", { { 0, 0, 0.5f }, { 0.4f, 1, 0 }, { 1, 1, 0 } });
        add ("Dip", { { 0, 1, -0.4f }, { 0.35f, 0, 0.4f }, { 1, 1, 0 } });
        add ("Bite", { { 0, 0.3f, 0.3f }, { 0.08f, 1, 0.7f }, { 0.5f, 0.3f, 0 }, { 1, 0.3f, 0 } });
        add ("Overshoot", { { 0, 0, 0.6f }, { 0.25f, 1, -0.2f }, { 0.45f, 0.55f, 0 }, { 0.65f, 0.75f, 0 }, { 1, 0.7f, 0 } });
        add ("Reverse and Cut", { { 0, 0, -0.8f }, { 0.94f, 1, 0 }, { 0.95f, 0, 0 }, { 1, 0, 0 } });
        // Duckers
        add ("Hard Duck", { { 0, 0, 0.7f }, { 0.4f, 1, 0 }, { 1, 1, 0 } });
        add ("Slow Duck", { { 0, 0, -0.35f }, { 1, 1, 0 } });
        add ("Duck Twice", { { 0, 0, 0.4f }, { 0.5f, 1, 0 }, { 0.5f, 0.3f, 0.4f }, { 0.85f, 1, 0 }, { 1, 1, 0 } });
        add ("Off Beat", { { 0, 0, 0 }, { 0.5f, 0, 0 }, { 0.5f, 1, 0.3f }, { 1, 0, 0 } });
        // Rhythms, in sixteen steps
        const auto beats = [&] (const char* n, const char* text, bool falling)
        {
            std::vector<ShapePoint> p;
            for (int i = 0; i < 16; ++i)
            {
                const float v = text[i] == 'x' ? 1.0f : text[i] == 'o' ? 0.55f : 0.0f, a = float (i) / 16, b = float (i + 1) / 16;
                p.push_back ({ a, v, falling && v > 0 ? 0.5f : 0.0f }); p.push_back ({ b, falling ? 0.0f : v, 0 });
            }
            add (n, p);
        };
        beats ("Gate 3-3-2", "x..x..x.x..x..x.", false);
        beats ("Gate Gallop", "x.xxx.xxx.xxx.xx", false);
        beats ("Gate Offbeats", "..x...x...x...x.", false);
        beats ("Gate Broken", "x..xo.x..xx.o.x.", false);
        beats ("Gate Half", "xxxx....xxxx....", false);
        beats ("Gate Sparse", "x.....x...x.....", false);
        beats ("Plucks 3-3-2", "x..x..x.x..x..x.", true);
        beats ("Plucks Sixteenths", "xoxoxoxoxoxoxoxo", true);
        beats ("Plucks Syncopated", "x..o..x.o.x..ox.", true);
        beats ("Plucks Fill", "x...x...x.x.xxxx", true);
        // Stairs
        steps ("Stairs Down", { 1, 0.857f, 0.714f, 0.571f, 0.429f, 0.286f, 0.143f, 0 });
        steps ("Up and Down", { 0, 0.25f, 0.5f, 0.75f, 1, 0.75f, 0.5f, 0.25f });
        steps ("Octaves", { 0, 1, 0, 1, 0.5f, 1, 0, 0.5f });
        steps ("Four Levels", { 1, 0.33f, 0.66f, 0 });
        steps ("Wander Far", { 0.5f, 0.12f, 0.83f, 0.3f, 1, 0.61f, 0, 0.72f, 0.2f, 0.94f, 0.41f, 0.08f, 0.67f, 0.35f, 0.88f, 0.55f });
        return l;
    }();
    return list;
}

ShapeEditor::ShapeEditor (Ui& u, std::function<Shape()> g, std::function<void (const Shape&)> s) : Live (u), get (std::move (g)), set (std::move (s))
{
    setWantsKeyboardFocus (true);
    setTitle ("Curve");
    setTooltip ("Double-click adds or removes a point. Drag a small ring to bend a segment. Drag around points to select several.");
    shape = get();
}
juce::Point<float> ShapeEditor::toScreen (float x, float y) const { const auto a = area(); return { a.getX() + x * a.getWidth(), a.getBottom() - y * a.getHeight() }; }
juce::Point<float> ShapeEditor::fromScreen (juce::Point<float> p) const
{
    const auto a = area();
    return { juce::jlimit (0.0f, 1.0f, (p.x - a.getX()) / a.getWidth()), juce::jlimit (0.0f, 1.0f, (a.getBottom() - p.y) / a.getHeight()) };
}
void ShapeEditor::tick()
{
    if (! ui.visible (*this)) return;
    if (auto s = get(); ! (s == shape)) { shape = std::move (s); chosen.clear(); repaint(); }
    const float now = position ? position() : -1;
    if (std::fabs (now - shown) < 0.0015f) return;
    // Only the two places where the marker was and is.
    for (float x : { shown, now }) if (x >= 0) { const auto c = toScreen (x, shape.at (x)); repaint (int (c.x) - 7, 0, 14, getHeight()); }
    shown = now;
}
void ShapeEditor::paint (juce::Graphics& g)
{
    const auto a = area();
    g.setColour (theme::well);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 3);
    g.setColour (theme::line.withAlpha (0.7f));
    for (int i = 0; i <= gridX; ++i) g.drawVerticalLine (int (a.getX() + a.getWidth() * float (i) / float (gridX)), a.getY(), a.getBottom());
    for (int i = 0; i <= gridY; ++i) g.drawHorizontalLine (int (a.getY() + a.getHeight() * float (i) / float (gridY)), a.getX(), a.getRight());

    juce::Path line;
    for (size_t i = 0; i < shape.points.size(); ++i)
    {
        const auto& p = shape.points[i];
        const auto c = toScreen (p.x, p.y);
        if (i == 0) { line.startNewSubPath (c); continue; }
        const auto& q = shape.points[i - 1];
        if (std::fabs (q.curve) > 0.005f && p.x > q.x)
            for (int k = 1; k < 24; ++k) { const float t = float (k) / 24; line.lineTo (toScreen (q.x + (p.x - q.x) * t, q.y + (p.y - q.y) * Envelope::shape (t, q.curve))); }
        line.lineTo (c);
    }
    auto fill = line;
    fill.lineTo (a.getBottomRight()); fill.lineTo (a.getBottomLeft()); fill.closeSubPath();
    g.setColour (colour.withAlpha (0.14f));
    g.fillPath (fill);
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));

    if (canLoop && shape.loop >= 0 && shape.loop < int (shape.points.size()))
    {
        const float x = toScreen (shape.points[size_t (shape.loop)].x, 0).x;
        g.setColour (theme::action);
        g.drawLine (x, a.getY(), x, a.getBottom(), 1.5f);
        g.setFont (theme::label (10));
        g.drawText ("LOOP", int (x) + 3, int (a.getY()), 40, 12, juce::Justification::centredLeft);
    }
    if (tool == Select && shape.points.size() <= 200)
        for (size_t i = 0; i < shape.points.size(); ++i)
        {
            const auto& p = shape.points[i];
            const auto c = toScreen (p.x, p.y);
            if (i + 1 < shape.points.size() && shape.points[i + 1].x - p.x > 0.02f && std::fabs (shape.points[i + 1].y - p.y) > 0.01f)
            {
                const float m = (p.x + shape.points[i + 1].x) / 2;
                g.setColour (colour.withAlpha (0.7f));
                g.drawEllipse (juce::Rectangle<float> (5, 5).withCentre (toScreen (m, shape.at (m))), 1);
            }
            const bool on = chosen.count (int (i)) > 0;
            g.setColour (on ? theme::action : theme::background);
            g.fillEllipse (juce::Rectangle<float> (8, 8).withCentre (c));
            g.setColour (on || int (i) == hover ? theme::text : colour);
            g.drawEllipse (juce::Rectangle<float> (8, 8).withCentre (c), 1.5f);
        }
    if (action == Lasso) { g.setColour (theme::text.withAlpha (0.12f)); g.fillRect (lasso); g.setColour (theme::text); g.drawRect (lasso, 1); }
    if (shown >= 0)
    {
        g.setColour (theme::text);
        g.fillEllipse (juce::Rectangle<float> (7, 7).withCentre (toScreen (shown, shape.at (shown))));
    }
    if (hasKeyboardFocus (false)) { g.setColour (theme::action); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 3, 1); }
}
int ShapeEditor::pointAt (juce::Point<float> p) const
{
    int best = -1;
    float d = 9;
    for (size_t i = 0; i < shape.points.size(); ++i)
        if (const float x = toScreen (shape.points[i].x, shape.points[i].y).getDistanceFrom (p); x < d) { d = x; best = int (i); }
    return best;
}
int ShapeEditor::handleAt (juce::Point<float> p) const
{
    for (size_t i = 0; i + 1 < shape.points.size(); ++i)
    {
        const auto &a = shape.points[i], &b = shape.points[i + 1];
        if (b.x - a.x <= 0.02f || std::fabs (b.y - a.y) <= 0.01f) continue;
        const float m = (a.x + b.x) / 2;
        if (toScreen (m, shape.at (m)).getDistanceFrom (p) < 8) return int (i);
    }
    return -1;
}
void ShapeEditor::apply (const Shape& s) { shape = s; set (s); repaint(); }

void ShapeEditor::mouseMove (const juce::MouseEvent& e) { if (const int h = pointAt (e.position); h != hover) { hover = h; repaint(); } }
void ShapeEditor::mouseDown (const juce::MouseEvent& e)
{
    gesture.reset(); action = None;
    if (e.mods.isPopupMenu()) { grabbed = pointAt (e.position); showMenu (*this); return; }
    grabKeyboardFocus();
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> {});
    start = shape;
    from = e.position;
    if (tool != Select) { action = Paint; draw (e.position); return; }
    if (const int i = pointAt (e.position); i >= 0)
    {
        action = Points; grabbed = i;
        if (! chosen.count (i)) { if (! e.mods.isShiftDown()) chosen.clear(); chosen.insert (i); }
        repaint();
    }
    else if (const int h = handleAt (e.position); h >= 0) { action = Bend; grabbed = h; }
    else { action = Lasso; lasso = { e.position, e.position }; if (! e.mods.isShiftDown()) chosen.clear(); repaint(); }
}
void ShapeEditor::mouseDrag (const juce::MouseEvent& e)
{
    const bool snapping = snap != e.mods.isAltDown();
    if (action == Paint) draw (e.position);
    else if (action == Lasso)
    {
        lasso = juce::Rectangle<float> (from, e.position);
        chosen.clear();
        for (size_t i = 0; i < shape.points.size(); ++i) if (lasso.contains (toScreen (shape.points[i].x, shape.points[i].y))) chosen.insert (int (i));
        repaint();
    }
    else if (action == Bend)
    {
        auto s = start;
        auto& p = s.points[size_t (grabbed)];
        const bool rises = s.points[size_t (grabbed) + 1].y > p.y;
        p.curve = juce::jlimit (-1.0f, 1.0f, p.curve + (from.y - e.position.y) * (rises ? 1.0f : -1.0f) * (e.mods.isShiftDown() ? 0.001f : 0.008f));
        apply (s);
    }
    else if (action == Points)
    {
        const auto& g = start.points[size_t (grabbed)];
        auto to = fromScreen (e.position);
        if (snapping)
        {
            to.x = std::round (to.x * float (gridX)) / float (gridX);
            // Only near a line vertically: heights are wanted between the lines too.
            const float line = std::round (to.y * float (gridY)) / float (gridY);
            if (std::fabs (line - to.y) * area().getHeight() < 6) to.y = line;
        }
        float dx = to.x - g.x;
        const float dy = to.y - g.y;
        // The points keep their order: the whole selection stops at the first obstacle.
        const int last = int (start.points.size()) - 1;
        for (int i : chosen)
        {
            const float x = start.points[size_t (i)].x;
            if (i == 0 || i == last) { dx = 0; break; }
            if (! chosen.count (i - 1)) dx = std::max (dx, start.points[size_t (i - 1)].x - x);
            if (! chosen.count (i + 1)) dx = std::min (dx, start.points[size_t (i + 1)].x - x);
        }
        auto s = start;
        for (int i : chosen) { auto& p = s.points[size_t (i)]; p.x += dx; p.y = juce::jlimit (0.0f, 1.0f, p.y + dy); }
        apply (s);
    }
}
void ShapeEditor::mouseUp (const juce::MouseEvent&)
{
    if (! gesture) return;
    action = None;
    gesture.reset();
    repaint();
}
void ShapeEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (tool != Select || e.mods.isPopupMenu()) return;
    auto s = shape;
    chosen.clear();
    if (const int i = pointAt (e.position); i >= 0)
    {
        if (i == 0 || i == int (s.points.size()) - 1) return;
        s.points.erase (s.points.begin() + i);
        if (s.loop == i) s.loop = -1; else if (s.loop > i) --s.loop;
    }
    else if (const int h = handleAt (e.position); h >= 0) s.points[size_t (h)].curve = 0;
    else
    {
        auto p = fromScreen (e.position);
        if (snap != e.mods.isAltDown()) p.x = std::round (p.x * float (gridX)) / float (gridX);
        size_t i = 1;
        while (i + 1 < s.points.size() && s.points[i].x <= p.x) ++i;
        s.points.insert (s.points.begin() + int (i), { p.x, p.y, 0 });
        if (s.loop >= int (i)) ++s.loop;
        chosen = { int (i) };
    }
    ui.p.beginEdit(); apply (s); ui.p.endEdit();
}
// Replaces one cell of the grid by an element whose height is that of the mouse.
void ShapeEditor::draw (juce::Point<float> at)
{
    const auto p = fromScreen (at);
    const float n = float (gridX), x0 = std::min (n - 1, std::floor (p.x * n)) / n, x1 = x0 + 1 / n;
    float y = p.y;
    if (snap) y = std::round (y * float (gridY)) / float (gridY);
    std::vector<ShapePoint> cell;
    switch (tool)
    {
        case Step: cell = { { x0, y, 0 }, { x1, y, 0 } }; break;
        case Ramp: cell = { { x0, 0, 0 }, { x1, y, 0 } }; break;
        case Triangle: cell = { { x0, 0, 0 }, { (x0 + x1) / 2, y, 0 }, { x1, 0, 0 } }; break;
        case Sine: for (int i = 0; i <= 8; ++i) cell.push_back ({ x0 + (x1 - x0) * float (i) / 8, y * (0.5f - 0.5f * std::cos (float (i) * 0.7853982f)), 0 }); break;
        case Select: return;
    }
    Shape s;
    s.points.clear();
    for (auto& q : shape.points) if (q.x < x0 - 1e-5f) s.points.push_back (q);
    if (x0 > 0) s.points.push_back ({ x0, shape.at (x0 - 1e-5f), 0 });
    s.points.insert (s.points.end(), cell.begin(), cell.end());
    if (x1 < 1) s.points.push_back ({ x1, shape.at (x1 + 1e-5f), 0 });
    for (auto& q : shape.points) if (q.x > x1 + 1e-5f) s.points.push_back (q);
    // Drawing over the same place again and again must not pile points up.
    std::vector<ShapePoint> clean;
    for (auto& q : s.points) if (clean.empty() || std::fabs (clean.back().x - q.x) > 1e-5f || std::fabs (clean.back().y - q.y) > 1e-5f) clean.push_back (q);
    if (clean.size() < 2) return;
    clean.front().x = 0; clean.back().x = 1;
    s.points = std::move (clean);
    chosen.clear();
    apply (s);
}
bool ShapeEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0)) { for (int i = 0; i < int (shape.points.size()); ++i) chosen.insert (i); repaint(); return true; }
    if (k != juce::KeyPress::deleteKey && k != juce::KeyPress::backspaceKey) return false;
    auto s = shape;
    for (auto i = chosen.rbegin(); i != chosen.rend(); ++i)
        if (*i > 0 && *i + 1 < int (s.points.size()))
        {
            s.points.erase (s.points.begin() + *i);
            if (s.loop == *i) s.loop = -1; else if (s.loop > *i) --s.loop;
        }
    chosen.clear();
    ui.p.beginEdit(); apply (s); ui.p.endEdit();
    return true;
}
void ShapeEditor::showMenu (juce::Component& at)
{
    juce::PopupMenu m, shapes;
    const auto put = [this] (Shape s) { ui.p.beginEdit(); apply (s); ui.p.endEdit(); };
    for (auto& f : factoryShapes()) shapes.addItem (f.first, [put, s = f.second] { put (s); });
    const auto files = shapeFolder().findChildFiles (juce::File::findFiles, false, "*.shape");
    if (! files.isEmpty()) shapes.addSeparator();
    for (auto& f : files) shapes.addItem (f.getFileNameWithoutExtension(), [this, put, f] { Shape s = shape; if (state::textToShape (f.loadFileAsString(), s)) put (s); });
    m.addSubMenu ("Shapes", shapes);
    m.addItem ("Save shape...", [this]
    {
        auto* w = new juce::AlertWindow ("Save shape", "Name of the shape", juce::MessageBoxIconType::NoIcon, &ui.root);
        w->addTextEditor ("name", "My Shape");
        w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([w, s = shape] (int r)
        {
            const auto name = juce::File::createLegalFileName (w->getTextEditorContents ("name").trim());
            if (r == 1 && name.isNotEmpty()) { shapeFolder().createDirectory(); shapeFolder().getChildFile (name + ".shape").replaceWithText (state::shapeToText (s)); }
        }), true);
    });
    m.addSeparator();
    m.addItem ("Copy", [this] { juce::SystemClipboard::copyTextToClipboard (state::shapeToText (shape)); });
    m.addItem ("Paste", [this, put] { Shape s = shape; if (state::textToShape (juce::SystemClipboard::getTextFromClipboard(), s)) put (s); });
    m.addSeparator();
    m.addItem ("Flip horizontally", [this, put]
    {
        auto s = shape;
        std::reverse (s.points.begin(), s.points.end());
        for (size_t i = 0; i < s.points.size(); ++i) { s.points[i].x = 1 - s.points[i].x; s.points[i].curve = i + 1 < s.points.size() ? -s.points[i + 1].curve : 0; }
        s.loop = -1;
        put (s);
    });
    m.addItem ("Flip vertically", [this, put] { auto s = shape; for (auto& p : s.points) p.y = 1 - p.y; put (s); });
    if (canLoop)
    {
        m.addSeparator();
        if (grabbed >= 0 && grabbed + 1 < int (shape.points.size())) m.addItem ("Loop from this point", [this, put, i = grabbed] { auto s = shape; s.loop = i; put (s); });
        m.addItem ("No loop", shape.loop >= 0, false, [this, put] { auto s = shape; s.loop = -1; put (s); });
    }
    ui.showMenu (m, at);
}

// --- Envelope
EnvEditor::EnvEditor (Ui& u, int e) : Live (u), env (e) { setTitle ("Envelope"); }
float EnvEditor::real (int p) const { auto& q = ui.p.parameter (P::env (env, p)); return q.info().toReal (q.getValue()); }

EnvEditor::Layout EnvEditor::layout() const
{
    Layout l { real (P::EnvAttack), real (P::EnvHold), real (P::EnvDecay), real (P::EnvSustain), real (P::EnvRelease), 0, 0 };
    const float total = l.a + l.h + l.d + l.r;
    // Automatic zoom: the next step of a 1-2-5 scale, so that it does not breathe while dragging.
    float span = frozen;
    if (span <= 0 && manual > 0) span = manual;
    if (span <= 0)
        for (float s : { 0.05f, 0.1f, 0.2f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f, 50.0f, 150.0f }) { span = s; if (total * 1.25f < s) break; }
    l.span = span;
    l.hold = span * 0.12f;
    return l;
}
juce::Point<float> EnvEditor::at (float seconds, float level) const
{
    const auto a = getLocalBounds().toFloat().reduced (8, 10);
    return { a.getX() + seconds / layout().span * a.getWidth(), a.getBottom() - level * a.getHeight() };
}
std::vector<std::pair<int, juce::Point<float>>> EnvEditor::handles() const
{
    const auto l = layout();
    const auto mid = [&] (float from, float len, float y0, float y1, int c) { return at (from + len / 2, y0 + (y1 - y0) * Envelope::shape (0.5f, real (c))); };
    const float r0 = l.a + l.h + l.d + l.hold;
    return { { P::EnvAttack, at (l.a, 1) }, { P::EnvHold, at (l.a + l.h, 1) }, { P::EnvDecay, at (l.a + l.h + l.d, l.s) }, { P::EnvRelease, at (r0 + l.r, 0) },
             { P::EnvCurveA, mid (0, l.a, 0, 1, P::EnvCurveA) }, { P::EnvCurveD, mid (l.a + l.h, l.d, 1, l.s, P::EnvCurveD) }, { P::EnvCurveR, mid (r0, l.r, l.s, 0, P::EnvCurveR) } };
}
void EnvEditor::tick()
{
    if (! ui.visible (*this)) return;
    bool changed = false;
    for (int i = 0; i < P::EnvParams; ++i)
        if (const float v = ui.p.parameter (P::env (env, i)).getValue(); v != shown[size_t (i)]) { shown[size_t (i)] = v; changed = true; }
    const float d = ui.p.engine.shownEnvPosition (env);
    if (std::fabs (d - dot) > 0.002f) { dot = d; changed = true; }
    if (changed) repaint();
}
void EnvEditor::paint (juce::Graphics& g)
{
    const auto l = layout();
    const auto c = sourceColour (Source::Env1 + env);
    g.setColour (theme::well);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 3);
    const auto a = getLocalBounds().toFloat().reduced (8, 10);
    g.setFont (theme::value (10));
    for (int i = 0; i <= 5; ++i)
    {
        const float x = a.getX() + a.getWidth() * float (i) / 5, t = l.span * float (i) / 5;
        g.setColour (theme::line.withAlpha (0.7f));
        g.drawVerticalLine (int (x), a.getY(), a.getBottom());
        g.setColour (theme::dim);
        if (i > 0 && i < 5) g.drawText (t < 1 ? juce::String (juce::roundToInt (t * 1000)) + " ms" : juce::String (t, t < 10 ? 1 : 0) + " s", int (x) + 3, getHeight() - 14, 60, 12, juce::Justification::centredLeft);
    }
    const auto curve = [&] (juce::Path& p, float from, float len, float y0, float y1, int which)
    {
        for (int i = 1; i <= 32; ++i) { const float t = float (i) / 32; p.lineTo (at (from + len * t, y0 + (y1 - y0) * (which < 0 ? t : Envelope::shape (t, real (which))))); }
    };
    const float d0 = l.a + l.h, s0 = d0 + l.d, r0 = s0 + l.hold;
    juce::Path p;
    p.startNewSubPath (at (0, 0));
    curve (p, 0, l.a, 0, 1, P::EnvCurveA);
    curve (p, l.a, l.h, 1, 1, -1);
    curve (p, d0, l.d, 1, l.s, P::EnvCurveD);
    curve (p, s0, l.hold, l.s, l.s, -1);
    curve (p, r0, l.r, l.s, 0, P::EnvCurveR);
    {
        const juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (getLocalBounds().reduced (2));
        auto fill = p;
        fill.closeSubPath();
        g.setColour (c.withAlpha (0.14f));
        g.fillPath (fill);
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (1.8f));
        int i = 0;
        for (auto& [param, pos] : handles())
        {
            const bool bend = param >= P::EnvCurveA && param <= P::EnvCurveR;
            const auto r = juce::Rectangle<float> (bend ? 6.0f : 9.0f, bend ? 6.0f : 9.0f).withCentre (pos);
            if (! bend) { g.setColour (theme::background); g.fillEllipse (r); }
            g.setColour (i == hover || i == grabbed ? theme::text : c);
            g.drawEllipse (r, bend ? 1.0f : 1.6f);
            ++i;
        }
        const int stage = int (dot);
        if (stage > Envelope::Idle)
        {
            const float t = dot - float (stage);
            juce::Point<float> q;
            switch (stage)
            {
                case Envelope::Attack: q = at (l.a * t, Envelope::shape (t, real (P::EnvCurveA))); break;
                case Envelope::Hold: q = at (l.a + l.h * t, 1); break;
                case Envelope::Decay: q = at (d0 + l.d * t, 1 + (l.s - 1) * Envelope::shape (t, real (P::EnvCurveD))); break;
                case Envelope::Sustain: q = at (s0 + l.hold / 2, l.s); break;
                default: q = at (r0 + l.r * t, l.s * (1 - Envelope::shape (t, real (P::EnvCurveR)))); break;
            }
            g.setColour (theme::text);
            g.fillEllipse (juce::Rectangle<float> (8, 8).withCentre (q));
        }
    }
}
void EnvEditor::mouseMove (const juce::MouseEvent& e)
{
    int best = -1, i = 0;
    float d = 11;
    // The last one wins when several are at the same place: a hold of zero can still be pulled.
    for (auto& [param, pos] : handles()) { if (const float x = pos.getDistanceFrom (e.position); x < d) { d = x; best = i; } ++i; }
    if (best != hover) { hover = best; repaint(); }
}
void EnvEditor::mouseDown (const juce::MouseEvent& e)
{
    gesture.reset(); grabbed = -1;
    mouseMove (e);
    if (hover < 0) return;
    const int under = P::env (env, handles()[size_t (hover)].first);
    if (e.mods.isPopupMenu()) { parameterMenu (ui, under, *this); return; }
    if (e.mods.isCommandDown()) { ui.p.setParam (under, ui.p.parameter (under).getDefaultValue()); return; }
    grabbed = hover;
    // Attack and hold ends often coincide: dragging right then moves the hold with Alt, else the attack.
    const auto h = handles();
    if (h[size_t (grabbed)].first == P::EnvAttack && e.mods.isAltDown()) grabbed = 1;
    frozen = layout().span;
    startValue = real (h[size_t (grabbed)].first);
    startSustain = real (P::EnvSustain);
    const int which = h[size_t (grabbed)].first;
    gesture = which == P::EnvDecay ? std::make_unique<Gesture> (ui, std::initializer_list<int> { P::env (env, which), P::env (env, P::EnvSustain) })
                                   : std::make_unique<Gesture> (ui, std::initializer_list<int> { P::env (env, which) });
}
void EnvEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (! gesture) return;
    const int which = handles()[size_t (grabbed)].first;
    const auto put = [&] (int p, float v) { auto& q = ui.p.parameter (P::env (env, p)); q.change (q.info().toNorm (v)); };
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
    if (which >= P::EnvCurveA && which <= P::EnvCurveR)
        put (which, juce::jlimit (-1.0f, 1.0f, startValue + float (e.getDistanceFromDragStartY()) * (which == P::EnvCurveA ? -1.0f : 1.0f) * 0.008f * fine));
    else
    {
        put (which, std::max (0.0f, startValue + float (e.getDistanceFromDragStartX()) * layout().span / float (getWidth() - 16) * fine));
        if (which == P::EnvDecay) put (P::EnvSustain, juce::jlimit (0.0f, 1.0f, startSustain - float (e.getDistanceFromDragStartY()) / float (getHeight() - 20) * fine));
    }
}
void EnvEditor::mouseUp (const juce::MouseEvent&) { if (gesture) { grabbed = -1; frozen = 0; gesture.reset(); repaint(); } }
void EnvEditor::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    manual = juce::jlimit (0.01f, 150.0f, layout().span * (w.deltaY > 0 ? 0.8f : 1.25f));
    repaint();
}
}
