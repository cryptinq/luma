#include "ui/Panels.h"
#include "state/ModuleFile.h"
#include "state/State.h"
#include "ui/Movement.h"
#include "state/Factory.h"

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
    // The warps as they sound, modulations included.
    WarpSettings w;
    bool same = true;
    for (int s = 0; s < 2; ++s)
    {
        const auto& kind = ui.p.parameter (P::osc (osc, P::warp (s, P::WarpKind)));
        w.mode[s] = int (kind.info().toReal (kind.getValue()) + 0.5f);
        w.amount[s] = ui.now (P::osc (osc, P::warp (s, P::WarpAmount))); w.var[s] = ui.now (P::osc (osc, P::warp (s, P::WarpVar)));
        same &= w.mode[s] == warp.mode[s] && (w.mode[s] == 0 || (std::fabs (w.amount[s] - warp.amount[s]) < 0.002f && std::fabs (w.var[s] - warp.var[s]) < 0.002f));
        if (const auto& c = ui.patch().remaps[size_t (osc * 2 + s)]; WarpMode::isRemap (w.mode[s]) && (! remaps[size_t (s)] || ! (c == curves[size_t (s)])))
        {
            curves[size_t (s)] = c; same = false;
            remaps[size_t (s)] = std::make_shared<const RemapSet> (RemapSet { RemapTable (c, 0), RemapTable (c, 1), RemapTable (c, 2), RemapTable (c, 3) });
        }
    }
    if (! same) { warp = w; reliefOld = true; }
    ++reliefAge;
    if (t != table) { table = t; relief = {}; }
    else if (reliefOld && reliefAge >= 6) relief = {}; // ten times a second is enough for the whole table
    else if (same && std::fabs (n - shown) < 0.0015f && o == on) return;
    shown = n; on = o;
    repaint();
}
void WaveView::cycle (float position, bool smooth, std::vector<float>& out) const
{
    warpedCycle (*table, position, smooth, warp, { remaps[0].get(), remaps[1].get() }, out.data(), int (out.size()));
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
    reliefAge = 0; reliefOld = false;
    relief = juce::Image (juce::Image::ARGB, juce::jmax (1, getWidth() * scale), juce::jmax (1, getHeight() * scale), true);
    juce::Graphics g (relief);
    g.addTransform (juce::AffineTransform::scale (float (scale)));
    const int rows = std::min (t.frames(), 40), points = std::max (32, getWidth() / 3);
    std::vector<float> bent (size_t (points), 0.0f);
    for (int k = rows - 1; k >= 0; --k)
    {
        const float z = rows > 1 ? float (k) / float (rows - 1) : 0;
        const int row = rows > 1 ? juce::roundToInt (z * float (t.frames() - 1)) : 0;
        const float* f = t.frame (row);
        if (warped()) cycle (float (row), false, bent);
        juce::Path p;
        for (int i = 0; i <= points; ++i)
        {
            const auto q = place (float (i) / float (points), warped() ? juce::jlimit (-1.3f, 1.3f, bent[size_t (std::min (i, points - 1))]) : f[std::min (kFrameSize - 1, i * kFrameSize / points)], z);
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
    std::vector<float> bent (size_t (points), 0.0f);
    if (warped()) cycle (pos, smooth, bent);
    const float z = table->frames() > 1 ? pos / float (table->frames() - 1) : 0;
    for (int i = 0; i <= points; ++i)
    {
        const int s = std::min (kFrameSize - 1, i * kFrameSize / points);
        const float y = warped() ? juce::jlimit (-1.3f, 1.3f, bent[size_t (std::min (i, points - 1))]) : a[s] + (b[s] - a[s]) * mix, x = float (i) / float (points);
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
    gesture.reset();
    if (e.mods.isPopupMenu()) { parameterMenu (ui, dropParam(), *this); return; }
    if (e.mods.isCommandDown()) { ui.p.setParam (dropParam(), ui.p.parameter (dropParam()).getDefaultValue()); return; }
    start = ui.p.parameter (dropParam()).getValue();
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { dropParam() });
}
void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (gesture) ui.p.parameter (dropParam()).change (juce::jlimit (0.0f, 1.0f, start - float (e.getDistanceFromDragStartY()) * (e.mods.isShiftDown() ? 0.0008f : 0.006f)));
}
void WaveView::mouseUp (const juce::MouseEvent&) { gesture.reset(); }
void WaveView::mouseDoubleClick (const juce::MouseEvent&) { ui.typeValue (dropParam(), *this, getLocalBounds().withSizeKeepingCentre (70, 20)); }

// --- OscPanel
OscPanel::OscPanel (Ui& u, int o, std::function<void()> f)
    : Live (u), osc (o), select (std::move (f)), on (u, P::osc (o, P::OscOn), juce::String::charToString (juce::juce_wchar ('A' + o))),
      smooth (u, P::osc (o, P::OscSmooth), "SMOOTH", "glides between the images of the table instead of stepping"),
      track (u, P::osc (o, P::OscKeyTrack), "KEY", "the pitch follows the keyboard"),
      table ("", [this] { if (! expanded) select(); else if (type == P::TypeWavetable) showTables(); else recording.showFiles (table); }, "Which wavetable. A sound or a picture can also be dropped here"), view ("2D", [this] { wave.threeD ^= true; view.setButtonText (wave.threeD ? "2D" : "3D"); wave.refresh(); }, "Flat or relief display"),
      swap ("<>", [this] { module::swapWarps (ui.p, osc); }, "Swap the two warps"), previous ("<", [this] { if (type == P::TypeWavetable) stepTable (-1); else recording.step (-1); }, "The one before, in the folder"), next (">", [this] { if (type == P::TypeWavetable) stepTable (1); else recording.step (1); }, "The next one, in the folder"),
      edit ("EDIT", [this] { if (ui.editTable) ui.editTable (osc); }, "Opens the wavetable editor"), menu (u, o), wave (u, o), recording (u, o), kind (u, P::osc (o, P::OscType), "", "what the oscillator plays"), warp1 (u, o, 0), warp2 (u, o, 1), law (u, P::osc (o, P::OscDetuneLaw), "MODE", "how the detuning is spread between the voices"), stack (u, P::osc (o, P::OscStack), "STACK", "voices doubled at the octave or the fifth"),
      memory (u, P::osc (o, P::OscPhaseMemory), "", "a note takes the phase where the oscillator stopped"),
      tuning (u, P::osc (o, P::OscTuning), "TUNING", "what replaces octave and semitone: whole multiples of the note suit FM. Steps follow the scale of the project: without one, they are semitones")
{
    wave.threeD = reliefAsked = u.prefs.relief; view.setButtonText (wave.threeD ? "2D" : "3D");
    for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &smooth, (juce::Component*) &track, (juce::Component*) &table, (juce::Component*) &view, (juce::Component*) &wave,
                                (juce::Component*) &law, (juce::Component*) &stack, (juce::Component*) &memory, (juce::Component*) &tuning, (juce::Component*) &swap, (juce::Component*) &menu, (juce::Component*) &warp1, (juce::Component*) &warp2, (juce::Component*) &kind, (juce::Component*) &recording }) addAndMakeVisible (c);
    setTitle ("Oscillator " + juce::String::charToString (juce::juce_wchar ('A' + osc))); table.setTitle ("Wavetable");
    for (auto* b : { &previous, &next, &edit }) addAndMakeVisible (b);
    memory.prefix = "Phase memory: ";
    const auto add = [&] (int p, const char* c, const char* help = "") { addAndMakeVisible (knobs.add (new Floater (u, P::osc (o, p), c, help))); };
    add (P::OscOctave, "OCT"); add (P::OscSemi, "SEMI"); add (P::OscFine, "FINE"); add (P::OscCoarse, "COARSE", "continuous pitch, the usual target for modulation");
    add (P::OscPhase, "PHASE", "where a note starts in the cycle"); add (P::OscPhaseRandom, "RANDOM", "how much the starting phase varies");
    add (P::OscUnison, "UNISON", "number of voices"); add (P::OscDetune, "DETUNE"); add (P::OscBlend, "BLEND", "balance between the central voices and the others");
    add (P::OscWidth, "WIDTH", "stereo spread of the voices"); add (P::OscDetuneRange, "RANGE", "detuning reached when Detune is at its maximum"); add (P::OscPosSpread, "SPREAD", "each voice reads another image of the table");
    add (P::OscPosition, "POS", "position in the wavetable"); add (P::OscPan, "PAN"); add (P::OscLevel, "LEVEL");
    add (P::OscHarmonic, "HARM", "multiple of the note"); add (P::OscRatioUp, "RATIO", "the frequency of the note times this"); add (P::OscRatioDown, "DIVIDE", "and divided by this"); add (P::OscWarpSpread, "WARP", "each voice gets another amount of warp");
    add (P::RecRoot, "ROOT", "the key at which it plays as it was recorded"); add (P::RecRandom, "RANDOM", "how much the start of a note varies"); add (P::RecSpeed, "SPEED", "of the reading, apart from the pitch: 0 stops the tape, below 0 it goes backwards");
    add (P::SetTimbre, "TIMBRE", "plays the recordings of other keys, at the pitch of this one"); add (P::SetVelocity, "VELOCITY", "how much velocity changes the level");
    add (P::GrnDensity, "DENSITY", "how many grains are heard at once");
}
void OscPanel::setExpanded (bool b)
{
    expanded = b;
    showParts();
    resized();
    repaint();
}
void OscPanel::showParts()
{
    const auto& q = ui.p.parameter (P::osc (osc, P::OscType));
    type = int (q.info().toReal (q.getValue()) + 0.5f);
    const bool cycles = type == P::TypeWavetable, many = type == P::TypeMultisample;
    // Where the settings of a wavetable are, those that mean something for a recording take their place.
    const auto fits = [&] (int i) { return i == 4 || i == 5 || i == 11 || i == 12 ? cycles : i < 19 ? true : i == 24 ? type == P::TypeGranular : i == 19 ? ! cycles && ! many : i == 20 || i == 21 ? ! cycles : many; };
    for (int i = 0; i < knobs.size(); ++i) knobs[i]->setVisible (fits (i) && (expanded || (i >= 12 && i < 15) || i == 21));
    for (juce::Component* c : { (juce::Component*) &track, (juce::Component*) &law, (juce::Component*) &stack, (juce::Component*) &tuning, (juce::Component*) &swap, (juce::Component*) &warp1, (juce::Component*) &warp2, (juce::Component*) &previous, (juce::Component*) &next, (juce::Component*) &kind }) c->setVisible (expanded);
    for (juce::Component* c : { (juce::Component*) &smooth, (juce::Component*) &view, (juce::Component*) &memory, (juce::Component*) &edit }) c->setVisible (expanded && cycles);
    wave.setVisible (cycles); recording.setVisible (! cycles); recording.setCompact (! expanded);
    table.setTitle (cycles ? "Wavetable" : many ? "Instrument" : "Sound");
    tableName = {};
    showTuning();
}
void OscPanel::showTuning()
{
    const auto& q = ui.p.parameter (P::osc (osc, P::OscTuning));
    tuningMode = int (q.info().toReal (q.getValue()) + 0.5f);
    const int which[] = { 0, 0, 1, 2, 2 }, knob[] = { 0, 1, 15, 16, 17 }, group = tuningMode == 3 ? 0 : tuningMode;
    for (int i = 0; i < 5; ++i) knobs[knob[i]]->setVisible (expanded && group == which[i]);
    knobs[0]->setCaption (tuningMode == 3 ? "PERIOD" : "OCT"); knobs[1]->setCaption (tuningMode == 3 ? "STEP" : "SEMI"); // along the scale of the tuning
}
void OscPanel::tick()
{
    if (reliefAsked != ui.prefs.relief) { reliefAsked = wave.threeD = ui.prefs.relief; view.setButtonText (wave.threeD ? "2D" : "3D"); wave.refresh(); }
    if (const auto& q = ui.p.parameter (P::osc (osc, P::OscType)); int (q.info().toReal (q.getValue()) + 0.5f) != type) { ++loading; fetching = false; tableName = {}; showParts(); resized(); }
    if (type != P::TypeWavetable)
    {
        if (const auto t = recording.title(); t != tableName) { tableName = t; table.setButtonText (t); }
        if (const auto& q = ui.p.parameter (P::osc (osc, P::OscTuning)); int (q.info().toReal (q.getValue()) + 0.5f) != tuningMode) showTuning();
        return;
    }
    if (const auto& q = ui.p.parameter (P::osc (osc, P::OscTuning)); int (q.info().toReal (q.getValue()) + 0.5f) != tuningMode) showTuning();
    if (fetching && ui.p.soundNumber (osc) != fetchingFor) { fetching = false; tableName = {}; ++loading; } // another sound came: its name at once
    if (const auto& t = ui.patch().tables[size_t (osc)]; t && ! fetching && tableName != juce::String::fromUTF8 (t->name().c_str())) { tableName = juce::String::fromUTF8 (t->name().c_str()); table.setButtonText (tableName); }
}
void OscPanel::mouseDown (const juce::MouseEvent&) { select(); }

