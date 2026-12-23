#pragma once
#include <mutex>
#include <thread>
#include "plugin/Processor.h"
#include "state/Preferences.h"
#include "ui/Theme.h"

namespace luma
{
class Ui;

// Something on screen that follows the sound. tick() runs on every frame and repaints only what
// has changed.
class Live
{
public:
    explicit Live (Ui&);
    virtual ~Live();
    virtual void tick() = 0;
protected:
    Ui& ui;
};

// A component on which a modulator can be dropped.
struct DropTarget
{
    virtual ~DropTarget() = default;
    virtual int dropParam() const = 0;
};

// A mouse gesture: one step of undo, and one gesture for the host on each parameter it moves.
// It ends with the object, however the mouse or the control goes away.
class Gesture
{
public:
    Gesture (Ui&, std::initializer_list<int> params);
    ~Gesture();
private:
    Processor& p;
    std::vector<int> params;
};

// What the parts of the editor share.
class Ui
{
public:
    Ui (Processor& pr, juce::Component& r) : p (pr), root (r), prefs (state::preferences()) { reducedMotion = prefs.calm; }
    ~Ui();                               // waits for the work under way, which is asked to stop

    Processor& p;
    juce::Component& root;               // menus and drag images live here, so that they scale too
    const Patch& patch();                // a copy, refreshed when the sound changes
    // Position (0..1) of a parameter as it sounds now, modulations included.
    float now (int param);
    bool isModulated (int param);
    std::vector<int> routesTo (int param);
    int countFrom (int source);

    void tick();
    // The work is done on another thread; what it returns is then called here, at the next frame.
    // `failed` is called instead when it could not be done, for lack of memory.
    void inBackground (std::function<std::function<void()>()> work, std::function<void()> failed);
    // The same for what goes into the sound of now, or into one of its modules: when another has come meanwhile, a preset
    // for instance, it is left as it is and `gone` is called.
    void forThisSound (int module, std::function<std::function<void()>()> work, std::function<void()> failed, std::function<void()> gone = {});
    bool working() const { return ! jobs.empty(); }
    bool visible (const juce::Component&) const; // on the page being shown, window or not
    void showMenu (juce::PopupMenu&, juce::Component& at);
    void showPopup (std::unique_ptr<juce::Component>, juce::Rectangle<int> aroundInRoot, const juce::Component* owner = nullptr);
    void closePopupOf (const juce::Component* owner) { if (popupOwner == owner) closePopup(); } // it goes away with what it speaks to
    void closePopup();
    // Opens a field over a control to type its value.
    void typeValue (int param, juce::Component& over, juce::Rectangle<int> place);
    std::function<void (int line)> showInMatrix;
    std::function<void (int osc)> editTable;
    std::function<void (int rack)> showRack;
    std::function<void (const juce::String&)> showPage;
    std::function<void (int osc, const juce::Array<juce::File>&)> importTyped; // asks for the size of an image first
    bool reducedMotion = false;
    state::Preferences prefs;            // the same for every instance: read again when another one changes them
    void setPrefs (const state::Preferences&, juce::Component& at);
    float wheel (const juce::MouseWheelDetails& w) const { return ! prefs.wheel ? 0 : prefs.wheelInverted ? -w.deltaY : w.deltaY; } // over a control

    // --- Dragging a modulator
    int dragging = 0;                    // the source, 0 when nothing is dragged
    int hovered = -1;                    // the parameter under it
    int moduleTarget = -1;               // the module about to receive a copy of another
    void dragStart (int source);
    void dragMove (juce::Point<int> inRoot);
    void dragEnd (juce::Point<int> inRoot);

private:
    friend class Live;
    std::vector<Live*> live;
    Patch copy;
    int seen = -1;
    module::Locks locks {};
    std::unique_ptr<juce::Component> ghost, popupContent;
    std::unique_ptr<juce::CallOutBox> popup;
    const juce::Component* popupOwner = nullptr;
    std::unique_ptr<juce::TextEditor> field;
    std::unique_ptr<juce::AlertWindow> question;
    friend void addPresets (Ui&, juce::PopupMenu&, const juce::File&, juce::Component&, std::function<void (juce::File)>, std::function<juce::Result (juce::File)>);
    struct Finished { std::mutex lock; std::vector<std::function<void()>> list; };
    Finished finished;
    struct Job { std::thread thread; std::atomic<bool> done { false }; };
    std::vector<std::unique_ptr<Job>> jobs; // never left behind: the host may unload the plugin
    std::atomic<bool> stopping { false };
    std::shared_ptr<int> alive = std::make_shared<int>();
};

// Presets of a part of the sound: a menu of those of the folder, and what saves one.
void addPresets (Ui&, juce::PopupMenu&, const juce::File& folder, juce::Component& at, std::function<void (juce::File)> load, std::function<juce::Result (juce::File)> save);
void tell (Ui&, const juce::String& message, juce::Component& at);
void addLock (Ui&, juce::PopupMenu&, int lock); // locked: other presets leave it as it is
juce::Colour sourceColour (int source);   // of a modulator
juce::Colour moduleColour (int strip);    // of an oscillator, the sub, the noise or a filter, in the order of the mixer
void parameterMenu (Ui&, int param, juce::Component& at); // the right click, the same everywhere
}
