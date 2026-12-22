#include "Helpers.h"
#include "plugin/Processor.h"
#include "state/State.h"
#include "state/TableFile.h"
#include "ui/Editor.h"
#include <catch2/catch_approx.hpp>
#include <random>
using namespace houle;
using table::Frames;
static constexpr int N = kFrameSize;

namespace
{
struct Folder // made for one test, and gone with it
{
    juce::File at = juce::File::createTempFile ("tables");
    Folder() { at.createDirectory(); }
    ~Folder() { at.deleteRecursively(); }
    juce::File operator[] (const char* name) const { return at.getChildFile (name); }
};
Frames anyFrames (int count, uint32_t seed = 1)
{
    std::mt19937 g (seed);
    std::uniform_real_distribution<float> u (-1, 1);
    Frames f (size_t (count) * N);
    for (auto& x : f) x = u (g);
    return f;
}
// As another program would write it: chunks in an order of its own, and samples of 16 bits.
juce::MemoryBlock foreignWav (const std::vector<float>& x, int size, bool after, bool stereo = false)
{
    juce::MemoryOutputStream clm, data, all;
    clm << "clm "; const juce::String text = "<!>" + juce::String (size) + " 10000000 wavetable (www.example.com)"; clm.writeInt (int (text.length() + 1) / 2 * 2); clm.write (text.toRawUTF8(), size_t (text.length())); if (text.length() & 1) clm.writeByte (0);
    data << "data"; data.writeInt (int (x.size()) * (stereo ? 4 : 2)); for (float v : x) for (int c = 0; c < (stereo ? 2 : 1); ++c) data.writeShort (short (juce::roundToInt (v * 32767)));
    const auto write = [&] (juce::MemoryOutputStream& m) { all.write (m.getData(), m.getDataSize()); };
    all << "RIFF"; all.writeInt (int (4 + 24 + 12 + clm.getDataSize() + data.getDataSize())); all << "WAVE";
    all << "JUNK"; all.writeInt (4); all.writeInt (0);
    all << "fmt "; all.writeInt (16); all.writeShort (1); all.writeShort (stereo ? 2 : 1); all.writeInt (44100); all.writeInt (44100 * (stereo ? 4 : 2)); all.writeShort (stereo ? 4 : 2); all.writeShort (16);
    if (! after) write (clm);
    write (data);
    if (after) write (clm);
    return all.getMemoryBlock();
}
template <class T> T* part (juce::Component& c, const juce::String& title)
{
    if (auto* t = dynamic_cast<T*> (&c); t && c.getTitle() == title) return t;
    for (auto* child : c.getChildren()) if (auto* t = part<T> (*child, title)) return t;
    return nullptr;
}
void mouse (juce::Component& c, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = {})
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    mods = mods.withFlags (juce::ModifierKeys::leftButtonModifier);
    const auto e = [&] (juce::Point<float> p) { return juce::MouseEvent (source, p, mods, 0, 0, 0, 0, 0, &c, &c, now, from, now, 1, p != from); };
    c.mouseDown (e (from)); if (from != to) c.mouseDrag (e (to)); c.mouseUp (e (to));
}
struct Open // the editor, on the first oscillator
{
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    Editor& editor = dynamic_cast<Editor&> (*window);
    TableEditor& t;
    Open() : t ([this]() -> TableEditor& { editor.content.editTable (0); return *part<TableEditor> (editor.content, "Wavetable editor"); }()) {}
    Frames now() { return p.patch().tables[0]->source(); }
    juce::Component& find (const char* title) { auto* c = part<juce::Component> (t, title); REQUIRE (c != nullptr); return *c; }
};
}

TEST_CASE ("wavetable_roundtrip", "[quick]")
{
    // Imported, edited, exported, imported again: not a bit is lost, and the sound is the same.
    const Folder folder;
    const auto first = folder["First table.wav"];
    const auto bytes = foreignWav (std::vector<float> (size_t (N) * 5, 0.25f), N, false);
    REQUIRE (first.replaceWithData (bytes.getData(), bytes.getSize()));
    auto in = state::loadTable (first);
    REQUIRE (in.table);
    CHECK (in.table->frames() == 5); CHECK (in.table->name() == "First table");

    auto f = in.table->source();
    table::draw (table::frame (f, 1), 100, 1900, table::Pen::Line, -0.9f, 0.7f);
    table::change (table::frame (f, 2), table::Harmonics::Saw, 1);
    table::morph (f, table::Morph::Spectral);
    double worst = 0;
    for (int count : { 1, 7, 255, 256 })
    {
        const auto x = count == 256 ? f : anyFrames (count, uint32_t (count));
        const auto file = folder["Edited.wav"];
        REQUIRE (state::saveTable (file, x));
        CHECK (state::isPlainTable (file));
        const auto back = state::loadTable (file);
        REQUIRE (back.table);
        const auto y = back.table->source();
        REQUIRE (y.size() == x.size());
        for (size_t i = 0; i < x.size(); ++i) worst = std::max (worst, double (std::fabs (x[i] - y[i])));
    }
    measure ("wavetable_roundtrip", worst, "<=", 0, "");
}

