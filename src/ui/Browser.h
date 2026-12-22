#pragma once
#include "state/Library.h"
#include "ui/Controls.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace houle
{
// Every preset, in the place of the page: macros, modulators and keyboard stay. A click loads the sound;
// a phrase can play it over and over meanwhile.
class Browser final : public juce::Component, public juce::FileDragAndDropTarget, private Live
{
public:
    Browser (Ui&, std::function<void()> close);
    ~Browser() override;

    void open();
    void rescan();                       // the disk is read again
    void load (const juce::String& id);
    void step (int by);                  // the one before or after in the list, which stays as it was filtered
    void search (const juce::String&);
    void place (const juce::String& folder);  // "" for all, "*" for the favourites
    void category (const juce::String&); // "" for all
    int count() const { return int (shown.size()); }
    const state::Entry& entry (int row) const { return all[size_t (shown[size_t (row)])]; }
    int currentRow() const;              // of the present sound, -1 when it is not in the list
    bool busy() const { return working > 0; }
    const juce::String& message() const { return said; }

    void random();                       // from those of the list
    void vary();
    void hybrid();                       // of the present sound and the next one chosen
    void revert();                       // the sound that was there when the browser opened
    void saveForm();
    bool save (bool replace);            // what the form says. False when a preset of that name is there already
    void importFiles (const juce::Array<juce::File>&);
    void togglePreview();
    bool previewing() const { return wanted; } bool previewing() const { return wanted; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void visibilityChanged() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    juce::TextEditor field, name, kind, tags, author, notes, folder; // the search, then the form

private:
    struct Rows;
    struct Lists;
    void tick() override;
    void filter();
    void say (const juce::String& s) { said = s; repaint(); }
    void make (std::function<Sound (juce::String&)>, const juce::String& after); // on another thread, then loaded. The string: something to say about it
    void arm (bool); // the next preset chosen is mixed with this sound
    void arrange();
    void entryMenu (int row);
    void exportMenu();
    void clipMenu();
    void restartPreview();
    void stopPreview();
    bool wanted = false, playsClip = false;

    std::function<void()> close;
    std::vector<state::Entry> all;
    std::vector<int> shown;
    juce::StringArray places, categories;
    juce::String inPlace, inCategory, current, said;
    int working = 0, scanning = 0, pending = 0, asked = 0, clip = -1; // what is played: a phrase, -1: what suits the preset, from 100: a clip of the preset
    int version = -1;
    bool mixing = false, saving = false, quiet = false, scanned = false;
    std::shared_ptr<const Sound> before;
    std::unique_ptr<Rows> placeRows, categoryRows;
    std::unique_ptr<Lists> presetRows;
    juce::ListBox placeList, categoryList, list;
    juce::OwnedArray<Push> buttons, tagButtons;
    Push play, clipName, embed, saveIt, cancel;
    std::unique_ptr<juce::FileChooser> chooser;
    friend class PresetBar;
};

// In the header: the name of the sound, the one before, the one after.
class PresetBar final : public juce::Component, private Live
{
public:
    PresetBar (Ui&, Browser&, std::function<void()> toggle);
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    void tick() override;
    Browser& browser;
    Push previous, name, next, save;
    juce::String shown;
    juce::uint32 turned = 0;
};
}
