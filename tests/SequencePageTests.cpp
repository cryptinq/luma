#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include <random>
#include "plugin/Processor.h"
#include "state/ClipFile.h"
#include "ui/Editor.h"
using namespace luma;

template <typename T> static T* find (juce::Component& c)
{
    if (auto* x = dynamic_cast<T*> (&c)) return x;
    for (auto* child : c.getChildren()) if (auto* x = find<T> (*child)) return x;
    return nullptr;
}
static juce::MouseEvent event (juce::Component& c, juce::Point<float> from, juce::Point<float> at, juce::ModifierKeys mods = {})
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, mods.withFlags (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0, &c, &c, now, from, now, 1, at != from };
}
static void drag (juce::Component& c, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = {}) { c.mouseDown (event (c, from, from, mods)); if (to != from) c.mouseDrag (event (c, from, to, mods)); c.mouseUp (event (c, from, to, mods)); }
static void play (Processor& p, int blocks, std::initializer_list<juce::MidiMessage> first = {})
{
    juce::AudioBuffer<float> b (2, 480);
    for (int i = 0; i < blocks; ++i) { juce::MidiBuffer m; if (i == 0) for (auto& x : first) m.addEvent (x, 0); { const AudioThreadScope watch; p.processBlock (b, m); } }
}

TEST_CASE ("Clips to MIDI files and back, and what is not one", "[quick]")
{
    Clip c; c.name = "Tide"; c.length = c.loopEnd = 8;
    for (int i = 0; i < 16; ++i) c.notes.push_back ({ float (i) * 0.5f, 0.25f, float (i + 1) / 16, 48 + i });
    c.notes.push_back ({ 1.0f / 3, 1.0f / 3, 1, 90 }); c.tidy();
    const juce::TemporaryFile t (".mid");
    REQUIRE (state::writeMidi (t.getFile(), c).wasOk());
    Clip d; REQUIRE (state::readMidi (t.getFile(), d).wasOk());
    REQUIRE (d.notes.size() == c.notes.size()); CHECK (d.length == 8);
    for (size_t i = 0; i < c.notes.size(); ++i)
    {
        CHECK (d.notes[i].key == c.notes[i].key);
        CHECK (d.notes[i].start == Catch::Approx (c.notes[i].start).margin (1.0 / 960)); CHECK (d.notes[i].length == Catch::Approx (c.notes[i].length).margin (2.0 / 960)); CHECK (d.notes[i].velocity == Catch::Approx (c.notes[i].velocity).margin (1.0 / 127));
    }
    std::mt19937 dice (4); // damaged files: an answer, never a fall
    juce::MemoryBlock whole; t.getFile().loadFileAsData (whole);
    for (int i = 0; i < 300; ++i)
    {
        auto b = whole;
        for (int k = 0; k < 6; ++k) b[size_t (dice() % b.getSize())] = char (dice());
        if (i % 3 == 0) b.setSize (dice() % b.getSize());
        t.getFile().replaceWithData (b.getData(), b.getSize());
        Clip e; state::readMidi (t.getFile(), e);
        CHECK (e.notes.size() <= size_t (kMaxNotes)); CHECK (std::isfinite (e.length));
    }
    t.getFile().replaceWithText ("not music"); Clip e; CHECK (state::readMidi (t.getFile(), e).failed()); CHECK (e.blank());
}

TEST_CASE ("A recording cut in slices becomes a clip that plays them in time", "[quick]")
{
    Recordings r; r.sample = Sample::create ("Loop", 48000, std::vector<float> (96000), {}); r.slices = { 0, 0.25f, 0.5f, 0.875f };
    const auto c = state::clipOfSlices (r, 36, 120); // two seconds: four beats
    REQUIRE (c.notes.size() == 4); CHECK (c.length == 4);
    CHECK (c.notes[3].key == 39); CHECK (c.notes[3].start == Catch::Approx (3.5)); CHECK (c.notes[3].length == Catch::Approx (0.5));
    CHECK (state::clipOfSlices ({}, 36, 120).blank());
}