// --- Its wavetable
static juce::Array<juce::File> tablesOnDisk()
{
    auto files = state::tableFolder().findChildFiles (juce::File::findFiles, true, state::tableFiles);
    files.sort();
    return files;
}
void OscPanel::showTables()
{
    juce::PopupMenu m;
    m.addItem ("Basic Shapes", true, tableName == "Basic Shapes", [this] { useBasicShapes(); });
    std::vector<std::pair<std::string, juce::PopupMenu>> ours;
    for (size_t i = 0; i < factory::tables().size(); ++i)
    {
        const auto& t = factory::tables()[i];
        if (ours.empty() || ours.back().first != t.folder) ours.push_back ({ t.folder, {} });
        ours.back().second.addItem (t.name, true, tableName == juce::String (t.name), [this, i] { loadOurs (int (i)); });
    }
    for (auto& [name, sub] : ours) m.addSubMenu (name, sub);
    // The folders of the disk are those of the menu.
    const std::function<void (const juce::File&, juce::PopupMenu&)> add = [&] (const juce::File& folder, juce::PopupMenu& to)
    {
        for (auto& d : folder.findChildFiles (juce::File::findDirectories, false)) { juce::PopupMenu sub; add (d, sub); if (sub.getNumItems() > 0) to.addSubMenu (d.getFileName(), sub); }
        auto files = folder.findChildFiles (juce::File::findFiles, false, state::tableFiles);
        files.sort();
        for (auto& f : files) to.addItem (f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == tableName, [this, f] { loadTable ({ f }); });
    };
    m.addSeparator();
    add (state::tableFolder(), m);
    m.addSeparator();
    m.addItem ("Load a file...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a wavetable", state::tableFolder(), state::tableFiles);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) offer ({ c.getResult() }); });
    });
    m.addItem ("Open the folder", [] { state::tableFolder().createDirectory(); state::tableFolder().revealToUser(); });
    m.addItem ("Edit...", [this] { if (ui.editTable) ui.editTable (osc); });
    ui.showMenu (m, table);
}
void OscPanel::useBasicShapes()
{
    ++loading;
    ui.p.replaced (osc); fetching = false; tableName = {};
    asked = juce::File(); askedOurs = -1; askedIn = Wavetable::basicShapes();
    ui.p.edit ([&] (Patch& p) { p.tables[size_t (osc)] = askedIn; });
}
void OscPanel::stepTable (int by)
{
    const auto files = tablesOnDisk();
    const auto& ours = factory::tables();
    const int first = int (ours.size()) + 1, count = first + files.size();
    int at = 0; // 0: the basic shapes, then ours, then the files
    // From the last one asked for, even when it is still on its way or cannot be read; by its name when
    // the table has come from elsewhere since.
    if (askedIn && askedIn == ui.p.patch().tables[size_t (osc)]) at = asked != juce::File() ? (files.contains (asked) ? first + files.indexOf (asked) : 0) : askedOurs + 1;
    else { const auto now = tableName.replace (" (edited)", ""); for (int i = files.size(); i-- > 0;) if (files[i].getFileNameWithoutExtension() == now) at = first + i; for (int i = first - 1; i-- > 0;) if (now == juce::String (ours[size_t (i)].name)) at = i + 1; }
    at = (at + by + count) % count;
    if (at >= first) loadTable ({ files[at - first] }); else if (at > 0) loadOurs (at - 1); else useBasicShapes();
}
void OscPanel::loadOurs (int i)
{
    asked = juce::File(); askedOurs = i;
    fetch ([i] { state::LoadedTable r; r.table = factory::table (factory::tables()[size_t (i)].name); if (! r.table) r.error = "This wavetable could not be computed"; return r; });
}
void OscPanel::loadTable (const juce::Array<juce::File>& files, table::Import how)
{
    asked = files[0]; askedOurs = -1;
    fetch ([files, how] { return files.size() > 1 ? state::importCycles (files) : how == table::Import::Count ? state::loadTable (files[0]) : state::importTable (files[0], how); });
}
void OscPanel::fetch (std::function<state::LoadedTable()> work)
{
    table.setButtonText ("Loading..."); fetching = true; // until then the name stays away
    askedIn = ui.p.patch().tables[size_t (osc)];
    const int asking = ++loading;
    ui.p.replaced (osc); fetchingFor = ui.p.soundNumber (osc); // the last thing asked for wins
    const std::function<void()> over = [asking, self = juce::Component::SafePointer<OscPanel> (this)] { if (self && self->loading == asking) { self->fetching = false; self->tableName = {}; } };
    ui.forThisSound (osc, [work = std::move (work), id = asking, self = juce::Component::SafePointer<OscPanel> (this)]() -> std::function<void()>
    {
        auto r = work();
        return [r, id, self]
        {
            if (self == nullptr || id != self->loading) return;
            self->fetching = false; self->tableName = {}; // shows the name again, whatever happened
            if (r.table)
            {
                self->askedIn = r.table;
                self->ui.p.beginEdit();
                self->ui.p.edit ([&] (Patch& p) { p.tables[size_t (self->osc)] = r.table; });
                if (self->type != P::TypeWavetable) self->ui.p.setParam (P::osc (self->osc, P::OscType), 0); // a picture dropped on a recording: it is heard
                self->ui.p.endEdit();
                return;
            }
            self->tick();
            juce::PopupMenu m; m.addSectionHeader (r.error);
            self->ui.showMenu (m, self->table);
        };
    }, over, over);
}
bool OscPanel::isInterestedInFileDrag (const juce::StringArray& f) { return f.size() == 1 && juce::File (f[0]).hasFileExtension ("sfz") ? true : ! f.isEmpty() && std::all_of (f.begin(), f.end(), [] (auto& x) { return state::isTableFile (x); }); }
void OscPanel::filesDropped (const juce::StringArray& names, int, int)
{
    juce::Array<juce::File> files;
    for (auto& n : names) files.add (juce::File (n));
    // An oscillator that plays recordings takes a sound as it is.
    if (files[0].hasFileExtension ("sfz") || (type != P::TypeWavetable && ! files[0].hasFileExtension ("png")) || (type == P::TypeSpectral && files[0].hasFileExtension ("png"))) { recording.load (files[0]); return; }
    offer (files);
}
void OscPanel::offer (const juce::Array<juce::File>& files)
{
    if (files.size() > 1 || state::plainImages (files[0]) > 0) { loadTable (files); return; }
    juce::PopupMenu m;
    m.addSectionHeader ("Import " + files[0].getFileName());
    for (int i = 0; i < int (table::Import::Count); ++i)
        if (table::Import (i) == table::Import::Fixed) m.addItem (juce::String (table::name (table::Import (i))) + "...", [this, files] { if (ui.importTyped) ui.importTyped (osc, files); });
        else m.addItem (table::name (table::Import (i)), [this, i, files] { loadTable (files, table::Import (i)); });
    if (! files[0].hasFileExtension ("png")) { m.addSeparator(); m.addItem ("Play it as a sample", [this, files] { recording.load (files[0]); }); }
    ui.showMenu (m, table);
}
void OscPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds());
    if (expanded) { g.setColour (theme::wave.withAlpha (0.6f)); g.fillRoundedRectangle (getLocalBounds().toFloat().removeFromTop (2), 1); }
    drawModuleTarget (g, ui, osc, getLocalBounds());
}
void OscPanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    on.setBounds (top.removeFromLeft (26));
    top.removeFromLeft (4);
    menu.setBounds (top.removeFromRight (20)); top.removeFromRight (2);
    const bool cycles = type == P::TypeWavetable;
    if (expanded)
    {
        kind.setBounds (top.removeFromLeft (82)); top.removeFromLeft (4);
        track.setBounds (top.removeFromRight (36)); top.removeFromRight (4);
        if (cycles) { edit.setBounds (top.removeFromRight (42)); top.removeFromRight (4); }
        next.setBounds (top.removeFromRight (20)); top.removeFromRight (2);
        previous.setBounds (top.removeFromRight (20)); top.removeFromRight (2);
    }
    table.setBounds (top);
    r.removeFromTop (6);
    if (! expanded)
    {
        wave.setBounds (r.removeFromTop (110)); recording.setBounds (wave.getBounds());
        r.removeFromTop (8);
        const int h = r.getHeight() / 3;
        for (int i = 12; i < 15; ++i) knobs[i]->setBounds (r.removeFromTop (h).withSizeKeepingCentre (76, std::min (h, 72)));
        knobs[21]->setBounds (knobs[12]->getBounds());
        return;
    }
    // Eight columns. Below: position, pan, level, and the warps under their modes.
    const int row = 60, w = r.getWidth() / 8;
    auto low = r.removeFromBottom (row + 22), second = r.removeFromBottom (row), top1 = r.removeFromBottom (row);
    wave.setBounds (r.withTrimmedBottom (4)); recording.setBounds (wave.getBounds());
    if (cycles) { auto corner = wave.getBounds().reduced (4).withHeight (20); view.setBounds (corner.removeFromRight (30)); corner.removeFromRight (4); smooth.setBounds (corner.removeFromRight (58)); view.toFront (false); smooth.toFront (false); }
    const auto line = [&] (juce::Rectangle<int>& l, std::initializer_list<int> which) { for (int i : which) knobs[i]->setBounds (l.removeFromLeft (w)); };
    const auto pair = [] (juce::Rectangle<int> l, juce::Component& a, juce::Component& b) { a.setBounds (l.removeFromTop (30).reduced (2, 0)); b.setBounds (l.removeFromTop (30).reduced (2, 0)); };
    for (int i : { 15, 16 }) knobs[i]->setBounds (top1.withWidth (w));
    knobs[17]->setBounds (top1.withWidth (w).translated (w, 0));
    line (top1, { 0, 1, 2, 3, 4, 5 });
    pair (top1, tuning, stack);
    line (second, { 6, 7, 8, 9, 10, 11, 18 });
    law.setBounds (second.removeFromTop (30).reduced (1, 0));
    auto left = low.removeFromLeft (w * 3);
    memory.setBounds (left.removeFromTop (20).withTrimmedRight (4));
    left.removeFromTop (2);
    line (left, { 12, 13, 14 });
    const int each = (low.getWidth() - 26) / 2;
    for (auto [a, b] : { std::pair { 19, 4 }, { 22, 4 }, { 20, 5 }, { 21, 12 }, { 23, 11 }, { 24, 11 } }) knobs[a]->setBounds (knobs[b]->getBounds()); // in the place of those of a wavetable
    warp1.setBounds (low.removeFromLeft (each));
    swap.setBounds (low.removeFromLeft (26).removeFromTop (20).reduced (2, 0));
    warp2.setBounds (low);
}

