#include "ui/Sequence.h"
#include "state/ClipFile.h"
#include "state/ModuleFile.h"
#include "state/Factory.h"

namespace luma
{
using namespace P;
using juce::Justification;

static juce::String nameOf (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
static juce::String keyName (int k) { return juce::MidiMessage::getMidiNoteName (k, true, true, 3); }

// The banks: twelve slots at once.
static void bankMenu (Ui& ui, bool clips, juce::Component& at)
{
    juce::PopupMenu m;
    m.addSectionHeader (clips ? "The twelve clips" : "The twelve arpeggios");
    m.addItem ("Empty them", [&ui, clips] { state::clearBank (ui.p, clips); });
    if (! clips)
    {
        juce::PopupMenu patterns;
        for (auto& x : factory::patterns())
            patterns.addItem (nameOf (x->name), [&ui, x]
            {
                const int slot = juce::roundToInt (ui.p.parameter (ArpSlot).getValue() * (numArps - 1));
                ui.p.beginEdit();
                ui.p.edit ([&] (Patch& p) { p.score.patterns[size_t (slot)] = x; });
                ui.p.setParam (arp (slot, ArpShape), 1);
                ui.p.endEdit();
            });
        m.addSubMenu ("A pattern for this slot", patterns);
    }
    m.addSeparator();
    addPresets (ui, m, state::bankFolder (clips), at, [&ui, clips, c = juce::Component::SafePointer<juce::Component> (&at)] (juce::File f)
    {
        juce::StringArray missing;
        if (const auto r = state::loadBank (f, ui.p, clips, missing); r.failed() && c) tell (ui, r.getErrorMessage(), *c);
    }, [&ui, clips] (juce::File f) { return state::saveBank (f, ui.p.sound(), clips); });
    m.addSeparator();
    addLock (ui, m, clips ? module::Clips : module::Arpeggiator);
    ui.showMenu (m, at);
}

// --- Steps ------------------------------------------------------------------------------------------
static constexpr int stepLabels = 58;
StepEditor::StepEditor (Ui& u, int s) : Live (u), slot (s), pattern (u.patch().score.patterns[size_t (s)])
{
    setWantsKeyboardFocus (true);
    setTitle ("Steps of the pattern");
    setTooltip ("Click a note of the chord for each step, click it again for a rest; drag in the lanes below. Arrows: move and change, T: tie, A: the whole chord, Delete: rest");
}
juce::Rectangle<int> StepEditor::area (int r) const
{
    const int h = getHeight(), lanes = 6 * laneRow + tieRow, top = h - lanes;
    if (r == Note) return { stepLabels, 0, getWidth() - stepLabels, top - 4 };
    if (r == Tie) return { stepLabels, h - tieRow, getWidth() - stepLabels, tieRow - 2 };
    return { stepLabels, top + (r - Octave) * laneRow, getWidth() - stepLabels, laneRow - 2 };
}
static constexpr int noteRows = 9; // the chord, then its notes from the eighth to the first
void StepEditor::paint (juce::Graphics& g)
{
    static const char* const names[] = { "Note", "Octave", "Velocity", "Length", "Chance", "Slide", "Express.", "Tie" };
    const int n = size();
    const float w = float (getWidth() - stepLabels) / float (n);
    g.setFont (theme::label (10.5f));
    for (int r = 0; r < rows; ++r)
    {
        const auto a = area (r);
        g.setColour (theme::well); g.fillRect (a);
        g.setColour (theme::dim);
        if (r != Note) g.drawText (names[r], 0, a.getY(), stepLabels - 6, a.getHeight(), Justification::centredRight);
    }
    const auto notes = area (Note).toFloat();
    const float h = notes.getHeight() / noteRows;
    for (int k = 0; k < noteRows; ++k)
    {
        g.setColour (theme::dim); g.drawText (k == 0 ? juce::String ("Chord") : juce::String (noteRows - k), 0, int (float (k) * h), stepLabels - 6, int (h), Justification::centredRight);
        g.setColour (theme::line.withAlpha (0.6f)); g.fillRect (notes.getX(), float (k) * h, notes.getWidth(), 1.0f);
    }
    for (int i = 0; i < n; ++i)
    {
        const auto& s = pattern->steps[size_t (i)];
        const float x = float (stepLabels) + float (i) * w;
        if (i == playing) { g.setColour (theme::action.withAlpha (0.16f)); g.fillRect (x, 0.0f, w, float (getHeight())); }
        if (i % 4 == 0) { g.setColour (theme::line); g.fillRect (x, 0.0f, 1.0f, float (getHeight())); }
        if (hasKeyboardFocus (false) && i == chosen) { g.setColour (theme::text.withAlpha (0.7f)); g.drawRect (juce::Rectangle<float> (x, 0, w, float (getHeight())), 1.0f); }
        g.setColour (theme::wave.withMultipliedAlpha (0.35f + 0.65f * s.velocity * s.chance));
        if (s.note >= 0)
        {
            const int k = s.note == 0 ? 0 : noteRows - std::min (8, s.note);
            g.fillRoundedRectangle (x + 2, float (k) * h + 1.5f, std::max (3.0f, (w - 4) * s.length), h - 3, 2);
            if (s.note > 8) { g.setColour (theme::well); g.drawText (juce::String (s.note), juce::Rectangle<float> (x, float (k) * h, w, h), Justification::centred); }
        }
        const auto bar = [&] (int r, float value, bool middle)
        {
            const auto a = area (r).toFloat();
            g.setColour (theme::wave.withAlpha (s.note < 0 ? 0.25f : 0.8f));
            if (middle) { const float y = a.getCentreY(), t = value * a.getHeight() * 0.5f; g.fillRect (x + 2, t >= 0 ? y - t : y, w - 4, std::max (1.0f, std::fabs (t))); }
            else g.fillRect (x + 2, a.getBottom() - std::max (1.0f, value * a.getHeight()), w - 4, std::max (1.0f, value * a.getHeight()));
        };
        bar (Octave, float (s.octave) / 4, true); bar (Velocity, s.velocity, false); bar (Length, s.length, false); bar (Chance, s.chance, false); bar (Slide, s.slide, false); bar (Expression, s.expression, false);
        if (s.tie) { const auto a = area (Tie).toFloat(); g.setColour (theme::action); g.fillRoundedRectangle (x + 2, a.getY() + 4, w - 4, a.getHeight() - 8, 3); }
    }
}
void StepEditor::change (int step, const std::function<void (ArpStep&)>& f)
{
    auto next = *pattern;
    f (next.steps[size_t (step)]);
    next.tidy();
    if (next == *pattern) return;
    pattern = std::make_shared<const ArpPattern> (std::move (next));
    ui.p.edit ([&] (Patch& p) { p.score.patterns[size_t (slot)] = pattern; });
    repaint();
}
void StepEditor::put (juce::Point<int> at)
{
    const int step = juce::jlimit (0, size() - 1, (at.x - stepLabels) * size() / std::max (1, getWidth() - stepLabels));
    chosen = step;
    const auto a = area (row);
    const float up = juce::jlimit (0.0f, 1.0f, 1 - float (at.y - a.getY()) / float (a.getHeight()));
    change (step, [&] (ArpStep& s)
    {
        switch (row)
        {
            case Note: s.note = note; break;
            case Octave: s.octave = juce::roundToInt (up * 8 - 4); break;
            case Velocity: s.velocity = up; break;
            case Length: s.length = up; break;
            case Chance: s.chance = up; break;
            case Slide: s.slide = up < 0.05f ? 0 : up; break;
            case Expression: s.expression = up < 0.05f ? 0 : up; break;
            default: s.tie = tie; break;
        }
    });
    repaint();
}
void StepEditor::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { moduleMenu (ui, module::Arp1 + slot, *this); return; }
    row = -1;
    if (e.x < stepLabels) return;
    for (int r = 0; r < rows; ++r) if (area (r).contains (e.getPosition())) row = r;
    if (row < 0) return;
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> {});
    const auto& s = pattern->steps[size_t (juce::jlimit (0, size() - 1, (e.x - stepLabels) * size() / std::max (1, getWidth() - stepLabels)))];
    if (row == Note)
    {
        const int k = juce::jlimit (0, noteRows - 1, e.y * noteRows / std::max (1, area (Note).getHeight()));
        note = k == 0 ? 0 : noteRows - k;
        if (s.note == note) note = ArpStep::Rest;
    }
    tie = ! s.tie;
    put (e.getPosition());
}
void StepEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (! gesture) return;
    if (row == Note && note != ArpStep::Rest) { const int k = juce::jlimit (0, noteRows - 1, e.y * noteRows / std::max (1, area (Note).getHeight())); note = k == 0 ? 0 : noteRows - k; }
    put (e.getPosition());
}
void StepEditor::mouseUp (const juce::MouseEvent&) { gesture.reset(); row = -1; }
bool StepEditor::keyPressed (const juce::KeyPress& k)
{
    const int typed = k.getKeyCode(), code = typed >= 'a' && typed <= 'z' ? typed - 32 : typed; // letters come as they are typed on Linux
    if (k.getModifiers().isCommandDown() || k.getModifiers().isAltDown()) return false;
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) { chosen = (chosen + (code == juce::KeyPress::leftKey ? size() - 1 : 1)) % size(); repaint(); return true; }
    const bool shift = k.getModifiers().isShiftDown();
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) { const int d = code == juce::KeyPress::upKey ? 1 : -1; change (chosen, [&] (ArpStep& s) { if (shift) s.octave += d; else s.note += d; }); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { change (chosen, [] (ArpStep& s) { s.note = ArpStep::Rest; }); return true; }
    if (code == 'T') { change (chosen, [] (ArpStep& s) { s.tie = ! s.tie; }); return true; }
    if (code == 'A') { change (chosen, [] (ArpStep& s) { s.note = ArpStep::All; }); return true; }
    return false;
}
void StepEditor::resize (int n)
{
    auto next = *pattern;
    const size_t was = next.steps.size();
    next.steps.resize (size_t (juce::jlimit (1, kMaxArpSteps, n)));
    for (size_t i = was; i < next.steps.size(); ++i) next.steps[i] = next.steps[i - was]; // what is added repeats what is there
    chosen = std::min (chosen, int (next.steps.size()) - 1);
    pattern = std::make_shared<const ArpPattern> (std::move (next));
    ui.p.edit ([&] (Patch& p) { p.score.patterns[size_t (slot)] = pattern; });
    repaint();
}
void StepEditor::tick()
{
    if (! ui.visible (*this)) return;
    if (const auto& p = ui.patch().score.patterns[size_t (slot)]; p != pattern) { pattern = p; chosen = std::min (chosen, size() - 1); repaint(); }
    const int now = ui.p.engine.player().shownArp() == slot ? ui.p.engine.player().shownStep() : -1;
    if (now != playing) { playing = now; repaint(); }
}