TEST_CASE ("A WAV with a clm block from another program is read as it is", "[quick]")
{
    const Folder folder;
    std::vector<float> x (2048 * 3);
    for (size_t i = 0; i < x.size(); ++i) x[i] = std::sin (6.2831853f * float (i % 2048) / 2048 * float (1 + i / 2048)) * 0.9f;
    for (bool after : { false, true })
        for (bool stereo : { false, true })
        {
            CAPTURE (after, stereo);
            const auto b = foreignWav (x, 2048, after, stereo);
            const auto file = folder["other.wav"];
            REQUIRE (file.replaceWithData (b.getData(), b.getSize()));
            const auto t = state::loadTable (file);
            REQUIRE (t.table); REQUIRE (t.table->frames() == 3);
            double worst = 0; const auto y = t.table->source();
            for (size_t i = 0; i < x.size(); ++i) worst = std::max (worst, double (std::fabs (x[i] - y[i])));
            CHECK (worst < 1e-4);
        }
    // Images of another size: each one is a cycle, brought to 2048 samples.
    std::vector<float> small (256 * 4);
    for (size_t i = 0; i < small.size(); ++i) small[i] = std::sin (6.2831853f * float (i % 256) / 256 * float (1 + i / 256)) * 0.9f;
    const auto b = foreignWav (small, 256, true);
    const auto file = folder["small.wav"]; REQUIRE (file.replaceWithData (b.getData(), b.getSize()));
    const auto t = state::loadTable (file);
    REQUIRE (t.table); REQUIRE (t.table->frames() == 4);
    for (int k = 0; k < 4; ++k) { const auto s = table::analyse (t.table->frame (k)); CHECK (s.amplitude[size_t (k + 1)] == Catch::Approx (0.9f).margin (0.01)); }
}

TEST_CASE ("Files that are not what they say give a message, never a crash", "[quick]")
{
    const Folder folder;
    const auto file = folder["bad.wav"];
    CHECK (state::loadTable (file).error.isNotEmpty()); // absent
    const auto good = foreignWav (anyFrames (3), N, false);
    std::mt19937 g (4);
    for (int i = 0; i < 200; ++i)
    {
        juce::MemoryBlock b (good.getData(), i % 3 ? good.getSize() : g() % good.getSize());
        for (int k = 0; k < i % 7; ++k) static_cast<char*> (b.getData())[g() % std::min<size_t> (b.getSize(), 130)] = char (g());
        if (b.getSize() == 0 || ! file.replaceWithData (b.getData(), b.getSize())) continue;
        const auto r = state::loadTable (file);
        CHECK ((r.table != nullptr) == r.error.isEmpty());
        if (r.table) for (float v : r.table->source()) if (! std::isfinite (v)) FAIL ("not finite");
    }
    REQUIRE (folder["picture.png"].replaceWithText ("not a picture"));
    CHECK (state::loadTable (folder["picture.png"]).error.isNotEmpty());
}

TEST_CASE ("A picture gives one image for each line", "[quick]")
{
    const Folder folder;
    juce::Image i (juce::Image::RGB, 64, 5, true);
    for (int y = 0; y < 5; ++y) for (int x = 0; x < 64; ++x) i.setPixelAt (x, y, juce::Colour::greyLevel (x < 8 * (y + 1) ? 1.0f : 0.0f));
    { juce::FileOutputStream o (folder["steps.png"]); REQUIRE (juce::PNGImageFormat().writeImageToStream (i, o)); }
    const auto t = state::loadTable (folder["steps.png"]);
    REQUIRE (t.table); REQUIRE (t.table->frames() == 5);
    for (int k = 0; k < 5; ++k)
    {
        int high = 0; for (int s = 0; s < N; ++s) high += t.table->frame (k)[s] > t.table->frame (k)[N - 1] + 0.5f;
        CHECK (high == Catch::Approx (N * (k + 1) / 8).margin (N / 64 + 2));
    }
}