// --- Filters
bool goesThrough (Ui& ui, int o, int f)
{
    const float b = ui.p.parameter (P::sourceBalance (o)).getValue();
    return ui.p.parameter (P::sourceRoute (o)).getValue() < 0.5f && (f == 0 ? b < 0.999f : b > 0.001f);
}
void sendThrough (Ui& ui, int o, bool first, bool second)
{
    ui.p.beginEdit();
    ui.p.setParam (P::sourceRoute (o), first || second ? 0.0f : 1.0f);
    ui.p.setParam (P::sourceBalance (o), first && second ? 0.5f : second ? 1.0f : 0.0f);
    ui.p.endEdit();
}

FilterParams paramsOf (int f)
{
    const auto at = [f] (int p) { return P::filter (f, p); };
    return { at (P::FltOn), at (P::FltType), at (P::FltCutoff), at (P::FltRes), at (P::FltDrive), at (P::FltClean), at (P::FltVar), at (P::FltMix), at (P::FltLevel), at (P::FltSpread), at (P::FltY) };
}
FilterView::FilterView (Ui& u, FilterParams a, std::function<Drawn()> g, std::function<void (Drawn)> s, int f)
    : Live (u), at (a), filter (f), get (std::move (g)), set (std::move (s)), edit ("DRAW", [this]
      {
          auto e = std::make_unique<DrawnFilterEditor> (ui, get, set, at.var, at.y);
          e->setSize (560, 270);
          ui.showPopup (std::move (e), ui.root.getLocalArea (this, edit.getBounds()), this);
      }, "Opens the four drawn filters")
{
    addChildComponent (edit);
    setTitle ("Filter response");
    setTooltip ("Drag: cutoff from left to right, resonance upwards");
    shown.cutoff = -1;
}
void FilterView::tick()
{
    if (! ui.visible (*this)) return;
    const auto now = [&] (int i) { return ui.p.parameter (i).info().toReal (ui.now (i)); };
    FilterSettings s;
    s.type = int (now (at.type)); s.cutoff = now (at.cutoff); s.resonance = now (at.resonance); s.var = now (at.var); s.mix = now (at.mix); s.level = now (at.level);
    s.spread = now (at.spread) * 0.5f; s.drive = now (at.drive); s.clean = now (at.clean) > 0.5f;
    if (filter >= 0) if (const float c = ui.p.engine.shownCutoff (filter); c > 0) s.cutoff = c; // key tracking and variation included
    s.y = now (at.y);
    const bool draws = juce::String (filterTypes()[size_t (s.type)].id) == "drawn";
    const auto d = draws ? get() : nullptr;
    s.drawn = d.get();
    edit.setVisible (draws);
    const bool o = now (at.on) > 0.5f;
    const auto far = [] (float a, float b) { return std::fabs (a - b) > 0.002f; };
    if (o == on && d == drawn && ! far (s.y, shown.y) && s.type == shown.type && s.clean == shown.clean && shown.cutoff > 0 && ! far (std::log (s.cutoff), std::log (shown.cutoff)) && ! far (s.resonance, shown.resonance) && ! far (s.var, shown.var)
        && ! far (s.mix, shown.mix) && ! far (s.level, shown.level) && ! far (s.spread * 0.1f, shown.spread * 0.1f) && ! far (s.drive, shown.drive)) return;
    shown = s; on = o; drawn = d;
    std::array<float, points> f;
    for (int i = 0; i < points; ++i) f[size_t (i)] = 20 * std::pow (1000.0f, float (i) / (points - 1));
    filterResponse (s, 96000, f.data(), db.data(), points, right.data(), 8192); // drawn many times a second
    repaint();
}
void FilterView::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (theme::well);
    g.fillRoundedRectangle (r, 3);
    const auto y = [&] (float v) { return r.getY() + r.getHeight() * juce::jlimit (0.0f, 1.0f, (24 - v) / 72); };
    g.setColour (theme::line.withAlpha (0.7f));
    for (float hz : { 100.0f, 1000.0f, 10000.0f }) g.drawVerticalLine (int (std::log (hz / 20) / std::log (1000.0f) * r.getWidth()), 0, r.getBottom());
    for (float v : { 0.0f, -24.0f }) g.drawHorizontalLine (int (y (v)), 0, r.getRight());
    const auto curve = [&] (const std::array<float, points>& v)
    {
        juce::Path p;
        for (int i = 0; i < points; ++i)
        {
            const juce::Point<float> q (r.getWidth() * float (i) / (points - 1), y (v[size_t (i)]));
            i ? p.lineTo (q) : p.startNewSubPath (q);
        }
        return p;
    };
    const auto p = curve (db);
    const auto c = on ? theme::wave : theme::dim.withAlpha (0.5f);
    auto fill = p;
    fill.lineTo (r.getBottomRight()); fill.lineTo (r.getBottomLeft()); fill.closeSubPath();
    g.setColour (c.withMultipliedAlpha (0.14f)); g.fillPath (fill);
    if (shown.spread != 0) { g.setColour (c.withMultipliedAlpha (0.5f)); g.strokePath (curve (right), juce::PathStrokeType (1.4f)); } // the right side
    g.setColour (c); g.strokePath (p, juce::PathStrokeType (1.8f));
    if (ui.dragging)
    {
        const bool here = ui.hovered == dropParam();
        g.setColour (sourceColour (ui.dragging).withAlpha (here ? 1.0f : 0.4f));
        g.drawRoundedRectangle (r.reduced (1), 3, here ? 3.0f : 1.2f);
    }
}
void FilterView::mouseDown (const juce::MouseEvent& e)
{
    gesture.reset();
    const int cut = at.cutoff, res = at.resonance;
    if (e.mods.isPopupMenu()) { parameterMenu (ui, cut, *this); return; }
    if (e.mods.isCommandDown())
    {
        ui.p.beginEdit();
        for (int i : { cut, res }) ui.p.setParam (i, ui.p.parameter (i).getDefaultValue());
        ui.p.endEdit();
        return;
    }
    startX = ui.p.parameter (cut).getValue(); startY = ui.p.parameter (res).getValue();
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { cut, res });
}
void FilterView::mouseDrag (const juce::MouseEvent& e)
{
    if (! gesture) return;
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
    ui.p.parameter (at.cutoff).change (juce::jlimit (0.0f, 1.0f, startX + float (e.getDistanceFromDragStartX()) / float (getWidth()) * fine));
    ui.p.parameter (at.resonance).change (juce::jlimit (0.0f, 1.0f, startY - float (e.getDistanceFromDragStartY()) / float (getHeight()) * fine));
}