// --- The arpeggiator ---------------------------------------------------------------------------------
struct ArpPage::Settings final : juce::Component, Live
{
    Settings (Ui& u, int s) : Live (u), slot (s), shape (u, arp (s, ArpShape), "Shape", "the order of the notes"), division (u, arp (s, ArpDivision), "Rate"), rangeShape (u, arp (s, ArpRangeShape), "The turns go"),
        restart (u, arp (s, ArpRestart), "Restart", "Song: the steps are those of the song, whenever the keys are pressed"), every (u, arp (s, ArpEvery), "And every", "the turn begins again after this long"),
        sync (u, arp (s, ArpSync), "BPM", "in time with the song"), triplet (u, arp (s, ArpTriplet), "Trip"), dotted (u, arp (s, ArpDotted), "Dot"),
        rate (u, arp (s, ArpRate), "Rate"), draw ("Draw a pattern", [this] { ui.p.setParam (arp (slot, ArpShape), 1); }, "The steps below play instead of a ready-made shape"),
        less ("-", [this] { steps.resize (steps.size() - 1); }, "One step less"), more ("+", [this] { steps.resize (steps.size() + 1); }, "One step more"), twice ("x 2", [this] { steps.resize (steps.size() * 2); }, "Twice as many steps"), menu (u, module::Arp1 + s), steps (u, s)
    {
        for (juce::Component* c : { (juce::Component*) &shape, (juce::Component*) &division, (juce::Component*) &rangeShape, (juce::Component*) &restart, (juce::Component*) &every, (juce::Component*) &sync, (juce::Component*) &triplet, (juce::Component*) &dotted, (juce::Component*) &rate,
                                    (juce::Component*) &draw, (juce::Component*) &less, (juce::Component*) &more, (juce::Component*) &twice, (juce::Component*) &menu, (juce::Component*) &steps }) addAndMakeVisible (c);
        const auto add = [&] (int p, const char* c, const char* h) { addAndMakeVisible (knobs.add (new Floater (u, arp (s, p), c, h))); };
        add (ArpGate, "Gate", "length of the notes, of a step"); add (ArpChance, "Chance", "that a note is played"); add (ArpOffset, "Offset", "how far in the turn it begins"); add (ArpRepeats, "Repeats", "turns before it stops, 0: never");
        add (ArpShift, "Shift", "each turn is moved by this much"); add (ArpRange, "Range", "how many turns before coming back");
        add (ArpVelTime, "Time", "the velocity goes to the target in this long, 0: it stays as played"); add (ArpVelTarget, "Target", "velocity reached in the end");
        tick();
    }
    void tick() override
    {
        const bool s = ui.p.parameter (arp (slot, ArpSync)).getValue() > 0.5f, d = ui.p.parameter (arp (slot, ArpShape)).getValue() > 0.999f;
        rate.setVisible (! s); division.setVisible (s); triplet.setEnabled (s); dotted.setEnabled (s);
        draw.setVisible (! d); steps.setAlpha (d ? 1.0f : theme::faded);
        if (const int n = steps.size(); n != count) { count = n; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        static const char* const titles[] = { "Pattern", "Playing", "Transposition", "Restart", "Velocity" };
        for (int i = 0; i < 5; ++i) drawPanel (g, boxes[i], titles[i]);
        drawPanel (g, below, "Steps");
        g.setColour (theme::text); g.setFont (theme::value (12));
        g.drawText (juce::String (count), below.getX() + 86, below.getY() + 6, 28, 20, Justification::centred);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (122); r.removeFromTop (6);
        const int widths[] = { 346, 272, 280, 170 };
        for (int i = 0; i < 4; ++i) { boxes[i] = top.removeFromLeft (widths[i]); top.removeFromLeft (6); }
        boxes[4] = top; below = r;
        menu.setBounds (boxes[0].getRight() - 28, boxes[0].getY() + 4, 22, 20);
        auto a = boxes[0].withTrimmedTop (28).reduced (10, 4);
        auto left = a.removeFromLeft (140); shape.setBounds (left.removeFromTop (36));
        auto right = a.withTrimmedLeft (8);
        auto line = right.removeFromTop (44); division.setBounds (line.withHeight (36)); rate.setBounds (line.withSizeKeepingCentre (60, 48).withX (line.getX()));
        for (auto* c : { &sync, &triplet, &dotted }) { c->setBounds (right.removeFromLeft (50).withHeight (22)); right.removeFromLeft (4); }
        const auto row = [&] (juce::Rectangle<int> b, int first, int n, int w) { b = b.withTrimmedTop (28).withTrimmedBottom (8).reduced (8, 0); for (int i = 0; i < n; ++i) knobs[first + i]->setBounds (b.removeFromLeft (w)); return b; };
        row (boxes[1], 0, 4, 64);
        rangeShape.setBounds (row (boxes[2], 4, 2, 62).reduced (4, 0).withHeight (36).translated (0, 8));
        auto b = boxes[3].withTrimmedTop (28).reduced (10, 4); restart.setBounds (b.removeFromTop (36)); every.setBounds (b.removeFromTop (36).translated (0, 3));
        row (boxes[4], 6, 2, 62);
        auto head = below.withTrimmedTop (4).withHeight (24).withTrimmedLeft (60).reduced (0, 2);
        less.setBounds (head.removeFromLeft (24)); head.removeFromLeft (32); more.setBounds (head.removeFromLeft (24)); head.removeFromLeft (6); twice.setBounds (head.removeFromLeft (40));
        head.removeFromLeft (20); draw.setBounds (head.removeFromLeft (150));
        steps.setBounds (below.withTrimmedTop (32).reduced (8, 4));
    }
    int slot, count = 0;
    juce::Rectangle<int> boxes[5], below;
    Choice shape, division, rangeShape, restart, every;
    Switch sync, triplet, dotted;
    Floater rate;
    Push draw, less, more, twice;
    ModuleButton menu;
    StepEditor steps;
    juce::OwnedArray<Floater> knobs;
};

ArpPage::ArpPage (Ui& u) : Live (u), on (u, ArpOn, "On", "the keys held are played one after the other"), latch (u, ArpLatch, "Latch", "goes on once the keys are released, until others are pressed"),
    restarts (u, ArpLaunchRestart, "Restarts", "another slot begins its turn again"), octave (u, ArpOctave, "Slots played by", "the twelve keys of this octave choose the slot"), launch (u, ArpLaunch, "Changes wait for", "a slot chosen while playing comes in on this grid"),
    bank ("Bank", [this] { bankMenu (ui, false, bank); }, "Save, load or empty the twelve arpeggios")
{
    for (int i = 0; i < numArps; ++i)
    {
        addAndMakeVisible (slots.add (new Push (juce::String (i + 1), [this, i] { ui.p.setParam (ArpSlot, float (i) / (numArps - 1)); }, "Arpeggio " + juce::String (i + 1))));
        slots.getLast()->colour = theme::wave;
    }
    on.asPill();
    for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &latch, (juce::Component*) &restarts, (juce::Component*) &octave, (juce::Component*) &launch, (juce::Component*) &bank }) addAndMakeVisible (c);
    tick();
}
ArpPage::~ArpPage() = default;
void ArpPage::tick()
{
    const int s = juce::roundToInt (ui.p.parameter (ArpSlot).getValue() * (numArps - 1)), now = ui.p.engine.player().shownArp();
    if (s == slot && now == playing) return;
    if (s != slot) { slot = s; settings = std::make_unique<Settings> (ui, s); addAndMakeVisible (*settings); resized(); }
    playing = now;
    for (int i = 0; i < numArps; ++i) { slots[i]->selected = i == slot; slots[i]->repaint(); }
    repaint();
}
void ArpPage::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().withHeight (44));
    if (juce::isPositiveAndBelow (playing, slots.size())) { g.setColour (theme::action); g.fillRect (slots[playing]->getBounds().withY (39).withHeight (2)); } // the one that is heard
}
void ArpPage::resized()
{
    auto r = getLocalBounds();
    auto h = r.removeFromTop (44).reduced (8, 4); r.removeFromTop (8);
    on.setBounds (h.removeFromLeft (52).withSizeKeepingCentre (52, 24)); h.removeFromLeft (6);
    latch.setBounds (h.removeFromLeft (58).withSizeKeepingCentre (58, 24)); h.removeFromLeft (14);
    for (auto* s : slots) { s->setBounds (h.removeFromLeft (38).withSizeKeepingCentre (36, 26)); h.removeFromLeft (2); }
    h.removeFromLeft (14);
    octave.setBounds (h.removeFromLeft (130)); h.removeFromLeft (8); launch.setBounds (h.removeFromLeft (130)); h.removeFromLeft (8);
    restarts.setBounds (h.removeFromLeft (78).withSizeKeepingCentre (78, 24));
    bank.setBounds (h.removeFromRight (60).withSizeKeepingCentre (60, 24));
    if (settings) settings->setBounds (r);
}