TEST_CASE ("Clip page: notes, lanes, marks, copies and recording, each step undone", "[quick]")
{
    Processor p; p.prepareToPlay (48000, 480);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("clip"); editor.frame();
    auto* roll = find<PianoRoll> (editor.content); REQUIRE (roll != nullptr);
    const auto clip = [&] () -> const Clip& { return *p.patch().score.clips[0]; };
    const float w = float (roll->getWidth()), h = float (roll->getHeight()), unit = (w - 44 - 12) / 4; // four beats fill it
    const auto at = [&] (float beat, float y) { return juce::Point<float> (44 + beat * unit, y); };

    roll->mouseDoubleClick (event (*roll, at (1.05f, 70), at (1.05f, 70)));
    REQUIRE (clip().notes.size() == 1); CHECK (clip().notes[0].start == 1); CHECK (clip().notes[0].length == 0.25f);
    const int key = clip().notes[0].key;
    const float y = 70;
    drag (*roll, at (1.05f, y), at (2.06f, y - 20)); // moved on the grid, two keys up
    CHECK (clip().notes[0].start == 2); CHECK (clip().notes[0].key == key + 2);
    drag (*roll, at (2.245f, y - 20), at (2.99f, y - 20)); // by its end
    CHECK (clip().notes[0].start == 2); CHECK (clip().notes[0].length == 1);
    p.undo(); editor.frame(); CHECK (clip().notes[0].length == 0.25f);
    p.undo(); editor.frame(); CHECK (clip().notes[0].start == 1);
    p.redo(); p.redo(); editor.frame(); CHECK (clip().notes[0].length == 1);
    drag (*roll, at (2.3f, y - 20), at (2.3f, y)); drag (*roll, at (2.3f, y), at (2.3f, y - 20)); // up and down again
    { // out and back in one gesture: where it was
        const Clip was = clip();
        const auto from = at (2.3f, y - 20), farther = at (3.1f, y + 20);
        roll->mouseDown (event (*roll, from, from)); roll->mouseDrag (event (*roll, from, farther)); CHECK (! (clip() == was));
        editor.frame(); roll->mouseDrag (event (*roll, from, from)); CHECK (clip() == was);
        editor.frame(); roll->mouseDrag (event (*roll, from, farther)); CHECK (! (clip() == was)); roll->mouseDrag (event (*roll, from, from)); roll->mouseUp (event (*roll, from, from));
        CHECK (clip() == was);
    }

    // Selection, copy, paste after it, keys.
    drag (*roll, at (1.5f, 25), at (3.5f, h - 80)); CHECK (roll->selected() == 1);
    roll->duplicate(); REQUIRE (clip().notes.size() == 2); CHECK (clip().notes[1].start == 3); CHECK (roll->selected() == 1);
    CHECK (roll->keyPressed (juce::KeyPress (juce::KeyPress::downKey))); CHECK (clip().notes[1].key == key + 1);
    CHECK (roll->keyPressed (juce::KeyPress (juce::KeyPress::leftKey))); CHECK (clip().notes[1].start == 2.75f);
    roll->selectAll(); CHECK (roll->selected() == 2);
    roll->remove(); CHECK (clip().notes.empty()); p.undo(); editor.frame(); CHECK (clip().notes.size() == 2);

    // Velocity, then a lane for a macro.
    drag (*roll, at (2, h - 60), at (2, h - 30)); CHECK (clip().notes[0].velocity < 0.6f);
    roll->showLane (P::macro (0));
    drag (*roll, at (1, h - 50), at (1, h - 4)); drag (*roll, at (3, h - 10), at (3, h - 60));
    REQUIRE (clip().lanes.size() == 1); CHECK (clip().lanes[0].target == P::macro (0)); REQUIRE (clip().lanes[0].points.size() == 2);
    CHECK (clip().lanes[0].points[0].value < 0.1f); CHECK (clip().lanes[0].points[1].value > 0.9f); CHECK (clip().lanes[0].points[1].time == 3);
    drag (*roll, at (1, h - 4), at (1, h - 4), juce::ModifierKeys::altModifier); CHECK (clip().lanes[0].points[0].step);
    roll->mouseDoubleClick (event (*roll, at (3, h - 60), at (3, h - 60))); CHECK (clip().lanes[0].points.size() == 1);

    drag (*roll, at (4, 9), at (3, 9), juce::ModifierKeys::shiftModifier); // the end of the loop
    CHECK (clip().loopEnd == Catch::Approx (3).margin (0.05)); CHECK (clip().length == 4);

    // Recording, over the loop.
    auto* page = find<ClipPage> (editor.content); REQUIRE (page != nullptr);
    p.setParam (P::ClipSlot, 1.0f / 11); editor.frame(); roll = find<PianoRoll> (*page);
    page->record (true);
    play (p, 5); play (p, 20, { juce::MidiMessage::noteOn (1, 64, 0.5f) }); play (p, 5, { juce::MidiMessage::noteOff (1, 64) });
    editor.frame(); CHECK (roll->recorded.size() == 1); CHECK (p.patch().score.clips[1]->notes.empty());
    page->record (false); editor.frame();
    REQUIRE (p.patch().score.clips[1]->notes.size() == 1);
    CHECK (p.patch().score.clips[1]->notes[0].key == 64); CHECK (p.patch().score.clips[1]->notes[0].length == Catch::Approx (0.4).margin (0.01)); // 0.2 s at 120
    p.undo(); CHECK (p.patch().score.clips[1]->notes.empty());
    e->createComponentSnapshot (e->getLocalBounds());

    // Stopped with a key down: its note is kept. The clip has its transposition: what is written sounds as what was played.
    p.setParam (P::clip (1, P::ClipShift), registry()[size_t (P::clip (1, P::ClipShift))].toNorm (12));
    page->record (true); play (p, 2); play (p, 10, { juce::MidiMessage::noteOn (1, 66, 0.5f) });
    page->record (false); editor.frame();
    REQUIRE (p.patch().score.clips[1]->notes.size() == 1); CHECK (p.patch().score.clips[1]->notes[0].key == 54); CHECK (p.patch().score.clips[1]->notes[0].length == Catch::Approx (0.2).margin (0.03));
    // The window is closed while the clip gets longer and longer: it loops again.
    p.setParam (P::clip (1, P::ClipShift), 0.5f); p.setParam (P::clip (1, P::ClipLaunch), 0);
    play (p, 1, { juce::MidiMessage::noteOff (1, 66) });
    for (auto* c : page->getChildren()) if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getButtonText() == "Overdub") { b->onClick(); break; }
    page->record (true); play (p, 20);
    e.reset(); play (p, 2);
    float most = 0; for (int i = 0; i < 500; ++i) { play (p, 1); most = std::max (most, p.engine.player().shownPosition()); }
    CHECK (p.engine.player().shownClip() == 1); CHECK (most <= p.patch().score.clips[1]->length); CHECK (p.engine.player().recordingMode() == Player::NotRecording);
}