FilterPanel::FilterPanel (Ui& u, int f)
    : Live (u), filter (f), on (u, P::filter (f, P::FltOn), juce::String (f + 1), "filter on or off"), clean (u, P::filter (f, P::FltClean), "CLEAN", "the drive only makes the sound louder, without saturation"), menu (u, module::Filter1 + f),
      name ("", [this] { showTypes(); }, "Type of filter"), previous ("<", [this] { chooseType (type - 1); }, "Previous type"), next (">", [this] { chooseType (type + 1); }, "Next type"), view (u, paramsOf (f), [&u, f] { return u.patch().drawn[size_t (f)]; }, [&u, f] (FilterView::Drawn d) { u.p.edit ([&] (Patch& p) { p.drawn[size_t (f)] = d; }); }, f)
{
    for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &clean, (juce::Component*) &menu, (juce::Component*) &name, (juce::Component*) &previous, (juce::Component*) &next, (juce::Component*) &view }) addAndMakeVisible (c);
    const auto add = [&] (int p, const char* c, const char* h = "") { addAndMakeVisible (knobs.add (new Floater (u, P::filter (f, p), c, h))); };
    add (P::FltCutoff, "CUTOFF"); add (P::FltRes, "RES", "resonance. At the maximum, most types sing by themselves"); add (P::FltDrive, "DRIVE"); add (P::FltVar, "VAR", "depends on the type");
    add (P::FltMix, "MIX"); add (P::FltLevel, "LEVEL"); add (P::FltSpread, "OFFSET", "distance between the cutoffs of the left and of the right"); add (P::FltKey, "KEY", "the cutoff follows the keyboard"); add (P::FltY, "Y", "up and down between the four drawn filters");
    static const char* const letters[] = { "A", "B", "C", "S", "N" };
    for (int o = 0; o < P::numSources; ++o)
        addAndMakeVisible (sources.add (new Push (letters[o], [this, o]
        {
            const bool here = goesThrough (ui, o, filter), there = goesThrough (ui, o, 1 - filter);
            filter == 0 ? sendThrough (ui, o, ! here, there) : sendThrough (ui, o, there, ! here);
        }, juce::String (module::name (o)) + " goes through this filter")));
    for (auto* s : sources) s->colour = theme::wave;
}
void FilterPanel::chooseType (int t)
{
    const int n = int (filterTypes().size());
    t = (t + n) % n;
    ui.p.beginEdit();
    ui.p.setParam (P::filter (filter, P::FltType), float (t) / float (n - 1));
    ui.p.setParam (P::filter (filter, P::FltVar), filterTypes()[size_t (t)].varDefault);
    ui.p.endEdit();
}
void filterTypeMenu (Ui& ui, juce::Component& at, int now, std::function<void (int)> chosen)
{
    juce::PopupMenu m, sub;
    juce::String family;
    const auto& all = filterTypes();
    const auto flush = [&] { if (sub.getNumItems() > 0) m.addSubMenu (family, sub, true, nullptr, now >= 0 && family == all[size_t (now)].family); sub = {}; };
    for (int i = 0; i < int (all.size()); ++i)
    {
        if (family != all[size_t (i)].family) { flush(); family = all[size_t (i)].family; }
        sub.addItem (all[size_t (i)].name, true, i == now, [chosen, i] { chosen (i); });
    }
    flush();
    ui.showMenu (m, at);
}
void FilterPanel::showTypes() { filterTypeMenu (ui, name, type, [this] (int t) { chooseType (t); }); }
void FilterPanel::tick()
{
    const auto& q = ui.p.parameter (P::filter (filter, P::FltType));
    if (const int t = int (q.info().toReal (q.getValue())); t != type)
    {
        type = t;
        const auto& x = filterTypes()[size_t (t)];
        name.setButtonText (x.name);
        const juce::String var (x.var);
        knobs[3]->setCaption (var.isEmpty() ? "-" : var);
        knobs[3]->setEnabled (var.isNotEmpty());
        knobs[3]->repaint();
        knobs[8]->setVisible (juce::String (x.id) == "drawn");
        resized();
    }
    for (int o = 0; o < sources.size(); ++o)
        if (const bool s = goesThrough (ui, o, filter); s != sources[o]->selected) { sources[o]->selected = s; sources[o]->repaint(); }
}
void FilterPanel::paint (juce::Graphics& g) { drawPanel (g, getLocalBounds()); drawModuleTarget (g, ui, module(), getLocalBounds()); }
void FilterPanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    on.setBounds (top.removeFromLeft (26)); top.removeFromLeft (4);
    menu.setBounds (top.removeFromRight (20)); top.removeFromRight (2);
    for (int i = sources.size(); --i >= 0;) { sources[i]->setBounds (top.removeFromRight (17)); top.removeFromRight (1); }
    top.removeFromRight (3);
    clean.setBounds (top.removeFromRight (42)); top.removeFromRight (3);
    next.setBounds (top.removeFromRight (18)); top.removeFromRight (2);
    previous.setBounds (top.removeFromLeft (18)); top.removeFromLeft (2);
    name.setBounds (top);
    r.removeFromTop (5);
    auto low = r.removeFromBottom (62);
    auto side = r.removeFromRight (r.getWidth() / 2);
    view.setBounds (r.withTrimmedBottom (4));
    // The four main ones beside the curve, the others below.
    const int w = side.getWidth() / 3;
    for (int i = 0; i < 3; ++i) knobs[i]->setBounds (side.removeFromLeft (w).withTrimmedBottom (4));
    const bool drawn = knobs[8]->isVisible();
    const int v = low.getWidth() / (drawn ? 6 : 5);
    for (int i : { 3, 8, 4, 5, 6, 7 }) if (i != 8 || drawn) knobs[i]->setBounds (low.removeFromLeft (v));
}

