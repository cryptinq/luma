#include "ui/Browser.h"
#include "plugin/Mix.h"
#include "state/State.h"

namespace luma
{
using juce::Justification;
static juce::String text (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
static const char* const usualCategories[] = { "Bass", "Lead", "Pad", "Pluck", "Keys", "Percussion", "Texture", "Sequence" };

// A column of names, one of which is chosen.
struct Browser::Rows final : juce::ListBoxModel
{
    Rows (juce::StringArray& s, std::function<void (int)> f) : names (s), choose (std::move (f)) {}
    int getNumRows() override { return names.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool on) override
    {
        if (! juce::isPositiveAndBelow (row, names.size())) return;
        if (on) { g.setColour (theme::line); g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (1), 3); }
        const auto& n = names[row];
        const int depth = juce::StringArray::fromTokens (n, "/", "").size() - 1;
        g.setColour (on ? theme::text : theme::dim); g.setFont (theme::label (12.5f, on));
        g.drawText (n.fromLastOccurrenceOf ("/", false, false), 8 + depth * 10, 0, w - 10 - depth * 10, h, Justification::centredLeft);
    }
    void selectedRowsChanged (int row) override { if (row >= 0) choose (row); }
    juce::String getNameForRow (int row) override { return names[row]; }
    juce::StringArray& names;
    std::function<void (int)> choose;
};
struct Browser::Lists final : juce::ListBoxModel
{
    explicit Lists (Browser& x) : b (x) {}
    int getNumRows() override { return b.count(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool on) override
    {
        if (row >= b.count()) return;
        const auto& e = b.entry (row);
        if (on) { g.setColour (theme::line); g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (1), 3); }
        juce::Path star;
        star.addStar ({ 13, float (h) / 2 }, 5, 2.6f, 6);
        g.setColour (e.favourite ? theme::action : theme::line.brighter (on ? 0.6f : 0.2f));
        if (e.favourite) g.fillPath (star); else g.strokePath (star, juce::PathStrokeType (1));
        g.setColour (theme::text); g.setFont (theme::label (13, on));
        g.drawText (e.name, 26, 0, w - 270, h, Justification::centredLeft);
        g.setColour (theme::dim); g.setFont (theme::label (12));
        g.drawText (text (e.about.category), w - 236, 0, 96, h, Justification::centredLeft);
        g.drawText (text (e.about.author), w - 136, 0, 130, h, Justification::centredLeft);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row >= b.count()) return;
        if (e.mods.isPopupMenu()) { b.entryMenu (row); return; }
        auto& x = b.all[size_t (b.shown[size_t (row)])];
        if (e.x > 24) { if (x.id == b.current && ! b.mixing) b.restartPreview(); return; }
        if (state::setFavourite (x.id, ! x.favourite)) x.favourite ^= true; else b.say ("The favourites could not be saved to " + state::userFolder().getFullPathName());
        b.list.repaintRow (row);
    }
    void selectedRowsChanged (int row) override { if (row >= 0 && ! b.quiet && row < b.count()) b.load (b.entry (row).id); }
    void returnKeyPressed (int) override { b.close(); }
    juce::String getNameForRow (int row) override { return row < b.count() ? b.entry (row).name : juce::String(); }
    juce::String getTooltipForRow (int row) override { return row < b.count() ? text (b.entry (row).about.notes) : juce::String(); }
    Browser& b;
};