// --- Notes -------------------------------------------------------------------------------------------
static constexpr int keysWidth = 44, rulerHeight = 18, laneHeight = 64;
static std::vector<ClipNote>& copied() { static std::vector<ClipNote> c; return c; } // between clips and instances. Message thread only.

PianoRoll::PianoRoll (Ui& u, int s) : Live (u), slot (s), now (u.patch().score.clips[size_t (s)])
{
    setWantsKeyboardFocus (true);
    setTitle ("Notes of the clip");
    setTooltip ("Double-click to add or remove a note. Drag to move, by the edge to lengthen, in the empty part to select. Shift: off the grid. Ctrl+C, X, V, D, A, Q; arrows to move, Space to listen");
    chosen.assign (now->notes.size(), 0);
}
juce::Rectangle<int> PianoRoll::notesArea() const { return getLocalBounds().withTrimmedLeft (keysWidth).withTrimmedTop (rulerHeight).withTrimmedBottom (laneHeight + 4); }
juce::Rectangle<int> PianoRoll::laneArea() const { return getLocalBounds().withTrimmedLeft (keysWidth).removeFromBottom (laneHeight); }
juce::Rectangle<int> PianoRoll::rulerArea() const { return getLocalBounds().withTrimmedLeft (keysWidth).withHeight (rulerHeight); }
void PianoRoll::resized() { fit(); }
void PianoRoll::fit()
{
    const float w = float (std::max (100, notesArea().getWidth()));
    left = 0; zoom = juce::jlimit (4.0f, 400.0f, (w - 12) / std::max (1.0f, now->length));
    int low = 127, high = 0;
    for (auto& n : now->notes) { low = std::min (low, n.key); high = std::max (high, n.key); }
    const int rows = std::max (1, int (float (notesArea().getHeight()) / rowHeight));
    top = low > high ? 60 + rows / 2 : (low + high + rows) / 2;
    if (high - low >= rows) // they do not all fit: where most of them are
    {
        int most = -1;
        for (int t = low + rows - 1; t <= high; ++t)
            if (const int n = int (std::count_if (now->notes.begin(), now->notes.end(), [&] (auto& x) { return x.key <= t && x.key > t - rows; })); n > most) { most = n; top = t; }
    }
    clampView();
    repaint();
}
void PianoRoll::clampView()
{
    const int rows = std::max (1, int (float (notesArea().getHeight()) / rowHeight));
    top = juce::jlimit (std::min (127, rows - 1), 127, top);
    const float seen = float (notesArea().getWidth()) / zoom;
    left = juce::jlimit (0.0f, std::max (0.0f, std::max (now->length, seen) * 1.25f - seen), left);
}
juce::Rectangle<float> PianoRoll::boxOf (const ClipNote& n) const { return { xOf (n.start), yOf (n.key), std::max (3.0f, n.length * zoom), rowHeight }; }
int PianoRoll::noteAt (juce::Point<float> p, bool& edge) const
{
    for (int i = int (now->notes.size()); --i >= 0;)
        if (const auto b = boxOf (now->notes[size_t (i)]); b.contains (p)) { edge = p.x > b.getRight() - std::min (6.0f, b.getWidth() * 0.35f); return i; }
    return -1;
}
int PianoRoll::selected() const { return int (std::count (chosen.begin(), chosen.end(), char (1))); }
const Lane* PianoRoll::laneOf (const Clip& c) const { for (auto& l : c.lanes) if (l.target == lane) return &l; return nullptr; }
juce::String PianoRoll::laneName (int t) const { return t == VelocityLane ? juce::String ("Velocity") : t < 0 ? "Expression " + juce::String (-t) : ui.p.parameter (t).getName (60); }
void PianoRoll::showLane (int t) { lane = t; point = -1; if (laneChanged) laneChanged(); repaint(); }