TEST_CASE ("Undo has no end, and brings tables back as they were", "[quick]")
{
    Processor p;
    auto f = anyFrames (3);
    p.edit ([&] (Patch& s) { s.tables[0] = Wavetable::create ("t", f); });
    constexpr int steps = 620;
    for (int i = 0; i < steps; ++i)
        p.edit ([&] (Patch& s) { auto x = s.tables[0]->source(); x[size_t (N + i)] = 2 + float (i); s.tables[0] = Wavetable::create ("t", x, s.tables[0].get()); });
    const auto last = p.patch().tables[0]->source();
    for (int i = steps; i-- > 0;)
    {
        REQUIRE (p.undo());
        const auto t = p.patch().tables[0];
        if (! t->playable()) FAIL ("step " << i << " cannot be played");
        if (t->frame (1)[i] != f[size_t (N + i)]) FAIL ("step " << i);
    }
    CHECK (p.patch().tables[0]->source() == f);
    for (int i = 0; i < steps; ++i) REQUIRE (p.redo());
    CHECK (p.patch().tables[0]->source() == last);
}

TEST_CASE ("Capture: an oscillator with its warps, or the whole sound", "[quick]")
{
    Processor p;
    p.setParam (P::osc (0, P::OscPosition), 0);
    p.setParam (P::osc (0, P::OscCoarse), 0.7f); // the pitch must not matter
    const auto plain = state::capture (p.sound(), 0);
    const auto from = p.patch().tables[0];
    REQUIRE (plain->frames() == from->frames());
    for (int k : { 0, 2, 5 })
    {
        const auto a = table::analyse (from->frame (k)), b = table::analyse (plain->frame (k));
        CAPTURE (k);
        for (int h : { 1, 2, 3, 7, 20 }) CHECK (b.amplitude[size_t (h)] / b.amplitude[1] == Catch::Approx (a.amplitude[size_t (h)] / a.amplitude[1]).margin (0.01));
    }
    const int kind = P::osc (0, P::warp (0, P::WarpKind));
    p.setParam (kind, p.parameter (kind).info().toNorm (float (WarpMode::Sync))); p.setParam (P::osc (0, P::warp (0, P::WarpAmount)), 0.6f);
    const auto warped = state::capture (p.sound(), 0);
    const auto s = table::analyse (warped->frame (0));
    double rich = 0; for (int h = 2; h < 40; ++h) rich += double (s.amplitude[size_t (h)]);
    CHECK (rich > 0.1); // the sine is not one any more
    const auto all = state::capture (p.sound(), -1);
    CHECK (all->frames() == kMaxFrames);
    float peak = 0; for (float v : all->source()) { REQUIRE (std::isfinite (v)); peak = std::max (peak, std::fabs (v)); }
    CHECK (peak == Catch::Approx (1));
}