Browser::Browser (Ui& u, std::function<void()> c)
    : Live (u), close (std::move (c)),
      play ("Play", [this] { togglePreview(); }, "Plays a phrase over and over with the present sound"),
      clipName ("", [this] { clipMenu(); }, "The phrase"),
      embed ("Content inside", [this] { embed.selected ^= true; embed.setButtonText (embed.selected ? "Content inside" : "Content named only"); }, "Your wavetables and noises go inside the preset, or are only named: then it is smaller, but needs them in your folder"),
      saveIt ("Save", [this] { if (! save (saveIt.getButtonText() == "Replace")) { saveIt.setButtonText ("Replace"); saveIt.repaint(); } }, "Writes the preset"),
      cancel ("Cancel", [this] { saving = false; arrange(); }, "Back to the list")
{
    setTitle ("Preset browser");
    setWantsKeyboardFocus (true);
    embed.selected = true;
    placeRows = std::make_unique<Rows> (places, [this] (int r) { if (! quiet) place (r == 0 ? "" : r == 1 ? "*" : places[r]); });
    categoryRows = std::make_unique<Rows> (categories, [this] (int r) { if (! quiet) category (r == 0 ? "" : categories[r]); });
    presetRows = std::make_unique<Lists> (*this);
    placeList.setModel (placeRows.get()); categoryList.setModel (categoryRows.get()); list.setModel (presetRows.get());
    placeList.setTitle ("Folders"); categoryList.setTitle ("Categories"); list.setTitle ("Presets");
    for (auto* l : { &placeList, &categoryList, &list }) { l->setRowHeight (22); l->setColour (juce::ListBox::backgroundColourId, theme::well); l->setColour (juce::ListBox::outlineColourId, theme::well); addAndMakeVisible (l); }

    const auto prepare = [this] (juce::TextEditor& t, const char* title, const char* empty)
    {
        t.setTitle (title); t.setTextToShowWhenEmpty (empty, theme::dim); t.setFont (theme::label (13)); t.setSelectAllWhenFocused (true); if (&t != &notes) t.setJustification (Justification::centredLeft);
        t.onEscapeKey = [this] { grabKeyboardFocus(); };
        addChildComponent (t);
    };
    prepare (field, "Search", "Search: a name, a tag, a word of the notes...   tag:dark   author:me   in:bass");
    field.setVisible (true);
    field.onTextChange = [this] { filter(); };
    field.onReturnKey = [this] { if (count() > 0) load (entry (0).id); };
    prepare (name, "Name", "Name"); prepare (kind, "Category", "Category: Bass, Lead, Pad..."); prepare (tags, "Tags", "Tags, separated by commas");
    prepare (author, "Author", "Author"); prepare (folder, "Folder", "Folder"); prepare (notes, "Notes", "Notes");
    for (auto* t : { &field, &name, &kind, &tags, &author, &folder }) t->setJustification (Justification::centredLeft);
    notes.setMultiLine (true); notes.setReturnKeyStartsNewLine (true); notes.setSelectAllWhenFocused (false);
    for (auto* t : { &name, &folder }) t->onTextChange = [this] { saveIt.setButtonText ("Save"); };

    const auto add = [this] (const char* n, std::function<void()> f, const char* h) { addAndMakeVisible (buttons.add (new Push (n, std::move (f), h))); };
    add ("Random", [this] { random(); }, "A new sound, made from several presets of the list. Locked modules stay");
    add ("Vary", [this] { vary(); }, "The present sound, a little different. Locked modules stay");
    add ("Hybrid", [this] { hybrid(); }, "Mixes the present sound with the next preset you choose. Locked modules stay");
    add ("Revert", [this] { revert(); }, "Back to the sound that was there when the browser opened");
    add ("Save...", [this] { saveForm(); }, "Saves the present sound as a preset of yours");
    add ("Import...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Import presets or packs", juce::File::getSpecialLocation (juce::File::userHomeDirectory), juce::String (state::presetFiles) + ";*.zip");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [this] (const juce::FileChooser& x) { if (! x.getResults().isEmpty()) importFiles (x.getResults()); });
    }, "Presets or packs. They can also be dropped here");
    add ("Export...", [this] { exportMenu(); }, "Writes a pack: presets of yours in one file, with all they need");
    add ("Close", [this] { close(); }, "Back to the sound (Escape)");
    buttons.getLast()->colour = theme::wave;
    for (juce::Component* x : { (juce::Component*) &play, (juce::Component*) &clipName }) addAndMakeVisible (x);
    for (juce::Component* x : { (juce::Component*) &embed, (juce::Component*) &saveIt, (juce::Component*) &cancel }) addChildComponent (x);
}
Browser::~Browser() { stopPreview(); }