TEST_CASE ("Recording in a clip stops when another sound comes, which stays as it is", "[quick]")
{
    for (int with : { 0, 1 }) // a preset on the same clip, or on another
    {
        CAPTURE (with);
        Processor p; p.prepareToPlay (48000, 480);
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        auto& editor = dynamic_cast<Editor&> (*e);
        auto preset = p.sound(); preset.patch.name = "New"; preset.values[size_t (P::ClipSlot)] = with ? 0.0f : 2.0f / 11;
        editor.content.showPage ("clip"); p.setParam (P::ClipSlot, 2.0f / 11); editor.frame();
        auto* page = find<ClipPage> (editor.content); REQUIRE (page != nullptr);
        page->record (true);
        play (p, 5); play (p, 20, { juce::MidiMessage::noteOn (1, 64, 0.5f) }); play (p, 5, { juce::MidiMessage::noteOff (1, 64) }); editor.frame();
        CHECK (find<PianoRoll> (*page)->recorded.size() == 1);
        p.load (preset); editor.frame(); play (p, 2); editor.frame();
        CHECK (p.patch() == preset.patch); CHECK (p.engine.player().recordingMode() == Player::NotRecording);
        REQUIRE (p.undo()); CHECK (p.patch().name != "New"); // the preset was the last step
        // And one records again.
        editor.frame(); page->record (true); play (p, 5); play (p, 20, { juce::MidiMessage::noteOn (1, 64, 0.5f) }); play (p, 5, { juce::MidiMessage::noteOff (1, 64) });
        page->record (false); CHECK (p.patch().score.clips[2]->notes.size() == 1);
    }
}

TEST_CASE ("Every LFO says whether it follows the swing", "[quick]")
{
    Processor p; std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e); editor.content.showPage ("osc"); editor.content.showModulator (Source::Lfo1); editor.frame();
    int found = 0;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText() == "Swing") ++found; for (auto* x : c.getChildren()) look (*x); };
    look (*e); CHECK (found >= 1);
}

TEST_CASE ("Arpeggiator page: steps drawn with the mouse and the keys", "[quick]")
{
    Processor p; p.prepareToPlay (48000, 480);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*e);
    editor.content.showPage ("arp"); editor.frame();
    auto* s = find<StepEditor> (editor.content); REQUIRE (s != nullptr);
    const auto steps = [&] () -> const std::vector<ArpStep>& { return p.patch().score.patterns[0]->steps; };
    const int n = s->size();
    const auto x = [&] (int i) { return 58 + (float (i) + 0.5f) * float (s->getWidth() - 58) / float (s->size()); };
    const float row = float (s->getHeight() - 6 * StepEditor::laneRow - StepEditor::tieRow - 4) / 9;
    drag (*s, { x (2), row * 5.5f }, { x (2), row * 5.5f }); CHECK (steps()[2].note == 4);
    drag (*s, { x (2), row * 5.5f }, { x (2), row * 5.5f }); CHECK (steps()[2].note == ArpStep::Rest);
    p.undo(); editor.frame(); CHECK (steps()[2].note == 4);
    drag (*s, { x (0), float (s->getHeight()) - 10 }, { x (1), float (s->getHeight()) - 10 }); CHECK (steps()[0].tie); CHECK (steps()[1].tie);
    p.undo(); editor.frame(); CHECK (! steps()[0].tie); CHECK (! steps()[1].tie); // one gesture
    s->resize (n * 2); CHECK (int (steps().size()) == n * 2); CHECK (steps()[size_t (n + 2)].note == 4);
    s->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)); s->keyPressed (juce::KeyPress ('t', {}, 't'));
    CHECK (std::count_if (steps().begin(), steps().end(), [] (auto& q) { return q.tie; }) == 1);
    for (int i = 0; i < P::numArps; ++i) { p.setParam (P::ArpSlot, float (i) / (P::numArps - 1)); editor.frame(); }
    e->createComponentSnapshot (e->getLocalBounds());
}