TEST_CASE ("Wavetable editor: drawn, chosen, moved, computed, and each step undone", "[quick]")
{
    Open o;
    const auto start = o.now();
    auto& wave = o.find ("Image, drawn"); auto& strip = o.find ("Images of the table"); auto& bars = o.find ("Levels of the harmonics"); auto& turns = o.find ("Phases of the harmonics");
    REQUIRE (wave.getWidth() > 300); REQUIRE (bars.getHeight() > 50);

    // Every tool changes the image shown and no other, in one step of undo.
    for (int tool = 0; tool < TableEditor::numTools; ++tool)
    {
        CAPTURE (tool);
        o.t.choose (2); o.t.tool = TableEditor::Tool (tool);
        const auto before = o.now();
        mouse (wave, { float (wave.getWidth()) * 0.2f, 40 }, { float (wave.getWidth()) * 0.7f, 150 });
        const auto after = o.now();
        CHECK (! std::equal (before.begin() + 2 * N, before.begin() + 3 * N, after.begin() + 2 * N));
        CHECK (std::equal (before.begin(), before.begin() + 2 * N, after.begin())); CHECK (std::equal (before.begin() + 3 * N, before.end(), after.begin() + 3 * N));
        CHECK (o.p.undo()); CHECK (o.now() == before);
        o.editor.frame();
    }
    // A harmonic drawn at the top is at full level; its phase follows the other bars.
    o.t.choose (0);
    const float w = float (bars.getWidth()) / 128;
    mouse (bars, { w * 4.5f, 1 }, { w * 4.5f, 1 });
    CHECK (table::analyse (o.now().data()).amplitude[5] == Catch::Approx (1).margin (0.12));
    mouse (turns, { w * 4.5f, float (turns.getHeight()) * 0.25f }, { w * 4.5f, float (turns.getHeight()) * 0.25f });
    CHECK (table::analyse (o.now().data()).phase[5] == Catch::Approx (1.571).margin (0.1));
    REQUIRE (o.p.undo()); REQUIRE (o.p.undo()); REQUIRE (o.now() == start);
    o.editor.frame();

    // The images: chosen, moved, removed, copied.
    const auto at = [] (int k) { return juce::Point<float> (float (k) * 52 + 20, 20); };
    mouse (strip, at (1), at (1)); CHECK (o.t.chosen().first == 1); CHECK (o.t.chosen().last == 1);
    CHECK (o.p.parameter (P::osc (0, P::OscPosition)).getValue() == Catch::Approx (1 / 7.0)); // it is the one heard
    mouse (strip, at (2), at (2), juce::ModifierKeys::shiftModifier); CHECK (o.t.chosen().first == 1); CHECK (o.t.chosen().last == 2);
    mouse (strip, at (1), { 5 * 52.0f, 20 }); // both go before the sixth
    {
        const auto now = o.now();
        CHECK (std::equal (start.begin() + N, start.begin() + 3 * N, now.begin() + 3 * N)); CHECK (std::equal (start.begin() + 3 * N, start.begin() + 5 * N, now.begin() + N));
        CHECK (o.t.chosen().first == 3); CHECK (o.t.chosen().last == 4);
    }
    CHECK (o.t.keyPressed (juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0))); CHECK (o.t.keyPressed (juce::KeyPress ('v', juce::ModifierKeys::commandModifier, 0)));
    CHECK (o.now().size() == start.size() + 2 * N);
    CHECK (o.t.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
    CHECK (o.now().size() == start.size());

    // A formula: a mistake says where it is and changes nothing.
    const auto before = o.now();
    CHECK (! o.t.applyFormula ("sin(x")); CHECK (o.t.message().contains ("6")); CHECK (o.now() == before);
    CHECK (o.t.applyFormula ("x")); CHECK (o.t.message().isEmpty()); CHECK (table::frame (*std::make_unique<Frames> (o.now()), o.t.chosen().first)[0] == Catch::Approx (-1).margin (0.01));
    CHECK (o.t.applyFormula ("z = w < y ? 1 : -1"));

    // Everything the menus offer, on one image and on all, leaves a sound that is finite.
    for (int all = 0; all < 2; ++all) for (int k = 0; k <= int (table::Process::Pwm); ++k) { o.t.choose (1); o.t.process (table::Process (k), all == 1); o.editor.frame(); for (float v : o.now()) if (! std::isfinite (v)) FAIL ("process " << k); }
    while (o.p.undo()) {}
    CHECK (o.now() == start);
    o.editor.frame();
    o.window->createComponentSnapshot (o.window->getLocalBounds());

    // Closed: the page is back. A tab closes it too.
    CHECK (o.t.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey))); CHECK (! o.t.isVisible());
    o.editor.content.editTable (1); CHECK (o.t.isVisible()); CHECK (o.t.oscillator() == 1);
    o.editor.content.showPage ("fx"); CHECK (! o.t.isVisible());
}

TEST_CASE ("Wavetable editor and oscillator: files are loaded in the background", "[quick]")
{
    const Folder folder;
    const auto x = anyFrames (4);
    REQUIRE (state::saveTable (folder["Four.wav"], x));
    Open o;
    const auto wait = [&] (const std::function<bool()>& done) { for (int i = 0; i < 1000 && ! done(); ++i) { juce::Thread::sleep (10); o.editor.frame(); } return done(); };
    o.t.filesDropped ({ folder["Four.wav"].getFullPathName() }, 10, 200);
    CHECK (wait ([&] { return o.now() == x; }));
    CHECK (o.p.patch().tables[0]->name() == "Four");
    // On a thumbnail: that image only.
    REQUIRE (state::saveTable (folder["One.wav"], anyFrames (1, 9)));
    auto& strip = o.find ("Images of the table");
    const auto place = o.t.getLocalPoint (&strip, juce::Point<int> (52 * 2 + 10, 10));
    o.t.filesDropped ({ folder["One.wav"].getFullPathName() }, place.x, place.y);
    CHECK (o.now().size() == x.size()); CHECK (std::equal (x.begin(), x.begin() + 2 * N, o.now().begin())); CHECK (table::frame (*std::make_unique<Frames> (o.now()), 2)[5] != x[size_t (2 * N + 5)]);

    // On the oscillator itself. A damaged file says so and changes nothing.
    o.editor.content.editTable (-1);
    auto* panel = part<OscPanel> (o.editor.content, "Oscillator A");
    REQUIRE (panel != nullptr);
    panel->filesDropped ({ folder["Four.wav"].getFullPathName() }, 5, 5);
    CHECK (wait ([&] { return o.now() == x; }));
    REQUIRE (folder["Not one.wav"].replaceWithText ("nothing"));
    panel->loadTable ({ folder["Not one.wav"] });
    auto* name = part<juce::Button> (*panel, "Wavetable");
    REQUIRE (name != nullptr);
    CHECK (name->getButtonText() == "Loading...");
    CHECK (wait ([&] { return name->getButtonText() == "Four"; }));
    CHECK (o.now() == x);
}