void Browser::open()
{
    before = std::make_shared<Sound> (ui.p.sound());
    saving = false; arm (false);
    say ({});
    rescan();
    arrange();
    tick();
}
void Browser::visibilityChanged()
{
    if (isVisible()) return;
    arm (false);
    stopPreview();
    play.setButtonText ("Play"); play.selected = false;
}
void Browser::rescan()
{
    ++working; ++scanning;
    const auto done = [self = juce::Component::SafePointer<Browser> (this)] { if (self) { --self->working; --self->scanning; self->pending = 0; } };
    ui.inBackground ([self = juce::Component::SafePointer<Browser> (this)]() -> std::function<void()>
    {
        auto found = std::make_shared<std::vector<state::Entry>> (state::scan());
        return [found, self]
        {
            if (! self) return;
            --self->working; --self->scanning;
            self->all = std::move (*found);
            self->scanned = true;
            self->version = -1;
            self->tick();
            self->filter();
            if (const int by = std::exchange (self->pending, 0)) self->step (by); // asked for before the list was there
        };
    }, done);
}

// --- What is shown
void Browser::search (const juce::String& s) { field.setText (s, false); filter(); }
void Browser::place (const juce::String& f) { inPlace = f; filter(); }
void Browser::category (const juce::String& c) { inCategory = c; filter(); }
void Browser::filter()
{
    juce::StringArray folders, kinds;
    for (auto& e : all)
    {
        // A folder brings those that hold it.
        for (auto f = e.folder; f.isNotEmpty(); f = f.contains ("/") ? f.upToLastOccurrenceOf ("/", false, false) : juce::String()) folders.addIfNotAlreadyThere (f);
        if (const auto c = text (e.about.category); c.isNotEmpty()) kinds.addIfNotAlreadyThere (c);
    }
    folders.removeString (LUMA_NAME); folders.sortNatural(); kinds.sortNatural();
    places = { "All", "Favourites", LUMA_NAME }; places.addArray (folders);
    categories = { "All" }; categories.addArray (kinds);
    if (inPlace != "*" && ! places.contains (inPlace)) inPlace = {};
    if (! categories.contains (inCategory)) inCategory = {};

    const auto words = field.getText().toLowerCase();
    shown.clear();
    for (size_t i = 0; i < all.size(); ++i)
    {
        const auto& e = all[i];
        if (inPlace == "*" ? ! e.favourite : inPlace.isNotEmpty() && e.folder != inPlace && ! e.folder.startsWith (inPlace + "/")) continue;
        if (inCategory.isNotEmpty() && text (e.about.category) != inCategory) continue;
        if (state::matches (e, words)) shown.push_back (int (i));
    }
    const juce::ScopedValueSetter<bool> q (quiet, true);
    for (auto* l : { &placeList, &categoryList, &list }) l->updateContent();
    placeList.selectRow (inPlace == "*" ? 1 : inPlace.isEmpty() ? 0 : places.indexOf (inPlace)); categoryList.selectRow (inCategory.isEmpty() ? 0 : categories.indexOf (inCategory));
    if (const int r = currentRow(); r >= 0) list.selectRow (r); else list.deselectAllRows();
    for (auto* l : { &placeList, &categoryList, &list }) l->repaint();
    repaint();
}
int Browser::currentRow() const
{
    for (int r = 0; r < count(); ++r) if (entry (r).id == current) return r;
    return -1;
}
void Browser::tick()
{
    // The sound may also come from the project, or from a step of undo.
    if (version == ui.p.version() || (scanning > 0 && current.isNotEmpty())) return; // a preset just saved is not in the list yet
    version = ui.p.version();
    const auto n = text (ui.patch().name);
    const auto* now = [&]() -> const state::Entry* { for (auto& e : all) if (e.id == current) return &e; return nullptr; }();
    if (now == nullptr || now->name != n)
    {
        current = {};
        for (auto& e : all) if (e.name == n) { current = e.id; break; }
        const juce::ScopedValueSetter<bool> q (quiet, true);
        if (const int r = currentRow(); r >= 0) list.selectRow (r); else list.deselectAllRows();
    }
    if (isVisible()) arrange();
}