void PianoRoll::edit (const std::function<void (Clip&)>& f, bool keepsChoice)
{
    auto c = *now;
    // The choice goes with the notes, which may be sorted again.
    for (size_t i = 0; i < c.notes.size() && ! keepsChoice; ++i) if (i < chosen.size() && chosen[i]) c.notes[i].velocity += 2;
    f (c);
    std::vector<ClipNote> marked;
    if (! keepsChoice) for (auto& n : c.notes) if (n.velocity > 1.5f) { n.velocity -= 2; auto m = c; m.notes = { n }; m.tidy(); marked.push_back (m.notes[0]); }
    c.tidy();
    if (! keepsChoice)
    {
        chosen.assign (c.notes.size(), 0);
        for (auto& m : marked) for (size_t i = 0; i < c.notes.size(); ++i) if (! chosen[i] && c.notes[i] == m) { chosen[i] = 1; break; }
    }
    if (const auto& there = ui.patch().score.clips[size_t (slot)]; c == *there) { now = there; repaint(); return; } // what the sound has, not what is shown: a note may be back where it was
    now = std::make_shared<const Clip> (std::move (c));
    ui.p.edit ([&] (Patch& p) { p.score.clips[size_t (slot)] = now; });
    repaint();
}

void PianoRoll::paint (juce::Graphics& g)
{
    const auto a = notesArea(), low = laneArea(), ruler = rulerArea();
    const auto& c = *now;
    g.setColour (theme::well); g.fillRect (a); g.fillRect (low); g.fillRect (ruler);
    const auto real = [this] (int p) { return juce::roundToInt (registry()[size_t (p)].toReal (ui.p.parameter (p).getValue())); };
    const int root = real (ScaleRoot); const auto scale = scales()[size_t (real (ScaleKind))].notes;
    {
        const juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (a.withLeft (0));
        g.setFont (theme::label (9));
        for (int k = top; k >= 0 && yOf (k) < float (a.getBottom()); --k)
        {
            static constexpr bool black[] = { false, true, false, true, false, false, true, false, true, false, true, false };
            const float y = yOf (k);
            const bool in = scale == 0xFFF ? ! black[k % 12] : inScale (k, root, scale);
            if (in) { g.setColour (theme::panel.withAlpha (0.55f)); g.fillRect (float (a.getX()), y, float (a.getWidth()), rowHeight - 1); }
            g.setColour (black[k % 12] ? theme::well : juce::Colour (0xffd4d5dc)); g.fillRect (0.0f, y, float (keysWidth - 3), rowHeight - 1);
            if (k % 12 == 0) { g.setColour (theme::background); g.drawText (keyName (k), 2, int (y), keysWidth - 8, int (rowHeight), Justification::centredRight); }
        }
    }
    g.setColour (theme::dim); g.setFont (theme::label (9)); // the lane says its name beside it, under the keys
    g.drawFittedText (laneName (lane), low.withLeft (0).withWidth (keysWidth - 4).reduced (0, 4), Justification::topLeft, 3);
    const juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (getLocalBounds().withTrimmedLeft (keysWidth));
    // The lines of the grid that can be told from each other.
    double unit = grid > 0 ? double (grid) : 0.25;
    while (unit * double (zoom) < 7) unit *= 2;
    g.setFont (theme::value (9.5f));
    for (int64_t i = int64_t (double (left) / unit); double (i) * unit < double (beatAt (float (getWidth()))); ++i)
    {
        const double b = double (i) * unit;
        const float x = xOf (float (b));
        const bool bar = std::fabs (std::remainder (b, 4.0)) < 1e-6, beat = std::fabs (std::remainder (b, 1.0)) < 1e-6;
        g.setColour (theme::line.withAlpha (bar ? 1.0f : beat ? 0.6f : 0.28f)); g.fillRect (x, float (rulerHeight), 1.0f, float (getHeight() - rulerHeight));
        if (bar) { g.setColour (theme::dim); g.drawText (juce::String (int (std::lround (b / 4)) + 1), int (x) + (std::fabs (b - double (c.start)) < 1e-6 ? 11 : 4), 0, 40, rulerHeight, Justification::centredLeft); }
    }
    // Outside of the loop, then its marks.
    g.setColour (theme::background.withAlpha (0.5f));
    if (const float x = xOf (c.loopStart); x > float (keysWidth)) g.fillRect (float (keysWidth), float (rulerHeight), x - keysWidth, float (getHeight()));
    g.fillRect (xOf (c.loopEnd), float (rulerHeight), float (getWidth()), float (getHeight()));
    g.setColour (theme::wave.withAlpha (0.5f)); g.fillRect (xOf (c.loopStart), float (rulerHeight - 5), (c.loopEnd - c.loopStart) * zoom, 4.0f);
    for (float x : { xOf (c.loopStart), xOf (c.loopEnd) }) { g.setColour (theme::wave); g.fillRect (x - 1, 4.0f, 2.0f, float (rulerHeight - 4)); }
    g.setColour (theme::dim); g.fillRect (xOf (c.length) - 1, 0.0f, 2.0f, float (rulerHeight));
    { juce::Path p; const float x = xOf (c.start); p.addTriangle (x, 2, x + 8, 6.5f, x, 11); g.setColour (theme::action); g.fillPath (p); }
    {
        const juce::Graphics::ScopedSaveState s2 (g);
        g.reduceClipRegion (a);
        const auto draw = [&] (const ClipNote& n, bool in, juce::Colour colour)
        {
            const auto b = boxOf (n).reduced (0.5f, 0.5f);
            if (b.getRight() < float (a.getX()) || b.getX() > float (a.getRight())) return;
            g.setColour (colour.withMultipliedAlpha (0.35f + 0.65f * n.velocity)); g.fillRoundedRectangle (b, 1.5f);
            if (in) { g.setColour (theme::text); g.drawRoundedRectangle (b, 1.5f, 1.2f); }
        };
        for (size_t i = 0; i < c.notes.size(); ++i) draw (c.notes[i], chosen[i] != 0, chosen[i] ? theme::action : theme::wave);
        for (auto& n : recorded) draw (n, false, theme::hot);
        if (doing == Choosing) { g.setColour (theme::action.withAlpha (0.15f)); g.fillRect (box); g.setColour (theme::action); g.drawRect (box, 1); }
    }
    // The lane, apart from the notes.
    g.setColour (theme::panel); g.fillRect (low.withHeight (2).translated (0, -1));
    const auto l = low.toFloat().reduced (0, 3);
    if (lane == VelocityLane)
        for (size_t i = 0; i < c.notes.size(); ++i)
        {
            const float x = xOf (c.notes[i].start), y = l.getBottom() - c.notes[i].velocity * l.getHeight();
            g.setColour (chosen[i] ? theme::action : theme::wave); g.fillRect (x, y, 2.0f, l.getBottom() - y); g.fillEllipse (x - 2, y - 3, 6, 6);
        }
    else if (const auto* q = laneOf (c); q && ! q->points.empty())
    {
        juce::Path p;
        const auto yOfValue = [&] (float v) { return l.getBottom() - v * l.getHeight(); };
        p.startNewSubPath (float (keysWidth), yOfValue (q->points.front().value));
        for (size_t i = 0; i < q->points.size(); ++i)
        {
            const auto& x = q->points[i];
            p.lineTo (xOf (x.time), i > 0 && q->points[i - 1].step ? yOfValue (q->points[i - 1].value) : yOfValue (x.value));
            p.lineTo (xOf (x.time), yOfValue (x.value));
        }
        p.lineTo (float (getWidth()), yOfValue (q->points.back().value));
        g.setColour (theme::wave); g.strokePath (p, juce::PathStrokeType (1.5f));
        for (size_t i = 0; i < q->points.size(); ++i) { g.setColour (int (i) == point ? theme::action : theme::text); g.fillEllipse (xOf (q->points[i].time) - 3, yOfValue (q->points[i].value) - 3, 6, 6); }
    }
    else { g.setColour (theme::dim); g.setFont (theme::label (11)); g.drawText ("Click to draw " + laneName (lane), low, Justification::centred); }
    if (playhead >= 0) { g.setColour (theme::action); g.fillRect (xOf (playhead), 0.0f, 1.5f, float (getHeight())); }
    if (hasKeyboardFocus (false)) { g.setColour (theme::text.withAlpha (0.5f)); g.drawRect (getLocalBounds().withTrimmedLeft (keysWidth), 1); }
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    bool edge = false;
    const int i = notesArea().contains (e.getPosition()) ? noteAt (e.position, edge) : -1;
    setMouseCursor (rulerArea().contains (e.getPosition()) || (i >= 0 && edge) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}
void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    doing = Nothing; from = e.position; before = *now; chosenBefore = chosen;
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        const bool any = selected() > 0;
        m.addItem ("Cut", any, false, [this] { cut (false); }); m.addItem ("Copy", any, false, [this] { cut (true); }); m.addItem ("Paste", ! copied().empty(), false, [this] { paste(); });
        m.addItem ("Duplicate", any, false, [this] { duplicate(); }); m.addItem ("Delete", any, false, [this] { remove(); });
        m.addSeparator();
        m.addItem ("Select all", [this] { selectAll(); }); m.addItem ("Put on the grid", grid > 0, false, [this] { quantise(); }); m.addItem ("Show everything", [this] { fit(); });
        if (lane != VelocityLane) { m.addSeparator(); m.addItem ("Remove the lane of " + laneName (lane), laneOf (*now) != nullptr, false, [this] { edit ([this] (Clip& c) { std::erase_if (c.lanes, [this] (auto& l) { return l.target == lane; }); }); }); }
        ui.showMenu (m, *this);
        return;
    }
    if (e.x < keysWidth) return;
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> {});
    if (rulerArea().contains (e.getPosition()))
    {
        const float x[] = { xOf (now->start), xOf (now->loopStart), xOf (now->loopEnd), xOf (now->length) };
        handle = -1; float best = 9;
        for (int i = 0; i < 4; ++i) if (const float d = std::fabs (e.position.x - x[i]); d < best) { best = d; handle = i; }
        if (e.mods.isShiftDown() && std::fabs (e.position.x - x[2]) < 9) handle = 2;
        if (handle >= 0) doing = Marking;
        return;
    }
    if (laneArea().contains (e.getPosition())) { doing = Drawing; point = -1; drawLane (e); return; }
    bool edge = false;
    held = notesArea().contains (e.getPosition()) ? noteAt (e.position, edge) : -1;
    if (held >= 0)
    {
        if (! chosen[size_t (held)]) { if (! e.mods.isCommandDown()) std::fill (chosen.begin(), chosen.end(), char (0)); chosen[size_t (held)] = 1; }
        else if (e.mods.isCommandDown()) { chosen[size_t (held)] = 0; repaint(); return; }
        chosenBefore = chosen;
        doing = edge ? Stretching : Moving;
        if (doing == Moving && e.mods.isAltDown()) // a copy stays where it was
        {
            edit ([this] (Clip& c) { const size_t n = c.notes.size(); for (size_t i = 0; i < n; ++i) if (c.notes[i].velocity > 1.5f) { auto x = c.notes[i]; x.velocity -= 2; c.notes.push_back (x); } });
            before = *now; chosenBefore = chosen;
        }
    }
    else { doing = Choosing; box = { e.position.x, e.position.y, 0, 0 }; if (! e.mods.isCommandDown() && ! e.mods.isShiftDown()) std::fill (chosen.begin(), chosen.end(), char (0)); chosenBefore = chosen; }
    repaint();
}
void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    const float moved = (e.position.x - from.x) / zoom;
    const bool free = e.mods.isShiftDown();
    if (doing == Choosing)
    {
        box = juce::Rectangle<float> (from, e.position);
        for (size_t i = 0; i < now->notes.size(); ++i) chosen[i] = char (chosenBefore[i] || boxOf (now->notes[i]).intersects (box));
        repaint();
    }
    else if (doing == Marking)
        edit ([&] (Clip& c)
        {
            const float x = snap (beatAt (e.position.x), free);
            switch (handle)
            {
                case 0: c.start = x; break;
                case 1: c.loopStart = x; break;
                case 2: c.loopEnd = std::max (kMinClipLoop, x); c.length = std::max (c.length, c.loopEnd); break;
                default: { const bool same = c.loopEnd == c.length; c.length = std::max (kMinClipLoop, x); if (same) c.loopEnd = c.length; break; }
            }
        });
    else if (doing == Drawing) drawLane (e);
    else if ((doing == Moving || doing == Stretching) && juce::isPositiveAndBelow (held, int (before.notes.size())))
    {
        if (e.getDistanceFromDragStart() < 3 && *now == before) return;
        const auto& one = before.notes[size_t (held)];
        const float shift = doing == Moving ? snap (one.start + moved, free) - one.start : std::max (grid > 0 && ! free ? grid : 1.0f / 64, snap (one.start + one.length + moved, free) - one.start) - one.length;
        const int up = doing == Moving ? keyAt (e.position.y) - keyAt (from.y) : 0;
        // From where everything was: a note that went out of bounds comes back as it was.
        now = std::make_shared<const Clip> ([&] { auto c = *now; c.notes = before.notes; return c; }());
        chosen = chosenBefore;
        edit ([&] (Clip& c)
        {
            for (auto& n : c.notes)
                if (n.velocity > 1.5f)
                {
                    if (doing == Moving) { n.start = std::max (0.0f, n.start + shift); n.key = juce::jlimit (0, 127, n.key + up); }
                    else n.length = std::max (1.0f / 64, n.length + shift);
                }
        });
    }
}
void PianoRoll::mouseUp (const juce::MouseEvent&) { gesture.reset(); doing = Nothing; repaint(); }
void PianoRoll::drawLane (const juce::MouseEvent& e)
{
    const auto l = laneArea().toFloat().reduced (0, 3);
    const float v = juce::jlimit (0.0f, 1.0f, (l.getBottom() - e.position.y) / l.getHeight()), t = snap (beatAt (e.position.x), e.mods.isShiftDown());
    if (lane == VelocityLane)
    {
        const bool some = selected() > 0;
        edit ([&] (Clip& c) { for (auto& n : c.notes) { const bool in = n.velocity > 1.5f; if ((in || ! some) && std::fabs (xOf (n.start) - e.position.x) < 6) n.velocity = std::max (1.0f / 127, v) + (in ? 2.0f : 0.0f); } });
        return;
    }
    const auto nearby = [&] (const Lane& q) { for (size_t i = 0; i < q.points.size(); ++i) if (std::fabs (xOf (q.points[i].time) - e.position.x) < 6) return int (i); return -1; };
    if (point < 0) if (const auto* q = laneOf (*now)) point = nearby (*q);
    if (e.mods.isAltDown() && point >= 0) { const int which = point; edit ([&] (Clip& c) { for (auto& q : c.lanes) if (q.target == lane) q.points[size_t (which)].step = ! q.points[size_t (which)].step; }); doing = Nothing; return; } // a jump, or a slope
    if (! laneOf (*now) && int (now->lanes.size()) >= kMaxLanes) { doing = Nothing; tell (ui, "A clip has " + juce::String (kMaxLanes) + " lanes at most", *this); return; }
    edit ([&] (Clip& c)
    {
        Lane* q = nullptr;
        for (auto& x : c.lanes) if (x.target == lane) q = &x;
        if (! q) { c.lanes.push_back ({ lane, {} }); q = &c.lanes.back(); }
        if (point < 0)
        {
            const auto at = std::upper_bound (q->points.begin(), q->points.end(), t, [] (float x, const Lane::Point& p) { return x < p.time; });
            point = int (at - q->points.begin());
            q->points.insert (at, { t, v });
        }
        else
        {
            const auto i = size_t (point);
            q->points[i].value = v;
            q->points[i].time = juce::jlimit (i > 0 ? q->points[i - 1].time : 0, i + 1 < q->points.size() ? q->points[i + 1].time : kMaxClipLength, t);
        }
    });
}
void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    if (laneArea().contains (e.getPosition()) && lane != VelocityLane)
    {
        if (const auto* q = laneOf (*now))
            for (size_t i = 0; i < q->points.size(); ++i)
                if (std::fabs (xOf (q->points[i].time) - e.position.x) < 6) { edit ([&] (Clip& c) { for (auto& x : c.lanes) if (x.target == lane) x.points.erase (x.points.begin() + long (i)); std::erase_if (c.lanes, [] (auto& x) { return x.points.empty(); }); }); point = -1; doing = Nothing; return; }
        return;
    }
    if (! notesArea().contains (e.getPosition())) return;
    bool edge = false;
    doing = Nothing;
    if (const int i = noteAt (e.position, edge); i >= 0) { edit ([&] (Clip& c) { c.notes.erase (c.notes.begin() + i); }); return; }
    const float unit = grid > 0 ? grid : 0.25f, at = e.mods.isShiftDown() || grid <= 0 ? beatAt (e.position.x) : std::floor (beatAt (e.position.x) / grid) * grid;
    std::fill (chosen.begin(), chosen.end(), char (0));
    edit ([&] (Clip& c) { c.notes.push_back ({ std::max (0.0f, at), unit, 2.8f, juce::jlimit (0, 127, keyAt (e.position.y)) }); });
}
void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown())
    {
        const float at = beatAt (e.position.x);
        zoom = juce::jlimit (4.0f, 400.0f, zoom * std::exp (w.deltaY * 1.5f));
        left = at - (e.position.x - float (notesArea().getX())) / zoom;
    }
    else if (e.mods.isShiftDown() || std::fabs (w.deltaX) > std::fabs (w.deltaY)) left -= (w.deltaX + w.deltaY) * 200 / zoom;
    else top += w.deltaY > 0 ? 2 : -2;
    clampView();
    repaint();
}
void PianoRoll::cut (bool keep)
{
    auto& c = copied(); c.clear();
    for (size_t i = 0; i < now->notes.size(); ++i) if (chosen[i]) c.push_back (now->notes[i]);
    if (! keep) remove();
}
void PianoRoll::remove() { edit ([] (Clip& c) { std::erase_if (c.notes, [] (auto& n) { return n.velocity > 1.5f; }); }); }
void PianoRoll::selectAll() { std::fill (chosen.begin(), chosen.end(), char (1)); repaint(); }
void PianoRoll::paste()
{
    if (copied().empty()) return;
    // After the selection, or where the playback is, or where they were.
    float at = -1, first = copied()[0].start;
    for (size_t i = 0; i < now->notes.size(); ++i) if (chosen[i]) at = std::max (at, now->notes[i].start + now->notes[i].length);
    if (at < 0 && playhead >= 0) at = playhead;
    at = at < 0 ? first : snap (at, false);
    std::fill (chosen.begin(), chosen.end(), char (0));
    edit ([&] (Clip& c) { for (auto n : copied()) { n.start += at - first; n.velocity += 2; c.notes.push_back (n); } });
}
void PianoRoll::duplicate() { const auto was = copied(); cut (true); paste(); copied() = was; }
void PianoRoll::quantise()
{
    if (grid <= 0) return;
    const bool some = selected() > 0;
    edit ([&] (Clip& c) { for (auto& n : c.notes) if (! some || n.velocity > 1.5f) n.start = std::round (n.start / grid) * grid; });
}
bool PianoRoll::keyPressed (const juce::KeyPress& k)
{
    const int typed = k.getKeyCode(), code = typed >= 'a' && typed <= 'z' ? typed - 32 : typed; // letters come as they are typed on Linux
    if (k.getModifiers().isCommandDown())
    {
        switch (code)
        {
            case 'C': cut (true); return true;
            case 'X': cut (false); return true;
            case 'V': paste(); return true;
            case 'D': duplicate(); return true;
            case 'A': selectAll(); return true;
            case 'Q': quantise(); return true;
            default: return false;
        }
    }
    if (code == juce::KeyPress::spaceKey) { auto& p = ui.p.engine.player(); p.launchClip (p.shownClip() == slot ? -1 : slot); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { remove(); return true; }
    const int x = code == juce::KeyPress::rightKey ? 1 : code == juce::KeyPress::leftKey ? -1 : 0, y = code == juce::KeyPress::upKey ? 1 : code == juce::KeyPress::downKey ? -1 : 0;
    if (x == 0 && y == 0) return false;
    const bool shift = k.getModifiers().isShiftDown();
    if (selected() == 0) // the next note: everything can be done without a mouse
    {
        if (x == 0 || chosen.empty()) return x != 0;
        chosen[x > 0 ? 0 : chosen.size() - 1] = 1; repaint(); return true;
    }
    const float unit = grid > 0 ? grid : 1.0f / 16;
    edit ([&] (Clip& c) { for (auto& n : c.notes) if (n.velocity > 1.5f) { if (x != 0 && shift) n.length = std::max (1.0f / 64, n.length + float (x) * unit); else n.start = std::max (0.0f, n.start + float (x) * unit); n.key = juce::jlimit (0, 127, n.key + y * (shift ? 12 : 1)); } });
    return true;
}
bool PianoRoll::isInterestedInFileDrag (const juce::StringArray& f) { return f.size() == 1 && state::isMidi (juce::File (f[0])); }
void PianoRoll::filesDropped (const juce::StringArray& f, int, int) { import (juce::File (f[0])); }
void PianoRoll::import (const juce::File& f)
{
    Clip c;
    const auto r = state::readMidi (f, c);
    if (! c.notes.empty()) { chosen.clear(); edit ([&] (Clip& x) { auto lanes = x.lanes; x = c; x.lanes = std::move (lanes); }, true); chosen.assign (now->notes.size(), 0); fit(); }
    if (r.failed()) tell (ui, r.getErrorMessage(), *this);
}
void PianoRoll::exportTo (const juce::File& f) { if (const auto r = state::writeMidi (f, *now); r.failed()) tell (ui, r.getErrorMessage(), *this); }
void PianoRoll::tick()
{
    if (! ui.visible (*this)) return;
    if (const auto& c = ui.patch().score.clips[size_t (slot)]; c != now) { now = c; chosen.assign (now->notes.size(), 0); point = -1; doing = Nothing; clampView(); repaint(); }
    auto& p = ui.p.engine.player();
    const float at = p.shownClip() == slot ? p.shownPosition() : -1;
    if (at != playhead)
    {
        for (float x : { playhead, at }) if (x >= 0) repaint (juce::Rectangle<float> (xOf (x) - 2, 0, 5, float (getHeight())).toNearestInt());
        playhead = at;
    }
}

// --- The clips -----------------------------------------------------------------------------------------
struct ClipPage::Slot final : juce::Component, Live
{
    struct Play final : juce::Button // a triangle, then a square
    {
        explicit Play (int i) : Button ({}) { setTitle ("Play clip " + juce::String (i + 1)); setTooltip ("Play or stop this clip"); }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto b = getLocalBounds().toFloat().withSizeKeepingCentre (9, 10);
            g.setColour (hasKeyboardFocus (false) || on ? theme::action : over ? theme::text : theme::dim);
            if (on) g.fillRect (b.withSizeKeepingCentre (8, 8)); else { juce::Path p; p.addTriangle (b.getTopLeft(), b.getBottomLeft(), { b.getRight(), b.getCentreY() }); g.fillPath (p); }
        }
        bool on = false;
    };
    Slot (Ui& u, int i) : Live (u), index (i), play (i), select (juce::String (i + 1), [this] { ui.p.setParam (ClipSlot, float (index) / (numClips - 1)); }, "Clip " + juce::String (i + 1) + ": edit it. Right click: copy, paste, name")
    {
        addAndMakeVisible (play); addAndMakeVisible (select);
        select.colour = theme::wave;
        select.addMouseListener (this, false);
        play.onClick = [this] { auto& p = ui.p.engine.player(); p.launchClip (p.shownClip() == index ? -1 : index); };
        tick();
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return;
        juce::PopupMenu m;
        m.addItem ("Name...", [this] { rename(); });
        m.addItem ("Heard when the preset is looked for", true, ui.patch().previewClip == index, [this] { ui.p.edit ([this] (Patch& p) { p.previewClip = p.previewClip == index ? -1 : index; }); });
        m.addItem ("Copy, paste, presets...", [this] { moduleMenu (ui, module::Clip1 + index, select); });
        ui.showMenu (m, select);
    }
    void rename()
    {
        field = std::make_unique<juce::TextEditor>();
        addAndMakeVisible (*field); field->setBounds (getLocalBounds());
        field->setText (nameOf (ui.patch().score.clips[size_t (index)]->name)); field->setInputRestrictions (40); field->grabKeyboardFocus(); field->selectAll();
        const auto done = [this] (bool keep)
        {
            const auto name = field->getText().trim().toStdString();
            field->setVisible (false);
            if (keep && name != ui.patch().score.clips[size_t (index)]->name) ui.p.edit ([&] (Patch& p) { auto c = *p.score.clips[size_t (index)]; c.name = name; p.score.clips[size_t (index)] = std::make_shared<const Clip> (c); });
        };
        field->onReturnKey = [done] { done (true); }; field->onEscapeKey = [done] { done (false); }; field->onFocusLost = [this, done] { if (field->isVisible()) done (true); };
    }
    void tick() override
    {
        const auto& c = ui.patch().score.clips[size_t (index)];
        const bool on = ui.p.engine.player().shownClip() == index, chosen = juce::roundToInt (ui.p.parameter (ClipSlot).getValue() * (numClips - 1)) == index, heard = ui.patch().previewClip == index;
        if (c == clip && on == play.on && chosen == select.selected && heard == preview) return;
        clip = c; play.on = on; select.selected = chosen; preview = heard;
        select.setButtonText (juce::String (index + 1) + (c->name.empty() ? juce::String() : " " + nameOf (c->name)));
        select.setAlpha (c->blank() && ! chosen ? theme::faded : 1.0f);
        repaint();
    }
    void paint (juce::Graphics& g) override { if (preview) { g.setColour (theme::action); g.fillEllipse (float (getWidth()) - 6, 2, 4, 4); } }
    void resized() override { auto r = getLocalBounds(); play.setBounds (r.removeFromLeft (18)); select.setBounds (r); }
    int index;
    bool preview = false;
    Play play;
    Push select;
    std::shared_ptr<const Clip> clip;
    std::unique_ptr<juce::TextEditor> field;
};