// --- Path
PathView::PathView (Ui& u) : Live (u)
{
    setTitle ("Signal path");
    setTooltip ("Click a part to switch it on or off. Click between the filters to put them in series or in parallel, on a rack to see its effects");
}
void PathView::tick()
{
    if (! ui.visible (*this)) return;
    std::vector<float> now;
    for (int o = 0; o < P::numSources; ++o) for (int p : { P::sourceOn (o), P::sourceRoute (o), P::sourceBalance (o) }) now.push_back (ui.p.parameter (p).getValue());
    for (int f = 0; f < P::numFilters; ++f) now.push_back (ui.p.parameter (P::filter (f, P::FltOn)).getValue());
    now.push_back (ui.p.parameter (P::FilterSeries).getValue());
    for (int s = 0; s < P::numStrips; ++s) for (int p = 0; p < P::StripParams; ++p) now.push_back (ui.p.parameter (P::strip (s, p)).getValue());
    for (int b = 0; b < 2; ++b) now.push_back (ui.p.parameter (P::busOut (b)).getValue());
    if (now != seen) { seen = now; repaint(); }
}
juce::Rectangle<float> PathView::box (int i) const
{
    const float h = float (getHeight());
    // Sub and Noise between the lines of the oscillators, so that every wire is seen.
    const float line = (h - 8) / 3;
    if (i < 3) return { 12, 5 + float (i) * line, 52, line - 4 };
    if (i < 5) return { 78, 5 + (float (i) - 2.5f) * line, 52, line - 4 };
    const float w = float (getWidth());
    if (i < 7) return { w * (i == 5 ? 0.27f : 0.52f), h / 2 - 12, 84, 24 };
    // The four mixes, one above the other.
    const float each = (h - 8) / 4;
    return { w - 96, 4 + float (i - 7) * each, 56, each - 2 };
}
void PathView::mouseDown (const juce::MouseEvent& e)
{
    const auto flip = [&] (int p) { ui.p.setParam (p, ui.p.parameter (p).getValue() > 0.5f ? 0.0f : 1.0f); };
    for (int o = 0; o < P::numSources; ++o) if (box (o).contains (e.position)) { flip (P::sourceOn (o)); return; }
    for (int f = 0; f < 2; ++f) if (box (5 + f).contains (e.position)) { flip (P::filter (f, P::FltOn)); return; }
    for (int m = 0; m < 3; ++m) if (box (7 + m).contains (e.position) && ui.showRack) { ui.showRack (m); return; }
    if (e.position.x > box (5).getRight() && e.position.x < box (6).getX()) flip (P::FilterSeries);
}
void PathView::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds());
    const auto on = [&] (int p) { return ui.p.parameter (p).getValue() > 0.5f; };
    const bool f[] = { on (P::filter (0, P::FltOn)), on (P::filter (1, P::FltOn)) }, series = on (P::FilterSeries);
    const auto wire = [&] (juce::Point<float> a, juce::Point<float> b, juce::Colour c, float bend = 0)
    {
        juce::Path p;
        p.startNewSubPath (a);
        const float d = (b.x - a.x) * 0.5f;
        p.cubicTo (a.x + d, a.y + bend, b.x - d, b.y + bend, b.x, b.y);
        g.setColour (c); g.strokePath (p, juce::PathStrokeType (1.8f));
    };
    const auto left = [&] (int i) { return juce::Point<float> (box (i).getX(), box (i).getCentreY()); };
    const auto right = [&] (int i) { return juce::Point<float> (box (i).getRight(), box (i).getCentreY()); };
    const float low = float (getHeight());
    const auto choice = [&] (int p) { return int (std::lround (registry()[size_t (p)].toReal (ui.p.parameter (p).getValue()))); };
    bool reached[P::numMixes] { true };
    const auto besides = [&] (int strip, int from, juce::Colour c) // what is sent to the buses
    {
        if (on (P::strip (strip, P::StripMute))) return;
        for (auto [p, to] : { std::pair { int (P::StripBus1), int (P::ToBus1) }, { int (P::StripBus2), int (P::ToBus2) }, { int (P::StripDirect), int (P::ToDirect) } }) if (ui.p.parameter (P::strip (strip, p)).getValue() > 0) { reached[to] = true; wire (right (from), left (7 + to), c.withMultipliedAlpha (0.5f)); }
    };
    const auto send = [&] (int strip, int from, juce::Colour c, float bend = 0)
    {
        const int to = choice (P::strip (strip, P::StripOut));
        if (to != P::Nowhere && ui.p.parameter (P::strip (strip, P::StripAmount)).getValue() > 0 && ! on (P::strip (strip, P::StripMute))) { reached[to] = true; wire (right (from), left (7 + to), c, bend); }
        besides (strip, from, c);
    };
    for (int o = 0; o < P::numSources; ++o)
    {
        if (! on (P::sourceOn (o))) continue;
        const auto c = theme::wave.withAlpha (0.9f - 0.13f * float (o));
        bool taken = false;
        for (int k = 0; k < 2; ++k)
            if (f[k] && goesThrough (ui, o, k)) { taken = true; wire (right (o), left (5 + k), c, k == 1 ? (box (o).getCentreY() < low / 2 ? -14.0f : 14.0f) : 0.0f); }
        if (! taken && series && f[1] && ! f[0] && goesThrough (ui, o, 0)) { taken = true; wire (right (o), left (6), c, box (o).getCentreY() < low / 2 ? -14.0f : 14.0f); }
        if (! taken) send (o, o, c, box (o).getCentreY() < low / 2 ? -20.0f : 20.0f);
        else besides (o, o, c);
    }
    if (f[0]) { if (series && f[1]) { if (! on (P::strip (P::numSources, P::StripMute))) wire (right (5), left (6), theme::action); besides (P::numSources, 5, theme::wave); } else send (P::numSources, 5, theme::wave, f[1] ? -26.0f : 0.0f); }
    if (f[1]) send (P::numSources + 1, 6, theme::wave);
    // The buses that are used, then what leaves.
    // The one that feeds the other comes first. Both cannot: then the second one goes to the main mix.
    const bool oneFeeds = choice (P::busOut (0)) == P::BusToOther, twoFeeds = choice (P::busOut (1)) == P::BusToOther && ! oneFeeds;
    for (int b : { twoFeeds ? 1 : 0, twoFeeds ? 0 : 1 })
        if (reached[P::ToBus1 + b])
        {
            const int to = b == 1 && oneFeeds && choice (P::busOut (1)) == P::BusToOther ? int (P::BusToMain) : choice (P::busOut (b)), target = to == P::BusToOther ? P::ToBus2 - b : to == P::BusToDirect ? int (P::ToDirect) : int (P::ToMain);
            reached[target] = true;
            const auto x = box (8 + b).getRight() + 5 + 3 * float (b);
            juce::Path p; p.startNewSubPath (right (8 + b)); p.lineTo (x, right (8 + b).y); p.lineTo (x, right (7 + target).y); p.lineTo (right (7 + target));
            g.setColour (theme::action.withAlpha (0.8f)); g.strokePath (p, juce::PathStrokeType (1.4f));
        }
    for (int m : { int (P::ToMain), int (P::ToDirect) }) if (reached[m]) wire (right (7 + m), { float (getWidth()) - 28, low / 2 }, theme::wave);

    const char* names[] = { "OSC A", "OSC B", "OSC C", "SUB", "NOISE", "FILTER 1", "FILTER 2", "MAIN", "BUS 1", "BUS 2", "DIRECT" };
    for (int i = 0; i < 11; ++i)
    {
        const bool lit = i < 5 ? on (P::sourceOn (i)) : i < 7 ? f[i - 5] : reached[i - 7];
        g.setColour (lit ? theme::wave : theme::well); g.fillRoundedRectangle (box (i), 3);
        g.setColour (lit ? theme::wave : theme::line); g.drawRoundedRectangle (box (i), 3, 1);
        g.setColour (lit ? theme::background : theme::dim);
        g.setFont (theme::label (i < 7 ? 10.5f : 9.0f, lit));
        g.drawText (names[i], box (i), Justification::centred, false);
    }
    g.setColour (theme::dim);
    g.setFont (theme::label (10.5f));
    g.drawText ("OUT", getWidth() - 26, 0, 26, getHeight(), Justification::centredLeft, false);
    if (f[0] && f[1]) g.drawText (series ? "series" : "parallel", juce::Rectangle<float> (box (5).getRight(), box (5).getBottom() + 1, box (6).getX() - box (5).getRight(), 13), Justification::centred, false);
}