// --- Loading
void Browser::arm (bool on) { mixing = on; buttons[2]->selected = on; buttons[2]->repaint(); }
static juce::String without (const juce::String& name, const juce::StringArray& missing)
{
    if (missing.isEmpty()) return {};
    const bool mine = std::any_of (missing.begin(), missing.end(), [] (auto& m) { return ! m.contains (state::notInThisVersion); });
    return "\"" + name + "\" plays without " + missing.joinIntoString (", ") + (mine ? ": put it back in " + state::userFolder().getFullPathName() : juce::String());
}
// The responses of its convolutions, cut up here rather than when the sound is taken; the caller holds them until then.
static std::vector<std::shared_ptr<const Impulse>> responses (const Sound& s, double rate)
{
    std::vector<std::shared_ptr<const Impulse>> all;
    if (rate > 0) for (auto& slot : s.patch.fx.slots) if (slot.type == FxKind::Convolution) all.push_back (Impulse::of (slot.impulse, rate));
    return all;
}
void Browser::make (std::function<Sound (juce::String&)> work, const juce::String& after)
{
    ++working;
    say ("Working...");
    ++asked;
    ui.forThisSound (-1, [work, after, id = asked, rate = ui.p.getSampleRate(), self = juce::Component::SafePointer<Browser> (this)]() -> std::function<void()>
    {
        juce::String word;
        auto s = std::make_shared<Sound> (work (word));
        return [s, ready = responses (*s, rate), word, after, id, self]
        {
            if (! self) return;
            --self->working;
            if (id != self->asked) return;
            if (s->values.empty()) { self->say (word.isNotEmpty() ? word : juce::String ("Nothing to make a sound from: the list is empty")); return; }
            self->current = {};
            self->ui.p.loadPreset (*s);
            self->restartPreview();
            self->say (word.isNotEmpty() ? word : after);
        };
    }, [self = juce::Component::SafePointer<Browser> (this), mine = asked] { if (self) { --self->working; if (mine == self->asked) self->say ("There is not enough memory for this"); } },
    // Another sound came by another way: INIT, undo, the project. It stays.
    [self = juce::Component::SafePointer<Browser> (this), mine = asked] { if (! self) return; --self->working; if (mine == self->asked) { self->current = {}; self->version = -1; self->say ({}); } }); // tick() finds which it is
}
void Browser::load (const juce::String& id)
{
    const auto it = std::find_if (all.begin(), all.end(), [&] (auto& e) { return e.id == id; });
    if (it == all.end()) return;
    if (mixing)
    {
        arm (false);
        make ([e = *it, now = ui.p.sound(), seed = juce::Random::getSystemRandom().nextInt64()] (juce::String& word)
        {
            Sound other;
            juce::StringArray missing;
            if (const auto r = state::load (e, other, missing); r.failed()) { word = r.getErrorMessage(); return Sound(); }
            word = without (e.name, missing);
            return mix::hybrid (now, other, juce::uint64 (seed));
        }, "Half of " + text (ui.patch().name) + ", half of " + it->name);
        return;
    }
    const auto old = std::exchange (current, id);
    ++working;
    ++asked;
    ui.forThisSound (-1, [e = *it, old, id = asked, rate = ui.p.getSampleRate(), self = juce::Component::SafePointer<Browser> (this)]() -> std::function<void()>
    {
        auto s = std::make_shared<Sound>();
        juce::StringArray missing;
        const auto r = state::load (e, *s, missing);
        return [s, ready = responses (*s, rate), r, e, missing, old, id, self]
        {
            if (! self) return;
            --self->working;
            if (id != self->asked) return;
            if (r.failed()) { self->current = e.id; self->say (r.getErrorMessage()); return; } // the next one is the one after it
            s->patch.name = e.name.toStdString(); // a renamed file has a new name
            self->ui.p.loadPreset (*s);
            self->restartPreview();
            self->say (without (e.name, missing));
        };
    }, [self = juce::Component::SafePointer<Browser> (this), mine = asked] { if (self) { --self->working; if (mine == self->asked) self->say ("There is not enough memory for this"); } },
    // Another sound came by another way: INIT, undo, the project. It stays.
    [self = juce::Component::SafePointer<Browser> (this), mine = asked] { if (! self) return; --self->working; if (mine == self->asked) { self->current = {}; self->version = -1; self->say ({}); } }); // tick() finds which it is
    const juce::ScopedValueSetter<bool> q (quiet, true);
    if (const int r = currentRow(); r >= 0) list.selectRow (r);
}
void Browser::step (int by)
{
    if (! scanned) { pending += by; if (scanning == 0) rescan(); return; }
    if (count() == 0) return;
    const int r = currentRow();
    load (entry (r < 0 ? (by > 0 ? (by - 1) % count() : count() - 1 - (-by - 1) % count()) : ((r + by) % count() + count()) % count()).id);
}
void Browser::random()
{
    std::vector<state::Entry> some;
    auto& dice = juce::Random::getSystemRandom();
    for (int i = 0; i < 4 && count() > 0; ++i) some.push_back (entry (dice.nextInt (count())));
    make ([some, seed = dice.nextInt64()] (juce::String& word)
    {
        std::vector<Sound> sounds;
        for (auto& e : some) 
        {
            Sound s;
            juce::StringArray missing;
            const auto r = state::load (e, s, missing);
            if (r.wasOk()) sounds.push_back (std::move (s));
            if (const auto w = r.failed() ? r.getErrorMessage() : without (e.name, missing); w.isNotEmpty()) word = w;
        }
        return mix::random (sounds, juce::uint64 (seed));
    }, {});
}
void Browser::vary() { make ([now = ui.p.sound(), seed = juce::Random::getSystemRandom().nextInt64()] (juce::String&) { return mix::vary (now, 0.4f, juce::uint64 (seed)); }, {}); }
void Browser::hybrid()
{
    arm (! mixing);
    say (mixing ? "Choose the preset to mix with the present sound" : "");
}
void Browser::revert() { if (before) { ++asked; ui.p.load (*before); restartPreview(); say ({}); } }