// The MIDI file of the clip: dragged out to the host, or read and written from its menu.
struct ClipPage::Midi final : juce::Button
{
    explicit Midi (ClipPage& p) : Button ("MIDI"), page (p)
    {
        setTitle ("MIDI file of the clip");
        setTooltip ("Drag it to a track or a folder: the clip as a MIDI file. Click to open or save one. A file can also be dropped on the notes");
        onClick = [this] { if (! dragged) menu(); };
    }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (over ? theme::line : theme::control); g.fillRoundedRectangle (r, theme::corner);
        if (hasKeyboardFocus (false)) theme::focus (g, r);
        g.setColour (theme::text); g.setFont (theme::label (11.5f)); g.drawText ("MIDI", getLocalBounds().withTrimmedLeft (20), Justification::centredLeft);
        g.setColour (theme::dim); theme::icon (g, theme::Icon::Grip, r.withWidth (22));
    }
    void mouseDown (const juce::MouseEvent& e) override { dragged = false; Button::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged || e.getDistanceFromDragStart() < 6) return;
        dragged = true;
        const auto& c = page.roll().clip();
        const auto name = juce::File::createLegalFileName (c.name.empty() ? "Clip " + juce::String (page.slot + 1) : nameOf (c.name)).trimCharactersAtEnd (". ");
        // The host reads it after the drop: the folder is emptied at the next drag.
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (LUMA_NAME " clips");
        folder.deleteRecursively();
        const auto f = folder.getChildFile ((name.isEmpty() ? "Clip " + juce::String (page.slot + 1) : name) + ".mid");
        if (const auto r = state::writeMidi (f, c); r.failed()) { tell (page.ui, r.getErrorMessage(), *this); return; }
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void menu()
    {
        juce::PopupMenu m;
        m.addItem ("Open a MIDI file...", [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Open a MIDI file", juce::File(), state::midiFiles);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [c = SafePointer<Midi> (this)] (const juce::FileChooser& f) { if (c && f.getResult() != juce::File()) c->page.roll().import (f.getResult()); });
        });
        m.addItem ("Save as a MIDI file...", ! page.roll().clip().notes.empty(), false, [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Save the clip", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("clip.mid"), state::midiFiles);
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [c = SafePointer<Midi> (this)] (const juce::FileChooser& f) { if (c && f.getResult() != juce::File()) c->page.roll().exportTo (f.getResult().withFileExtension ("mid")); });
        });
        page.ui.showMenu (m, *this);
    }
    ClipPage& page;
    bool dragged = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