OscPage::OscPage (Ui& ui) : sub (ui), noise (ui), filter1 (ui, 0), filter2 (ui, 1), path (ui)
{
    for (int i = 0; i < P::numOscs; ++i) addAndMakeVisible (oscs.add (new OscPanel (ui, i, [this, i] { choose (i); })));
    for (juce::Component* c : { (juce::Component*) &sub, (juce::Component*) &noise, (juce::Component*) &filter1, (juce::Component*) &filter2, (juce::Component*) &path }) addAndMakeVisible (c);
    choose (0);
}
void OscPage::choose (int i) { chosen = i; for (int k = 0; k < oscs.size(); ++k) oscs[k]->setExpanded (k == i); resized(); }
void OscPage::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft (120);
    r.removeFromLeft (8);
    sub.setBounds (left.removeFromTop (190)); left.removeFromTop (8);
    noise.setBounds (left);
    auto right = r.removeFromRight (336);
    r.removeFromRight (8);
    filter1.setBounds (right.removeFromTop ((right.getHeight() - 8) / 2)); right.removeFromTop (8);
    filter2.setBounds (right);
    path.setBounds (r.removeFromBottom (60)); r.removeFromBottom (8);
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
          square (u, l), type (u, P::lfo (l, P::LfoType), {}, "what the LFO reads: a drawn curve, a path in a square, two kinds of chaos, or random steps"),
          tabX (u, Source::Lfo1 + l, "X"), tabY (u, Source::LfoY1 + l, "Y"), hand ("HAND", [this] { square.freehand = hand.selected = ! hand.selected; hand.repaint(); square.repaint(); }, "The next stroke draws the whole path"),
          mode (u, P::lfo (l, P::LfoMode), "TRIGGER"), division (u, P::lfo (l, P::LfoDivision), "RATE"), direction (u, P::lfo (l, P::LfoDirection), "DIRECTION"),
          sync (u, P::lfo (l, P::LfoSync), "BPM", "rate in subdivisions of the beat"), triplet (u, P::lfo (l, P::LfoTriplet), "TRIP"), dotted (u, P::lfo (l, P::LfoDotted), "DOT"),
          ten (u, P::lfo (l, P::LfoTimesTen), "x10", "ten times faster, up to 1000 Hz"), host (u, P::lfo (l, P::LfoHost), "ANCHOR", "stays aligned with the song position"),
          mono (u, P::lfo (l, P::LfoMono), "MONO", "one LFO shared by all the voices"), swings (u, P::lfo (l, P::LfoSwing), "SWING", "follows the general swing, as the notes do"),
          rate (u, P::lfo (l, P::LfoRate), "RATE"), phase (u, P::lfo (l, P::LfoPhase), "PHASE"), rise (u, P::lfo (l, P::LfoRise), "RISE", "time to reach full depth"),
          delay (u, P::lfo (l, P::LfoDelay), "DELAY"), smooth (u, P::lfo (l, P::LfoSmooth), "SMOOTH"), menu ("SHAPES", [this] { square.isVisible() ? square.showMenu (menu) : editor.showMenu (menu); }, "Library of shapes"),
          snap ("SNAP", [this] { editor.snap = snap.selected = ! snap.selected; snap.repaint(); }, "Points stick to the grid. Alt does the opposite while dragging")
    {
        editor.colour = sourceColour (Source::Lfo1 + l);
        editor.position = [&u, l] { return u.countFrom (Source::Lfo1 + l) > 0 ? u.p.engine.shownLfoPosition (l) : -1.0f; };
        for (juce::Component* c : { (juce::Component*) &editor, (juce::Component*) &mode, (juce::Component*) &division, (juce::Component*) &direction, (juce::Component*) &sync, (juce::Component*) &triplet, (juce::Component*) &dotted,
                                    (juce::Component*) &ten, (juce::Component*) &host, (juce::Component*) &mono, (juce::Component*) &swings, (juce::Component*) &rate, (juce::Component*) &phase, (juce::Component*) &rise, (juce::Component*) &delay, (juce::Component*) &smooth,
                                    (juce::Component*) &menu, (juce::Component*) &snap, (juce::Component*) &type }) addAndMakeVisible (c);
        for (juce::Component* c : { (juce::Component*) &square, (juce::Component*) &tabX, (juce::Component*) &tabY, (juce::Component*) &hand }) addChildComponent (c);
        hand.colour = editor.colour;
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
        if (const auto& q = ui.p.parameter (P::lfo (index, P::LfoType)); int (q.info().toReal (q.getValue()) + 0.5f) != kind)
        {
            kind = int (q.info().toReal (q.getValue()) + 0.5f);
            const bool two = kind != LfoKind::Drawn, path = kind == LfoKind::Path;
            square.kind = kind;
            editor.setVisible (! two); snap.setVisible (! two);
            for (auto* t : tools) t->setVisible (! two);
            for (auto* b : grids) b->setVisible (! two);
            square.setVisible (two); tabX.setVisible (two); tabY.setVisible (two); hand.setVisible (path); menu.setVisible (! two || path);
        }
        division.setVisible (s); triplet.setVisible (s); dotted.setVisible (s);
        rate.setVisible (! s); ten.setVisible (! s); swings.setVisible (s);
        host.setEnabled (free);
        if (const bool env = ui.p.parameter (P::lfo (index, P::LfoMode)).getValue() > 0.75f; env != editor.canLoop) { editor.canLoop = env; editor.repaint(); }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto right = r.removeFromRight (330);
        r.removeFromRight (6);
        auto bar = r.removeFromTop (20);
        type.setBounds (bar.removeFromLeft (104)); bar.removeFromLeft (8);
        auto two = bar;
        tabX.setBounds (two.removeFromLeft (46)); two.removeFromLeft (3); tabY.setBounds (two.removeFromLeft (46)); two.removeFromLeft (8); hand.setBounds (two.removeFromLeft (52));
        for (auto* t : tools) { t->setBounds (bar.removeFromLeft (42)); bar.removeFromLeft (3); }
        bar.removeFromLeft (8);
        snap.setBounds (bar.removeFromLeft (46)); bar.removeFromLeft (3);
        for (auto* b : grids) { b->setBounds (bar.removeFromLeft (40)); bar.removeFromLeft (3); }
        menu.setBounds (bar.removeFromRight (64));
        r.removeFromTop (4);
        editor.setBounds (r); square.setBounds (r);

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
        smooth.setBounds (right.removeFromLeft (w)); swings.setBounds (right.withSizeKeepingCentre (std::min (64, w), 20)); rate.setBounds (right.removeFromLeft (w));
    }
    int index, kind = -1;
    ShapeEditor editor;
    SquareView square;
    Choice type;
    ModTab tabX, tabY;
    Push hand;
    Choice mode, division, direction;
    Switch sync, triplet, dotted, ten, host, mono, swings;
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
                    module::paste (ui.p, module::Lfo1 + k, module::copy (ui.p, module::Lfo1 + i), false);
                    choose (Source::Lfo1 + k);
                }
        };
        t->setTooltip (t->getTooltip() + ". With Alt, drop it on another LFO to copy it there");
    }
    for (int i = 0; i < tabs.size(); ++i)
    {
        tabs[i]->menu = [this, i] { moduleMenu (ui, module::Env1 + i, *tabs[i]); };
        addAndMakeVisible (tabs[i]);
    }
    const std::pair<int, const char*> small[] = { { Source::Velocity, "VEL" }, { Source::NoteNumber, "KEY" }, { Source::ModWheel, "MOD" }, { Source::PitchBend, "BEND" }, { Source::ChannelPressure, "AT" },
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
    auto small = bar.removeFromRight (376);
    const int w = (bar.getWidth() - 10) / (P::numEnvs + visibleLfos);
    for (int i = 0; i < tabs.size(); ++i)
    {
        const bool shown = i < P::numEnvs + visibleLfos;
        tabs[i]->setVisible (shown);
        if (shown) tabs[i]->setBounds (bar.removeFromLeft (w).withTrimmedRight (3));
    }
    for (auto* t : others) t->setBounds (small.removeFromLeft (25 + juce::roundToInt (6.3f * float (t->shortName().length()))).withTrimmedRight (3));
    r.removeFromTop (6);
    if (pane) pane->setBounds (r);
}

// --- Voices and keyboard
RangeBar::RangeBar (Ui& u, int low, int high, const juce::String& title) : Live (u), params { low, high }
{
    setWantsKeyboardFocus (true); setTitle (title);
    setTooltip (title + ". Drag an end, double-click it to type; arrows: the low end, with Shift the high one");
}
void RangeBar::tick()
{
    const float a = ui.p.parameter (params[0]).getValue(), b = ui.p.parameter (params[1]).getValue();
    if (juce::exactlyEqual (a, shown[0]) && juce::exactlyEqual (b, shown[1])) return;
    shown[0] = a; shown[1] = b; repaint();
}
void RangeBar::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (theme::well); g.fillRoundedRectangle (r, 2);
    const float a = r.getX() + shown[0] * r.getWidth(), b = r.getX() + shown[1] * r.getWidth();
    if (b >= a) { g.setColour (theme::wave.withAlpha (0.28f)); g.fillRect (a, r.getY(), std::max (2.0f, b - a), r.getHeight()); }
    g.setColour (hasKeyboardFocus (false) ? theme::action : theme::wave);
    for (float x : { a, b }) g.fillRect (juce::jlimit (r.getX(), r.getRight() - 2, x - 1), r.getY(), 2.0f, r.getHeight());
    g.setColour (theme::text); g.setFont (theme::value (10.5f));
    for (int i = 0; i < 2; ++i) g.drawText (ui.p.parameter (params[i]).getCurrentValueAsText(), getLocalBounds().reduced (6, 0), i ? Justification::centredRight : Justification::centredLeft);
}
void RangeBar::put (float v) { if (held >= 0) { ui.p.parameter (params[held]).change (juce::jlimit (0.0f, 1.0f, v)); tick(); } }
void RangeBar::mouseDown (const juce::MouseEvent& e)
{
    const float x = float (e.x) / float (std::max (1, getWidth())), a = std::fabs (x - shown[0]), b = std::fabs (x - shown[1]);
    held = juce::exactlyEqual (a, b) ? (x > shown[0] ? 1 : 0) : a < b ? 0 : 1;
    if (e.mods.isPopupMenu()) { parameterMenu (ui, params[held], *this); held = -1; return; }
    gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { params[held] });
}
void RangeBar::mouseDrag (const juce::MouseEvent& e) { if (gesture) put (float (e.x) / float (std::max (1, getWidth()))); }
void RangeBar::mouseUp (const juce::MouseEvent&) { gesture.reset(); }
void RangeBar::mouseDoubleClick (const juce::MouseEvent&) { gesture.reset(); if (held >= 0) ui.typeValue (params[held], *this, getLocalBounds()); }
bool RangeBar::keyPressed (const juce::KeyPress& k)
{
    const int d = k.getKeyCode() == juce::KeyPress::rightKey ? 1 : k.getKeyCode() == juce::KeyPress::leftKey ? -1 : 0;
    if (d == 0) return false;
    held = k.getModifiers().isShiftDown() ? 1 : 0;
    const Gesture g (ui, { params[held] });
    put (ui.p.parameter (params[held]).getValue() + float (d) / 127);
    return true;
}
std::unique_ptr<juce::AccessibilityHandler> RangeBar::createAccessibilityHandler()
{
    struct Value final : juce::AccessibilityTextValueInterface
    {
        explicit Value (RangeBar& b) : bar (b) {}
        bool isReadOnly() const override { return true; }
        juce::String getCurrentValueAsString() const override { return bar.ui.p.parameter (bar.params[0]).getCurrentValueAsText() + " to " + bar.ui.p.parameter (bar.params[1]).getCurrentValueAsText(); }
        void setValueAsString (const juce::String&) override {}
        RangeBar& bar;
    };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions(), juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
}