// --- Preview
void Browser::togglePreview()
{
    const bool on = ! previewing();
    wanted = on;
    play.selected = on; play.setButtonText (on ? "Stop" : "Play");
    if (on) restartPreview(); else stopPreview();
}
void Browser::restartPreview()
{
    if (wanted)
    {
        // The clip that the preset has for this, or one of its clips, or a phrase of ours.
        const auto now = ui.p.patch();
        const int own = clip >= 100 ? clip - 100 : clip < 0 ? now.previewClip : -1;
        auto& player = ui.p.engine.player();
        if (own >= 0 && ! now.score.clips[size_t (own)]->blank()) { ui.p.preview.stop(); player.launchClip (own); }
        else { if (playsClip) player.launchClip (-1); ui.p.preview.play (clip >= 0 && clip < 100 ? clip : phraseFor (now.about.category)); }
        playsClip = ! ui.p.preview.playing();
    }
    tick();
}
void Browser::stopPreview() { wanted = false; ui.p.preview.stop(); if (std::exchange (playsClip, false)) ui.p.engine.player().launchClip (-1); }
void Browser::clipMenu()
{
    juce::PopupMenu m;
    const auto choose = [this] (int i) { clip = i; if (! previewing()) togglePreview(); else restartPreview(); arrange(); };
    m.addItem ("The one that suits the preset", true, clip < 0, [choose] { choose (-1); });
    m.addSeparator();
    for (int i = 0; i < int (phrases().size()); ++i) m.addItem (phrases()[size_t (i)].name, true, clip == i, [choose, i] { choose (i); });
    m.addSeparator();
    const auto now = ui.p.patch();
    for (int i = 0; i < kNumClips; ++i)
        if (const auto& c = *now.score.clips[size_t (i)]; ! c.blank()) m.addItem ("Clip " + juce::String (i + 1) + (c.name.empty() ? juce::String() : ": " + juce::String::fromUTF8 (c.name.c_str())), true, clip == 100 + i, [choose, i] { choose (100 + i); });
    ui.showMenu (m, clipName);
}