struct ClipPage::Settings final : juce::Component, Live
{
    Settings (Ui& u, int s) : Live (u), slot (s), rate (u, clip (s, ClipRate), "Speed"), mode (u, clip (s, ClipMode), "Plays"), slice (u, clip (s, ClipSlice), "Slices of"), launch (u, clip (s, ClipLaunch), "Waits for", "a launch comes in on this grid"),
        fresh (u, clip (s, ClipFromStart), "From its start", "off: where it would be had it always been playing"), follow (u, clip (s, ClipFollow), "By notes", "the keys launch it, higher or lower than C3"), velocity (u, clip (s, ClipVelocity), "Velocity", "as loud as the key that launches it"),
        gate (u, clip (s, ClipGate), "Gate", "stops when the key goes up"), shift (u, clip (s, ClipShift), "Shift"), grid ("1/16", [this] { gridMenu(); }, "Grid of the notes"), menu (u, module::Clip1 + s), roll (u, s)
    {
        for (juce::Component* c : { (juce::Component*) &rate, (juce::Component*) &mode, (juce::Component*) &slice, (juce::Component*) &launch, (juce::Component*) &fresh, (juce::Component*) &follow, (juce::Component*) &velocity, (juce::Component*) &gate, (juce::Component*) &shift,
                                    (juce::Component*) &grid, (juce::Component*) &menu, (juce::Component*) &roll }) addAndMakeVisible (c);
        tick();
    }
    void tick() override { slice.setVisible (ui.p.parameter (clip (slot, ClipMode)).getValue() > 0.9f); }
    void gridMenu()
    {
        juce::PopupMenu m;
        const std::pair<const char*, float> all[] = { { "Free", 0 }, { "1/4", 1 }, { "1/8", 0.5f }, { "1/16", 0.25f }, { "1/32", 0.125f }, { "1/8 triplet", 1.0f / 3 }, { "1/16 triplet", 1.0f / 6 }, { "1/8 dotted", 0.75f } };
        for (auto& [name, q] : all) m.addItem (name, true, grid.getButtonText() == name, [this, name = juce::String (name), q] { grid.setButtonText (name); roll.setGrid (q); });
        ui.showMenu (m, grid);
    }
    void paint (juce::Graphics& g) override { drawPanel (g, getLocalBounds()); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 4);
        auto h = r.removeFromTop (54);
        const auto put = [&] (juce::Component& c, int w, int height) { c.setBounds (h.removeFromLeft (w).withSizeKeepingCentre (w, height)); h.removeFromLeft (6); };
        put (menu, 22, 22); put (mode, 128, 36); put (rate, 70, 36); put (launch, 86, 36); put (shift, 56, 54); put (fresh, 112, 24); put (follow, 78, 24); put (velocity, 76, 24); put (gate, 50, 24); put (slice, 86, 36);
        grid.setBounds (h.removeFromRight (90).withSizeKeepingCentre (90, 24));
        r.removeFromTop (4);
        roll.setBounds (r);
    }
    int slot;
    Choice rate, mode, slice, launch;
    Switch fresh, follow, velocity, gate;
    Floater shift;
    Push grid;
    ModuleButton menu;
    PianoRoll roll;
};