VoicePanel::VoicePanel (Ui& u)
    : ui (u), mono (u, P::Mono, "MONO"), legato (u, P::Legato, "LEGATO", "tied notes do not restart the envelopes"), always (u, P::PortaAlways, "ALWAYS", "glides even between separate notes"),
      scaled (u, P::PortaScaled, "SCALED", "the glide lasts longer for wider intervals"), time (u, P::PortaTime, "PORTA"), curve (u, P::PortaCurve, "CURVE"), voices (u, P::Polyphony, "POLY"),
      transpose (u, P::Transpose, "TRANSP", "all the notes received, in semitones"), swing (u, P::SwingAmount, "SWING", "the second of two steps comes late: arpeggiator, clips and LFOs that follow it"),
      root (u, P::ScaleRoot, {}, "root of the scale"), scale (u, P::ScaleKind, {}, "notes out of the scale go to the nearest one"), unit (u, P::SwingUnit, {}, "the steps that the swing moves"),
      in (u, P::ScaleIn, "IN", "the notes received are put in the scale"), out (u, P::ScaleOut, "OUT", "what the arpeggiator and the clips play is put in the scale"),
      keys (u.p.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    for (juce::Component* c : { (juce::Component*) &mono, (juce::Component*) &legato, (juce::Component*) &always, (juce::Component*) &scaled, (juce::Component*) &time, (juce::Component*) &curve, (juce::Component*) &voices, (juce::Component*) &transpose, (juce::Component*) &swing, (juce::Component*) &root, (juce::Component*) &scale, (juce::Component*) &unit, (juce::Component*) &in, (juce::Component*) &out, (juce::Component*) &keys }) addAndMakeVisible (c);
    keys.setKeyWidth (17);
    keys.setLowestVisibleKey (24);
    keys.setScrollButtonsVisible (true);
    for (auto* c : keys.getChildren()) if (auto* b = dynamic_cast<juce::Button*> (c)) b->setTitle (keys.getIndexOfChildComponent (b) == 0 ? "Lower keys" : "Higher keys");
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
    transpose.setBounds (r.removeFromLeft (54));
    auto s = r.removeFromLeft (170).reduced (0, 5);
    auto high = s.removeFromTop (s.getHeight() / 2);
    root.setBounds (high.removeFromLeft (46).reduced (0, 1)); scale.setBounds (high.withTrimmedLeft (4).reduced (0, 1));
    in.setBounds (s.removeFromLeft (46).reduced (0, 1)); s.removeFromLeft (4); out.setBounds (s.removeFromLeft (52).reduced (0, 1)); unit.setBounds (s.withTrimmedLeft (4).reduced (0, 1));
    swing.setBounds (r.removeFromLeft (54));
    r.removeFromLeft (6);
    keys.setBounds (r);
}

// --- Matrix
static void sourceMenu (Ui& ui, juce::Component& at, int now, std::function<void (int)> chosen)
{
    juce::PopupMenu m, audio;
    m.addItem ("None", true, now == 0, [chosen] { chosen (0); });
    for (int s = 1; s < Source::Count; ++s) if (sourceInfo (s).available) (sourceInfo (s).audio ? audio : m).addItem (sourceInfo (s).name, true, s == now, [chosen, s] { chosen (s); });
    if (audio.getNumItems() > 0) m.addSubMenu ("Audio", audio);
    ui.showMenu (m, at);
}
static void destinationMenu (Ui& ui, juce::Component& at, int now, std::function<void (int)> chosen)
{
    // Grouped by the first words of the names: "Osc A", "LFO 3", "Env 1"...
    juce::PopupMenu m;
    std::vector<std::pair<juce::String, juce::PopupMenu>> groups;
    for (int i = 0; i < P::Count; ++i)
    {
        const auto& q = ui.p.parameter (i);
        if (! q.info().modulatable || ! q.used()) continue;
        const juce::String name (q.getName (200));
        const auto words = juce::StringArray::fromTokens (name, " ", "");
        const juce::String group = P::isMatrix (i) ? "Matrix" : P::isMacro (i) ? "Macros" : i < P::GlobalCount ? "Global" : P::isFx (i) ? words[0] + " " + words[1] + " " + words[2] : words[0] + (words[1].length() < 3 ? " " + words[1] : juce::String());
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
        ui.showPopup (std::move (e), ui.root.getLocalArea (this, (second ? auxCurve : curve).getBounds()));
    }
    void refresh()
    {
        const auto& r = route();
        on.setButtonText (juce::String (line + 1)); on.selected = r.used() && r.on; on.colour = sourceColour (r.source);
        source.setButtonText (r.source ? sourceInfo (r.source).name : "-");
        dest.setButtonText (r.dest >= 0 ? ui.p.parameter (r.dest).getName (200) : juce::String ("-"));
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
        gesture.reset(); moving = false;
        if (bar().contains (e.getPosition()))
        {
            if (e.mods.isPopupMenu()) { parameterMenu (ui, P::matrix (line), *this); return; }
            if (e.mods.isCommandDown()) { ui.p.setParam (P::matrix (line), 0.5f); return; }
            from = ui.p.parameter (P::matrix (line)).getValue();
            gesture = std::make_unique<Gesture> (ui, std::initializer_list<int> { P::matrix (line) });
        }
        else moving = e.x < 20;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (gesture) ui.p.parameter (P::matrix (line)).change (juce::jlimit (0.0f, 1.0f, from + float (e.getDistanceFromDragStartX()) / float (bar().getWidth()) * (e.mods.isShiftDown() ? 0.1f : 1.0f)));
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        gesture.reset();
        if (moving) if (const int to = juce::jlimit (0, P::numRoutes - 1, (getY() + e.y) / getHeight()); to != line) ui.p.moveRoute (line, to);
        moving = false;
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! bar().contains (e.getPosition())) return;
        ui.typeValue (P::matrix (line), *this, bar().withTrimmedLeft (100));
    }
    int line, version = -1;
    float amount = -1, level = 0, from = 0;
    bool moving = false, highlighted = false;
    Push on, source, curve, polarity, dest, aux, auxCurve, invert, remove;
    std::unique_ptr<Gesture> gesture;
};