// --- Saving
static juce::File settingsFile() { return state::userFolder().getChildFile ("Author.txt"); }
void Browser::saveForm()
{
    const auto p = ui.p.patch();
    name.setText (text (p.name), false); kind.setText (text (p.about.category), false); notes.setText (text (p.about.notes), false);
    juce::StringArray t;
    for (auto& x : p.about.tags) t.add (text (x));
    tags.setText (t.joinIntoString (", "), false);
    author.setText (settingsFile().loadFileAsString().trim(), false);
    folder.setText (inPlace.isNotEmpty() && inPlace != "*" && inPlace != LUMA_NAME ? inPlace : "My presets", false);
    saveIt.setButtonText ("Save");
    saving = true;
    say ({});
    arrange();
    if (name.isShowing()) name.grabKeyboardFocus();
}
bool Browser::save (bool replace)
{
    const auto n = juce::File::createLegalFileName (name.getText().trim()).trimCharactersAtEnd (". ");
    if (n.isEmpty()) { say ("The preset needs a name"); return true; }
    if (kind.getText().trim() == state::moduleMark) { say ("\"Module\" is kept for the presets of a module: choose another category"); return true; }
    auto to = state::presetFolder();
    for (auto& part : juce::StringArray::fromTokens (folder.getText().replaceCharacter ('\\', '/'), "/", ""))
        if (const auto x = juce::File::createLegalFileName (part).trimCharactersAtStart (". ").trimCharactersAtEnd (". "); x.isNotEmpty()) to = to.getChildFile (x);
    to = to.getChildFile (n + "." LUMA_PRESET_EXTENSION);
    if (to.exists() && ! replace) { say (n + " is already there: click again to replace it"); return false; }

    About a;
    a.category = kind.getText().trim().toStdString(); a.author = author.getText().trim().toStdString(); a.notes = notes.getText().trim().toStdString();
    for (auto& t : juce::StringArray::fromTokens (tags.getText(), ",", "")) if (t.trim().isNotEmpty()) a.tags.push_back (t.trim().toStdString());
    auto s = ui.p.sound();
    s.patch.name = n.toStdString(); s.patch.about = a;
    if (const auto r = state::savePreset (to, s, embed.selected); r.failed()) { say (r.getErrorMessage()); return true; }
    if (author.getText().trim().isNotEmpty()) settingsFile().replaceWithText (author.getText().trim());
    current = to.getRelativePathFrom (state::presetFolder()).replaceCharacter ('\\', '/');
    ui.p.edit ([&] (Patch& p) { p.name = s.patch.name; p.about = a; });
    saving = false;
    rescan();
    arrange();
    say ("Saved in " + to.getParentDirectory().getFullPathName());
    return true;
}

// --- Files
bool Browser::isInterestedInFileDrag (const juce::StringArray& f) { return std::any_of (f.begin(), f.end(), [] (auto& x) { return state::isPreset (x) || juce::File (x).hasFileExtension ("zip"); }); }
void Browser::filesDropped (const juce::StringArray& names, int, int)
{
    juce::Array<juce::File> f;
    for (auto& n : names) f.add (juce::File (n));
    importFiles (f);
}
void Browser::importFiles (const juce::Array<juce::File>& files)
{
    ++working;
    say ("Importing...");
    ui.inBackground ([files, self = juce::Component::SafePointer<Browser> (this)]() -> std::function<void()>
    {
        int added = 0, kept = 0;
        juce::StringArray errors;
        for (auto& f : files)
        {
            if (f.hasFileExtension ("zip")) { const auto r = state::importPack (f); added += r.added; kept += r.kept; if (r.error.isNotEmpty()) errors.add (r.error); continue; }
            if (! state::isPreset (f.getFileName())) continue;
            Sound s;
            juce::StringArray missing;
            if (const auto r = state::loadPreset (f, s, missing); r.failed()) { errors.add (r.getErrorMessage()); continue; }
            if (s.patch.about.category == state::moduleMark) { errors.add (state::isModule (f.getFileNameWithoutExtension()).getErrorMessage()); continue; }
            const auto to = state::presetFolder().getChildFile ("Imported").getChildFile (f.getFileName());
            if (to.exists()) { kept += ! to.hasIdenticalContentTo (f); continue; }
            if (to.getParentDirectory().createDirectory().wasOk() && f.copyFileTo (to)) ++added; else errors.add (to.getFullPathName() + " could not be written.");
        }
        auto m = errors.joinIntoString (" ");
        if (m.isEmpty()) m = juce::String (added) + (added == 1 ? " file imported" : " files imported") + (kept > 0 ? ", " + juce::String (kept) + " left out: others of the same name are there" : juce::String());
        else if (added > 0) m = juce::String (added) + (added == 1 ? " file imported. " : " files imported. ") + m;
        return [m, self] { if (self) { --self->working; self->say (m); self->rescan(); } };
    }, [self = juce::Component::SafePointer<Browser> (this)] { if (self) { --self->working; self->say ("There is not enough memory for this"); } });
}
void Browser::exportMenu()
{
    juce::PopupMenu m;
    const auto write = [this] (std::vector<state::Entry> what, juce::String pack)
    {
        chooser = std::make_unique<juce::FileChooser> ("Export a pack", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (juce::File::createLegalFileName (pack) + ".zip"), "*.zip");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this, what, pack] (const juce::FileChooser& c)
        {
            const auto to = c.getResult();
            if (to == juce::File()) return;
            ++working;
            say ("Exporting...");
            ui.inBackground ([what, pack, to, self = juce::Component::SafePointer<Browser> (this)]() -> std::function<void()>
            {
                const auto r = state::exportPack (to, what, pack);
                return [r, to, self] { if (self) { --self->working; self->say (r.wasOk() ? "Written: " + to.getFullPathName() : r.getErrorMessage()); } };
            }, [self = juce::Component::SafePointer<Browser> (this)] { if (self) { --self->working; self->say ("There is not enough memory for this"); } });
        });
    };
    std::vector<state::Entry> list1;
    for (int i : shown) if (all[size_t (i)].factory < 0) list1.push_back (all[size_t (i)]);
    m.addItem ("The " + juce::String (list1.size()) + " presets of yours in the list...", ! list1.empty(), false, [write, list1, n = inPlace.isNotEmpty() && inPlace != "*" ? inPlace.fromLastOccurrenceOf ("/", false, false) : juce::String ("My presets")] { write (list1, n); });
    ui.showMenu (m, *buttons[6]);
}
void Browser::entryMenu (int row)
{
    const auto e = entry (row);
    juce::PopupMenu m;
    m.addSectionHeader (e.name);
    m.addItem (e.favourite ? "Remove from the favourites" : "Add to the favourites", [this, e] { if (state::setFavourite (e.id, ! e.favourite)) for (auto& x : all) if (x.id == e.id) x.favourite = ! e.favourite; filter(); });
    if (e.factory < 0)
    {
        m.addItem ("Show the file", [e] { e.file.revealToUser(); });
        m.addItem ("Move to the trash", [this, e] { say (e.file.moveToTrash() ? "\"" + e.name + "\" is in the trash" : "\"" + e.name + "\" could not be moved to the trash"); rescan(); });
    }
    ui.showMenu (m, list);
}