ClipPage::ClipPage (Ui& u) : Live (u), octave (u, ClipOctave, "Played by", "the twelve keys of this octave launch the clips"), out (u, MidiOut, "MIDI output", "what other instruments receive: the clips alone, or all the notes that are played here"),
    bank ("Bank", [this] { bankMenu (ui, true, bank); }, "Save, load or empty the twelve clips"), rec ("Rec", [this] { record (recording == 0); }, "Record what is played into the clip"),
    how ("Overdub", [this] { extends = ! extends; how.setButtonText (extends ? "Extend" : "Overdub"); if (recording) { recording = extends ? Player::Extend : Player::Overdub; ui.p.engine.player().record (recording); } }, "Over the loop, again and again; or the clip gets longer as one plays"),
    keepIt ("Keep", [this] { keep(); }, "What was just played goes in the clip, and the recording goes on"), drop ("Drop", [this] { roll().recorded.clear(); roll().repaint(); }, "Forget what was just played")
{
    for (int i = 0; i < numClips; ++i) addAndMakeVisible (slots.add (new Slot (u, i)));
    for (juce::Component* c : { (juce::Component*) &octave, (juce::Component*) &out, (juce::Component*) &bank, (juce::Component*) &rec, (juce::Component*) &how, (juce::Component*) &keepIt, (juce::Component*) &drop }) addAndMakeVisible (c);
    rec.colour = theme::hot;
    file = std::make_unique<Midi> (*this); addAndMakeVisible (*file);
    tick();
}
ClipPage::~ClipPage() { record (false); }
PianoRoll& ClipPage::roll() { return settings->roll; }
void ClipPage::record (bool on)
{
    auto& p = ui.p.engine.player();
    if (on == (recording != 0)) return;
    const bool elsewhere = ! on && ui.p.soundNumber() != recordedFor; // another sound has come: it keeps its clips, and does not start
    if (! on)
    {
        read();
        const float at = p.shownClip() == slot ? p.shownPosition() : 0; // the keys still down end here
        for (auto& d : down) roll().recorded.push_back ({ d.at, at > d.at ? at - d.at : std::max (1.0f / 32, roll().clip().loopEnd - d.at), d.velocity, d.key });
        down.clear();
        keep();
    }
    down.clear();
    if (on) recordedFor = ui.p.soundNumber();
    recording = ! on ? int (Player::NotRecording) : extends ? int (Player::Extend) : int (Player::Overdub);
    p.record (recording);
    if (on) { Player::Taken old[64]; while (p.take (old, 64) == 64) {} roll().recorded.clear(); p.launchClip (slot); }
    else if (! elsewhere && p.shownClip() == slot) p.launchClip (slot); // from its beginning, as a loop
    rec.selected = on; rec.setButtonText (on ? "Stop" : "Rec"); rec.repaint();
}
void ClipPage::keep()
{
    auto notes = std::exchange (roll().recorded, {});
    roll().repaint();
    if (notes.empty() || ui.p.soundNumber() != recordedFor) return;
    ui.p.edit ([&] (Patch& p)
    {
        auto c = *p.score.clips[size_t (slot)];
        float end = 0;
        for (auto& n : notes) { c.notes.push_back (n); end = std::max (end, n.start + n.length); }
        if (extends && end > c.length + 1e-3f) c.length = c.loopEnd = std::min (kMaxClipLength, std::ceil (end / 4 - 1e-3f) * 4);
        c.tidy();
        p.score.clips[size_t (slot)] = std::make_shared<const Clip> (std::move (c));
    });
}
void ClipPage::tick()
{
    const int s = juce::roundToInt (ui.p.parameter (ClipSlot).getValue() * (numClips - 1));
    if (recording && ui.p.soundNumber() != recordedFor) record (false);
    if (s != slot)
    {
        if (recording) record (false);
        slot = s; settings = std::make_unique<Settings> (ui, s); addAndMakeVisible (*settings);
        lane = std::make_unique<Push> ("Velocity", [this] { laneMenu(); }, "What is drawn under the notes");
        addAndMakeVisible (*lane);
        roll().laneChanged = [this] { lane->setButtonText (roll().laneName (roll().lane)); };
        resized();
    }
    for (juce::Component* c : { (juce::Component*) &keepIt, (juce::Component*) &drop }) c->setVisible (recording != 0);
    if (recording != 0) read();
}
void ClipPage::read()
{
    Player::Taken t[64];
    const int n = ui.p.engine.player().take (t, 64);
    for (int i = 0; i < n; ++i)
    {
        if (t[i].slot != slot) continue; // another one was still playing
        if (t[i].on) { down.push_back ({ t[i].key, float (t[i].position), float (t[i].velocity) / 127 }); continue; }
        const auto d = std::find_if (down.begin(), down.end(), [&] (auto& x) { return x.key == t[i].key; });
        if (d == down.end()) continue;
        float length = float (t[i].position) - d->at;
        if (length <= 0) length = std::max (1.0f / 32, roll().clip().loopEnd - d->at); // held over the end of the loop
        roll().recorded.push_back ({ d->at, length, d->velocity, d->key });
        down.erase (d);
        roll().repaint();
    }
}
void ClipPage::laneMenu()
{
    juce::PopupMenu m;
    const auto& c = roll().clip();
    const auto item = [&] (juce::PopupMenu& to, int t, const juce::String& name) { to.addItem (name, true, roll().lane == t, [this, t] { roll().showLane (t); }); };
    item (m, PianoRoll::VelocityLane, "Velocity");
    bool any = false;
    for (auto& l : c.lanes) { if (! any) m.addSectionHeader ("In this clip"); any = true; item (m, l.target, roll().laneName (l.target)); }
    m.addSectionHeader ("Add");
    for (int e = 0; e < kNumExpressions; ++e) item (m, Lane::Expression1 - e, "Expression " + juce::String (e + 1) + " (a source of the matrix)");
    juce::PopupMenu macros;
    for (int i = 0; i < numMacros; ++i) { const auto n = nameOf (ui.patch().macroNames[size_t (i)]); item (macros, macro (i), "Macro " + juce::String (i + 1) + (n.isEmpty() ? juce::String() : ": " + n)); }
    m.addSubMenu ("Macros", macros);
    for (int k = 0; k < module::Clip1; ++k)
    {
        juce::PopupMenu part;
        for (int i = module::first (k); i < module::first (k) + module::size (k); ++i) if (registry()[size_t (i)].automatable) item (part, i, ui.p.parameter (i).getName (60));
        m.addSubMenu (module::name (k), part);
    }
    eachList (ui.patch().fx, [&] (const std::vector<int>& list, int, int, int)
    {
        for (int s : list)
        {
            const int type = ui.patch().fx.slots[size_t (s)].type;
            juce::PopupMenu part;
            for (int i = fx (s, 0); i < fx (s, 0) + FxSlotParams; ++i) if (const auto* f = fxMeaning (i, type)) item (part, i, nameOf (f->name));
            m.addSubMenu ("FX " + juce::String (s + 1) + ": " + fxTypes()[size_t (type)].name, part);
        }
    });
    ui.showMenu (m, *lane);
}
void ClipPage::paint (juce::Graphics& g) { drawPanel (g, getLocalBounds().withHeight (78)); }
void ClipPage::resized()
{
    auto r = getLocalBounds();
    auto h = r.removeFromTop (78).reduced (8, 6); r.removeFromTop (6);
    auto one = h.removeFromTop (24);
    const int w = one.getWidth() / numClips;
    for (auto* s : slots) s->setBounds (one.removeFromLeft (w).withTrimmedRight (4));
    h.removeFromTop (4);
    octave.setBounds (h.removeFromLeft (100)); h.removeFromLeft (8); out.setBounds (h.removeFromLeft (110)); h.removeFromLeft (16);
    const auto put = [&] (juce::Component& c, int width) { c.setBounds (h.removeFromLeft (width).withSizeKeepingCentre (width, 24)); h.removeFromLeft (6); };
    put (rec, 52); put (how, 84); put (keepIt, 52); put (drop, 52);
    bank.setBounds (h.removeFromRight (60).withSizeKeepingCentre (60, 24)); h.removeFromRight (6);
    file->setBounds (h.removeFromRight (70).withSizeKeepingCentre (70, 24)); h.removeFromRight (16);
    if (lane) lane->setBounds (h.removeFromRight (170).withSizeKeepingCentre (170, 24));
    if (settings) settings->setBounds (r);
}
}