MatrixPage::MatrixPage (Ui& u) : ui (u)
{
    for (int i = 0; i < P::numRoutes; ++i) list.addAndMakeVisible (rows.add (new Row (u, i)));
    view.setTitle ("Lines of the matrix"); view.setViewedComponent (&list, false);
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
    : Live (u), quality (u, P::Quality, "OVERSAMPLING", "more is cleaner and costs more"), offline (u, P::OfflineQuality, "WHEN EXPORTING", "oversampling used when the host renders faster than real time"),
      steal (u, P::StealPriority, "VOICE STEALING", "which note stops when there are too many"), same (u, P::SameNote, "ONE VOICE PER NOTE", "playing a note again replaces it"),
      velocity (u, [&u] { return u.patch().velocity; }, [&u] (const Shape& s) { u.p.edit ([&] (Patch& p) { p.velocity = s; }); }),
      note (u, [&u] { return u.patch().note; }, [&u] (const Shape& s) { u.p.edit ([&] (Patch& p) { p.note = s; }); }),
      prefs ("PREFERENCES...", [this] { showPreferences(); }, "The same for every instance: window, displays, tooltips, wheel of the mouse, folder of your sounds"),
      file ("EQUAL", [this] { showTunings(); }, "Tuning of the project: a Scala file (.scl), with its keyboard mapping (.kbm)"),
      a4 (u, P::A4, "A4", "frequency of the reference"), mts (u, P::MtsEsp, "MTS-ESP", "follows the tuning that a program shares with the whole session, unless a file is loaded here"), noteOn (u, P::MtsNoteOn, "NOTE-ON ONLY", "the notes that already sound keep the tuning they began with"),
      mpe (u, P::Mpe, "MPE", "each note has its own channel, with its own bend, pressure and vertical axis"), mpeBend (u, P::MpeBend, "BEND", "range of the bend of each note; the one of your controller")
{
    for (juce::Component* c : { (juce::Component*) &quality, (juce::Component*) &offline, (juce::Component*) &steal, (juce::Component*) &same, (juce::Component*) &velocity, (juce::Component*) &note }) addAndMakeVisible (c);
    velocity.colour = sourceColour (Source::Velocity); velocity.setTitle ("Velocity curve");
    note.colour = sourceColour (Source::NoteNumber); note.setTitle ("Note curve");
    const auto add = [&] (int p, const char* c, const char* h = "") { addAndMakeVisible (knobs.add (new Floater (u, p, c, h))); };
    add (P::Polyphony, "POLYPHONY"); add (P::MainTuning, "TUNING"); add (P::Amp, "AMP", "level of the voices, before the effects"); add (P::BendUp, "BEND UP"); add (P::BendDown, "BEND DOWN");
    for (int z : { 75, 100, 125, 150, 200 })
        addAndMakeVisible (zooms.add (new Push (juce::String (z) + " %", [this, z]
        {
            if (auto* e = findParentComponentOfClass<juce::AudioProcessorEditor>()) e->setSize (1200 * z / 100, 760 * z / 100);
        }, "Size of the window")));
    static constexpr const char* helps[] = { "place from left to right", "tuning", "added to the cutoff of both filters", "all the envelopes: twice or four times longer or shorter" };
    for (int s = 0; s < P::maxVarySteps; ++s)
    {
        addAndMakeVisible (steps.add (new Push (juce::String (s + 1), [this, s] { ui.p.setParam (P::VarySteps, float (s) / float (P::maxVarySteps - 1)); }, "Length of the cycle: each note takes the next step")));
        steps.getLast()->colour = theme::wave;
        for (int i = 0; i < P::VaryParams; ++i) addAndMakeVisible (variation.add (new Floater (u, P::vary (s, i), {}, helps[i])));
    }
    for (int z = 0; z <= P::numOscs; ++z)
    {
        const bool a = z == P::numOscs;
        const auto of = a ? juce::String ("the arpeggiator") : "oscillator " + juce::String::charToString (juce::juce_wchar ('A' + z));
        addAndMakeVisible (zones.add (new RangeBar (u, a ? int (P::ArpKeyLow) : P::zone (z, P::ZoneKeyLow), a ? int (P::ArpKeyHigh) : P::zone (z, P::ZoneKeyHigh), "Keys of " + of)));
        addAndMakeVisible (zones.add (new RangeBar (u, a ? int (P::ArpVelLow) : P::zone (z, P::ZoneVelLow), a ? int (P::ArpVelHigh) : P::zone (z, P::ZoneVelHigh), "Velocities of " + of)));
    }
    for (juce::Component* c : { (juce::Component*) &prefs, (juce::Component*) &file, (juce::Component*) &a4, (juce::Component*) &mts, (juce::Component*) &noteOn, (juce::Component*) &mpe, (juce::Component*) &mpeBend }) addAndMakeVisible (c);
}
GlobalPage::~GlobalPage() = default;
void GlobalPage::showTunings()
{
    juce::PopupMenu m;
    const auto now = ui.patch().tuning;
    m.addItem ("Equal temperament", true, now == nullptr, [this] { ui.p.edit ([] (Patch& p) { p.tuning = nullptr; }); });
    m.addSeparator();
    const auto put = [this] (std::string name, std::string scl, std::string kbm)
    {
        std::string why;
        const auto t = Tuning::make (name, scl, kbm, why);
        if (! t) { tell (ui, "This tuning cannot be read: " + juce::String::fromUTF8 (why.c_str()), file); return; }
        ui.p.edit ([&] (Patch& p) { p.tuning = t; });
    };
    const auto pick = [this, put, now] (bool keys, juce::File f)
    {
        if (f.getSize() > juce::int64 (Tuning::longest)) { tell (ui, "\"" + f.getFileName() + "\" is too large to be a tuning", file); return; }
        const auto text = f.loadFileAsString().toStdString(), name = f.getFileNameWithoutExtension().toStdString();
        if (keys) put (now && ! now->scale.empty() ? now->name : name, now ? now->scale : std::string(), text);
        else put (name, text, now ? now->keys : std::string());
    };
    const auto folder = state::userFolder().getChildFile ("Tunings");
    for (bool keys : { false, true })
    {
        juce::PopupMenu mine;
        for (const auto& f : state::filesOf (folder, keys ? "*.kbm" : "*.scl")) mine.addItem (f.getFileNameWithoutExtension(), [pick, f, keys] { pick (keys, f); });
        if (mine.getNumItems() > 0) m.addSubMenu (keys ? "Your keyboard mappings" : "Your scales", mine);
        m.addItem (keys ? "Load a keyboard mapping (.kbm)..." : "Load a scale (.scl)...", [this, pick, keys, folder]
        {
            chooser = std::make_unique<juce::FileChooser> (keys ? "Load a keyboard mapping" : "Load a scale", folder, keys ? "*.kbm" : "*.scl");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [pick, keys] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) pick (keys, c.getResult()); });
        });
    }
    m.addItem ("Keep the scale, usual keys", now && ! now->keys.empty() && ! now->scale.empty(), false, [put, now] { put (now->name, now->scale, {}); });
    ui.showMenu (m, file);
}
void GlobalPage::showPreferences()
{
    juce::PopupMenu m, size;
    const auto p = ui.prefs;
    const auto item = [&] (juce::PopupMenu& to, const juce::String& name, bool on, std::function<void (state::Preferences&)> f) { to.addItem (name, true, on, [this, f] { auto n = ui.prefs; f (n); ui.setPrefs (n, prefs); }); };
    for (int z : { 75, 100, 125, 150, 200 }) item (size, juce::String (z) + " %", (p.width > 0 ? p.width : 1200) == 12 * z, [z] (auto& n) { n.width = 12 * z; });
    m.addSubMenu ("Size of a new window", size);
    item (m, "Tables in 3D", p.relief, [] (auto& n) { n.relief ^= true; }); // the open window follows: OscPanel::tick
    item (m, "Tooltips", p.tips, [] (auto& n) { n.tips ^= true; });
    item (m, "Fewer animations", p.calm, [] (auto& n) { n.calm ^= true; });
    m.addSeparator();
    item (m, "The wheel turns the controls", p.wheel, [] (auto& n) { n.wheel ^= true; });
    item (m, "The wheel turns them the other way", p.wheelInverted, [] (auto& n) { n.wheelInverted ^= true; });
    m.addSeparator();
    m.addSectionHeader ("Your sounds: " + state::userFolder().getFullPathName());
    m.addItem ("Use another folder...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Folder of your presets, tables and recordings", state::userFolder());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c) { if (c.getResult().isDirectory()) { auto n = ui.prefs; n.content = c.getResult().getFullPathName(); ui.setPrefs (n, prefs); } });
    });
    item (m, "Use the usual folder", p.content.isEmpty(), [] (auto& n) { n.content = {}; });
    ui.showMenu (m, prefs);
}
void GlobalPage::tick()
{
    // The file of the project, otherwise what the session shares.
    const auto& t = ui.patch().tuning;
    const auto said = t ? juce::String::fromUTF8 (t->name.c_str()) : ui.p.parameter (P::MtsEsp).getValue() > 0.5f && ui.p.mts.connected() ? "MTS-ESP: " + juce::String::fromUTF8 (ui.p.mts.name().c_str()) : juce::String ("EQUAL TEMPERAMENT");
    if (said != file.getButtonText()) file.setButtonText (said);
    const auto& q = ui.p.parameter (P::VarySteps);
    const int n = juce::roundToInt (q.info().toReal (q.getValue()));
    if (n == shownSteps) return;
    shownSteps = n;
    for (int s = 0; s < steps.size(); ++s)
    {
        steps[s]->selected = s < n; steps[s]->repaint();
        for (int i = 0; i < P::VaryParams; ++i) { auto* v = variation[s * P::VaryParams + i]; v->setEnabled (s < n); v->repaint(); }
    }
}
void GlobalPage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    drawPanel (g, r.removeFromLeft (380), "VOICES"); r.removeFromLeft (8);
    drawPanel (g, r.removeFromLeft (390).withTrimmedBottom (tuningBox.getHeight() + 8), "VELOCITY AND NOTE CURVES"); r.removeFromLeft (8);
    drawPanel (g, tuningBox, "TUNING AND MPE OF THE PROJECT");
    drawPanel (g, r.removeFromTop (96), "WINDOW"); r.removeFromTop (8);
    drawPanel (g, r, "VARIATION BY VOICE");
    g.setColour (theme::dim);
    g.setFont (theme::label (11));
    g.drawText ("Velocity", velocity.getX(), velocity.getY() - 16, 100, 14, Justification::centredLeft);
    static constexpr const char* rows[] = { "Pan", "Tune", "Cutoff", "Envelope time" };
    for (int i = 0; i < P::VaryParams; ++i) g.drawText (rows[i], variation[i]->getX() + 3, variation[i]->getY() - 13, 140, 13, Justification::centredLeft);
    g.drawText ("Note", note.getX(), note.getY() - 16, 100, 14, Justification::centredLeft);
    g.drawText ("Plays with these keys", zones[0]->getX(), zones[0]->getY() - 16, 200, 14, Justification::centredLeft);
    g.drawText ("and these velocities", zones[1]->getX(), zones[1]->getY() - 16, 140, 14, Justification::centredLeft);
    static constexpr const char* who[] = { "A", "B", "C", "ARP" };
    for (int z = 0; z < zones.size() / 2; ++z) g.drawText (who[z], 10, zones[z * 2]->getY(), 28, zones[z * 2]->getHeight(), Justification::centredLeft);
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
    a.removeFromTop (20);
    for (int z = 0; z < zones.size() / 2; ++z)
    {
        auto line = a.removeFromTop (19).withTrimmedLeft (34).withTrimmedBottom (2);
        zones[z * 2]->setBounds (line.removeFromLeft (200)); zones[z * 2 + 1]->setBounds (line.withTrimmedLeft (6));
    }
    auto column = r.removeFromLeft (390); r.removeFromLeft (8);
    tuningBox = column.removeFromBottom (92); column.removeFromBottom (8);
    auto b = column.withTrimmedTop (44).reduced (10, 6);
    const int h = (b.getHeight() - 24) / 2;
    velocity.setBounds (b.removeFromTop (h)); b.removeFromTop (24); note.setBounds (b);
    auto w = r.withTrimmedTop (104 + 26).reduced (10, 4);
    const int cell = w.getWidth() / P::maxVarySteps;
    auto heads = w.removeFromTop (22);
    for (auto* s : steps) s->setBounds (heads.removeFromLeft (cell).reduced (2, 0));
    for (int i = 0; i < P::VaryParams; ++i)
    {
        auto line = w.removeFromTop ((w.getHeight()) / (P::VaryParams - i));
        line.removeFromTop (14);
        for (int s = 0; s < P::maxVarySteps; ++s) variation[s * P::VaryParams + i]->setBounds (line.removeFromLeft (cell));
    }
    auto c = r.withTrimmedTop (26).reduced (10, 2);
    auto z = c.removeFromTop (26);
    for (auto* p : zooms) { p->setBounds (z.removeFromLeft (62)); z.removeFromLeft (6); }
    c.removeFromTop (8);
    prefs.setBounds (c.removeFromTop (26).withWidth (150));
    auto t = tuningBox.withTrimmedTop (24).reduced (10, 4);
    a4.setBounds (t.removeFromLeft (54)); t.removeFromLeft (6);
    auto m = t.removeFromRight (128); t.removeFromRight (10);
    mpeBend.setBounds (m.removeFromRight (60)); mpe.setBounds (m.removeFromLeft (58).withSizeKeepingCentre (58, 24));
    file.setBounds (t.removeFromTop (24)); t.removeFromTop (6);
    auto line = t.removeFromTop (24); mts.setBounds (line.removeFromLeft (70)); noteOn.setBounds (line.withTrimmedLeft (4));
}
}