// --- On screen
bool Browser::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey) { if (saving) { saving = false; arrange(); } else close(); return true; }
    if (k == juce::KeyPress ('f', juce::ModifierKeys::commandModifier, 0)) return field.grabKeyboardFocus(), true;
    if (k == juce::KeyPress::downKey) return step (1), true;
    if (k == juce::KeyPress::upKey) return step (-1), true;
    return false;
}
void Browser::arrange()
{
    for (auto* t : { &name, &kind, &tags, &author, &folder, &notes }) t->setVisible (saving);
    for (juce::Component* c : { (juce::Component*) &embed, (juce::Component*) &saveIt, (juce::Component*) &cancel }) c->setVisible (saving);
    clipName.setButtonText (clip < 0 ? juce::String ("Suits the preset") : clip >= 100 ? "Clip " + juce::String (clip - 99) : phrases()[size_t (clip)].name);
    tagButtons.clear();
    if (! saving)
        for (auto& t : ui.p.patch().about.tags)
        {
            const auto n = text (t);
            addAndMakeVisible (tagButtons.add (new Push (n, [this, n] { search ("tag:" + (n.containsChar (' ') ? n.quoted() : n)); }, "Shows the presets with this tag")));
        }
    resized();
    repaint();
}
void Browser::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds());
    auto r = getLocalBounds().reduced (10, 8).removeFromRight (318);
    g.setColour (said.isNotEmpty() ? theme::action : theme::dim); g.setFont (theme::label (12));
    g.drawFittedText (said.isNotEmpty() ? said : juce::String (count()) + (count() == 1 ? " preset" : " presets"), getLocalBounds().reduced (10, 6).removeFromBottom (18).withTrimmedRight (330), Justification::centredLeft, 1);
    if (saving) { g.setColour (theme::text); g.setFont (theme::label (15, true)); g.drawText ("Save the preset", r.removeFromTop (24), Justification::centredLeft); return; }
    const auto p = ui.p.patch();
    g.setColour (theme::text); g.setFont (theme::label (19, true));
    g.drawFittedText (text (p.name), r.removeFromTop (28), Justification::centredLeft, 1);
    g.setColour (theme::dim); g.setFont (theme::label (12.5f));
    juce::StringArray by { text (p.about.category), text (p.about.author) };
    by.removeEmptyStrings();
    g.drawText (by.joinIntoString ("   "), r.removeFromTop (18), Justification::centredLeft);
    r.removeFromTop (56); // the tags
    g.setColour (theme::text); g.setFont (theme::label (13));
    g.drawFittedText (text (p.about.notes), r.removeFromTop (120), Justification::topLeft, 7);
}
void Browser::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto right = r.removeFromRight (318); r.removeFromRight (12);
    field.setBounds (r.removeFromTop (26)); r.removeFromTop (6);
    r.removeFromBottom (18);
    placeList.setBounds (r.removeFromLeft (170)); r.removeFromLeft (6);
    categoryList.setBounds (r.removeFromLeft (120)); r.removeFromLeft (6);
    list.setBounds (r);

    auto low = right.removeFromBottom (56);
    for (int row = 0; row < 2; ++row)
    {
        auto line = low.removeFromTop (25); low.removeFromTop (6);
        const int w = (line.getWidth() - 12) / 4;
        for (int i = 0; i < 4; ++i) { buttons[row * 4 + i]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (4); }
    }
    auto line = right.removeFromBottom (38).removeFromTop (26);
    play.setBounds (line.removeFromLeft (76)); line.removeFromLeft (4); clipName.setBounds (line);
    right.removeFromTop (28);
    if (saving)
    {
        for (auto* t : { &name, &kind, &tags, &author, &folder }) { t->setBounds (right.removeFromTop (25)); right.removeFromTop (5); }
        right.removeFromBottom (6);
        auto last = right.removeFromBottom (26);
        embed.setBounds (last.removeFromLeft (150)); last.removeFromLeft (4);
        saveIt.setBounds (last.removeFromLeft (80)); last.removeFromLeft (4); cancel.setBounds (last);
        right.removeFromBottom (6);
        notes.setBounds (right);
        return;
    }
    right.removeFromTop (22);
    int x = right.getX(), y = right.getY();
    for (auto* t : tagButtons)
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (theme::label (12, true), t->getButtonText()) + 18;
        if (x + w > right.getRight()) { x = right.getX(); y += 25; }
        t->setVisible (y < right.getY() + 50);
        t->setBounds (x, y, w, 21); x += w + 4;
    }
}

// --- The header
PresetBar::PresetBar (Ui& u, Browser& b, std::function<void()> toggle)
    : Live (u), browser (b),
      previous ("<", [this] { browser.step (-1); }, "The preset before, in the list of the browser"),
      name ("", std::move (toggle), "Opens the browser. The wheel goes through the list"),
      next (">", [this] { browser.step (1); }, "The preset after, in the list of the browser"),
      save ("Save", [this] { if (! browser.isVisible()) name.triggerClick(); juce::MessageManager::callAsync ([s = juce::Component::SafePointer<Browser> (&browser)] { if (s) s->saveForm(); }); }, "Saves the present sound as a preset of yours")
{
    name.setTitle ("Preset"); previous.setTitle ("Previous preset"); next.setTitle ("Next preset");
    for (auto* c : { &previous, &name, &next, &save }) addAndMakeVisible (c);
    name.addMouseListener (this, false);
}
void PresetBar::tick()
{
    const auto n = text (ui.patch().name);
    if (n != shown) { shown = n; name.setButtonText (n); }
    if (name.selected != browser.isVisible()) { name.selected = browser.isVisible(); name.repaint(); }
}
void PresetBar::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    // One preset for each notch, whatever a trackpad sends.
    const auto now = juce::Time::getMillisecondCounter();
    if (w.deltaY == 0 || w.isInertial || now - turned < 90) return;
    turned = now;
    browser.step (w.deltaY > 0 ? -1 : 1);
}
void PresetBar::resized()
{
    auto r = getLocalBounds();
    previous.setBounds (r.removeFromLeft (22)); r.removeFromLeft (2);
    save.setBounds (r.removeFromRight (44)); r.removeFromRight (4);
    next.setBounds (r.removeFromRight (22)); r.removeFromRight (2);
    name.setBounds (r);
}
}
