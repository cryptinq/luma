#include "Helpers.h"
#include "UserFolder.h"
#include "plugin/Processor.h"
#include "state/State.h"
#include "state/Factory.h"
#include "state/ModuleFile.h"
#include "state/TableFile.h"
#include "ui/Editor.h"
#include <catch2/catch_approx.hpp>
#include <random>
using namespace luma;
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
        CHECK (state::plainImages (file) == count);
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
    std::vector<float> smaller (256 * 4);
    for (size_t i = 0; i < smaller.size(); ++i) smaller[i] = std::sin (6.2831853f * float (i % 256) / 256 * float (1 + i / 256)) * 0.9f;
    const auto b = foreignWav (smaller, 256, true);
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
    CHECK (wait ([&] { return o.now() != x; }));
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

namespace
{
void press (juce::Component& c, juce::Point<float> at)
{
    const auto now = juce::Time::getCurrentTime();
    c.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &c, &c, now, at, now, 1, false));
}
void release (juce::Component& c, juce::Point<float> at)
{
    const auto now = juce::Time::getCurrentTime();
    c.mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &c, &c, now, at, now, 1, true));
}
void drag (juce::Component& c, juce::Point<float> at)
{
    const auto now = juce::Time::getCurrentTime();
    c.mouseDrag (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &c, &c, now, at, now, 1, true));
}
bool wait (Open& o, const std::function<bool()>& done) { for (int i = 0; i < 1000 && ! done(); ++i) { juce::Thread::sleep (10); o.editor.frame(); } return done(); }
// A WAV of 32-bit numbers, whatever they are worth.
void floatWav (const juce::File& f, const std::vector<float>& x, int rate)
{
    auto b = table::toWav (x);
    const auto put = [&] (size_t at, int v) { for (int i = 0; i < 4; ++i) b[at + size_t (i)] = (unsigned char) (v >> (8 * i)); };
    for (size_t i = 0; i + 8 < b.size() && i < 200; ++i)
    {
        if (std::memcmp (&b[i], "fmt ", 4) == 0) { put (i + 12, rate); put (i + 16, rate * 4); }
        if (std::memcmp (&b[i], "clm ", 4) == 0) b[i] = 'x';
    }
    REQUIRE (f.replaceWithData (b.data(), b.size()));
}
std::vector<float> tone (double hz, double rate, int n) { std::vector<float> x; for (int i = 0; i < n; ++i) { double y = 0; for (int h = 1; h < 12; ++h) y += std::sin (6.283185307 * h * hz * i / rate) / h; x.push_back (float (y * 0.4)); } return x; }
}

TEST_CASE ("A table of absurd numbers is played without a NaN, and leaves nothing behind", "[quick]")
{
    const Folder folder;
    Processor p;
    p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
    juce::AudioBuffer<float> b (2, 512);
    const auto play = [&] { float peak = 0; for (int i = 0; i < 100; ++i) { juce::MidiBuffer m; if (i == 0) m.addEvent (juce::MidiMessage::noteOn (1, 50, 1.0f), 0); { const AudioThreadScope watch; p.processBlock (b, m); } for (int c = 0; c < 2; ++c) for (int k = 0; k < 512; ++k) { const float v = b.getSample (c, k); if (! std::isfinite (v)) return std::numeric_limits<float>::infinity(); peak = std::max (peak, std::fabs (v)); } } return peak; };
    std::vector<float> wild (size_t (N) * 4), loud = wild;
    for (size_t i = 0; i < wild.size(); ++i) { wild[i] = i % 3 ? 3e38f : -3e38f; loud[i] = 32768 * std::sin (6.2831853f * float (i % N) / N); }
    // Whatever way it comes in: from a saved project, or from a file.
    p.edit ([&] (Patch& s) { s.tables[0] = Wavetable::create ("wild", wild); });
    CHECK (play() < 100);
    floatWav (folder["wild.wav"], wild, 44100); floatWav (folder["loud.wav"], loud, 44100);
    for (const char* f : { "wild.wav", "loud.wav" })
    {
        const auto t = state::loadTable (folder[f]);
        REQUIRE (t.table);
        float peak = 0; for (float v : t.table->source()) peak = std::max (peak, std::fabs (v));
        CHECK (peak == Catch::Approx (1));
        p.edit ([&] (Patch& s) { s.tables[0] = t.table; });
        CHECK (play() < 10);
    }
    p.edit ([&] (Patch& s) { s.tables[0] = Wavetable::basicShapes(); });
    const float after = play();
    CHECK (after < 4); CHECK (after > 0.01f);
    // The same for a noise.
    p.edit ([&] (Patch& s) { s.noise = Sample::create ("wild", 48000, wild, wild); });
    p.setParam (P::noise (P::NoiseOn), 1);
    CHECK (std::isfinite (play()));
}

TEST_CASE ("A size typed as a note is that of the file, whatever its rate", "[quick]")
{
    const Folder folder;
    for (int rate : { 44100, 48000, 96000 })
    {
        CAPTURE (rate);
        const double turn = table::sizeFromText ("A1", rate);
        floatWav (folder["a1.wav"], tone (rate / turn, rate, rate), rate);
        const auto t = state::importTable (folder["a1.wav"], table::Import::Fixed, "A1");
        REQUIRE (t.table);
        CHECK (t.period == Catch::Approx (turn));
        // Every image is the same turn: the last but one like the first.
        const float *a = t.table->frame (0), *z = t.table->frame (t.table->frames() - 3);
        double worst = 0; for (int i = 0; i < N; ++i) worst = std::max (worst, double (std::fabs (a[i] - z[i])));
        CHECK (worst < 0.05);
    }
}

TEST_CASE ("Wavetable editor: nothing else happens under a drawing", "[quick]")
{
    const Folder folder;
    const auto x = anyFrames (4);
    REQUIRE (state::saveTable (folder["Four.wav"], x));
    Open o;
    auto& wave = o.find ("Image, drawn"); auto& bars = o.find ("Levels of the harmonics");
    const auto start = o.now();
    const auto same = [&] (const Frames& a, const Frames& b, int k) { return std::equal (a.begin() + k * N, a.begin() + (k + 1) * N, b.begin() + k * N); };

    // Another image is chosen: the drawing stays on its own.
    o.t.choose (2);
    press (wave, { 50, 30 }); drag (wave, { 200, 90 });
    CHECK (o.t.keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    drag (wave, { 300, 90 }); release (wave, { 300, 90 });
    CHECK (! same (start, o.now(), 2)); CHECK (same (start, o.now(), 3));
    while (o.p.undo()) {}
    REQUIRE (o.now() == start); o.editor.frame();

    // It is removed.
    o.t.choose (2);
    press (wave, { 50, 30 }); drag (wave, { 200, 90 });
    CHECK (o.t.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
    release (wave, { 300, 90 });
    { const auto now = o.now(); REQUIRE (now.size() == start.size() - size_t (N)); CHECK (std::equal (start.begin() + 3 * N, start.end(), now.begin() + 2 * N)); }
    while (o.p.undo()) {}
    REQUIRE (o.now() == start); o.editor.frame();

    // Another table arrives, asked for here or by someone else.
    o.t.choose (0);
    o.t.import ({ folder["Four.wav"] }, table::Import::Count);
    press (wave, { 50, 30 });
    CHECK (wait (o, [&] { return o.now() == x; }));
    drag (wave, { 200, 90 }); release (wave, { 200, 90 });
    CHECK (o.now() == x);
    press (wave, { 50, 30 });
    o.p.edit ([&] (Patch& p) { p.tables[0] = Wavetable::basicShapes(); });
    drag (wave, { 200, 90 }); o.editor.frame(); release (wave, { 200, 90 });
    CHECK (o.now() == start);
    o.p.setParam (P::Amp, 0.5f); CHECK (o.p.undo()); CHECK (o.p.redo());

    // Two fingers: the second one draws nothing, and the first one ends its own gesture.
    press (wave, { 50, 30 }); press (bars, { 50, 30 }); drag (bars, { 60, 5 }); release (bars, { 60, 5 }); release (wave, { 50, 30 });
    CHECK (o.p.undo()); CHECK (o.p.redo());

    // The window closes under the mouse: the steps of undo go on.
    press (wave, { 90, 30 });
    o.window.reset();
    o.p.setParam (P::Amp, 0.25f);
    CHECK (o.p.undo()); CHECK (o.p.parameter (P::Amp).getValue() == Catch::Approx (0.5));
}

TEST_CASE ("Wavetable editor: one step for each action, and one image at least", "[quick]")
{
    Open o;
    const auto start = o.now();
    o.t.choose (1);
    const auto before = o.p.parameter (P::osc (0, P::OscPosition)).getValue();
    o.t.copyImages(); o.t.pasteImages();
    CHECK (o.now().size() == start.size() + N); CHECK (o.t.chosen().first == 2);
    REQUIRE (o.p.undo()); CHECK (o.now() == start); CHECK (o.p.parameter (P::osc (0, P::OscPosition)).getValue() == before);
    o.editor.frame();
    // All of them, or the only one: refused, and said.
    o.t.choose (0); o.t.choose (100, true);
    CHECK (o.t.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey))); CHECK (o.now() == start); CHECK (o.t.message().isNotEmpty());
    // A single image that becomes 256: the one shown is the one heard.
    o.p.edit ([&] (Patch& p) { p.tables[0] = Wavetable::create ("one", Frames (start.begin(), start.begin() + N)); });
    o.p.setParam (P::osc (0, P::OscPosition), 0.7f); o.editor.frame();
    CHECK (o.t.applyFormula ("z = sin(pi*x) * y"));
    CHECK (wait (o, [&] { return o.now().size() == size_t (N) * 256; })); o.editor.frame();
    CHECK (o.p.parameter (P::osc (0, P::OscPosition)).getValue() == Catch::Approx (float (o.t.chosen().first) / 255));
    // The arrows choose images, even when the strip can scroll.
    auto& strip = o.find ("Images of the table");
    auto* view = strip.findParentComponentOfClass<juce::Viewport>();
    REQUIRE (view != nullptr); CHECK (! view->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    // A sweep across the top of the bars is not a blast.
    auto& bars = o.find ("Levels of the harmonics");
    mouse (bars, { 1, 1 }, { float (bars.getWidth()) - 2, 1 });
    float peak = 0; const auto now = o.now(); for (int i = 0; i < N; ++i) peak = std::max (peak, std::fabs (now[size_t (o.t.chosen().first * N + i)]));
    CHECK (peak <= 2.001f); CHECK (peak > 0.5f);
    // A long formula leaves the window alive, and does not land on a table that has changed since.
    juce::String heavy = "z = x"; for (int i = 0; i < 130; ++i) heavy << " + sin(y*" << i << ")";
    CHECK (o.t.applyFormula (heavy)); CHECK (o.t.message() == "Computing...");
    o.p.edit ([&] (Patch& p) { p.tables[0] = Wavetable::basicShapes(); });
    CHECK (wait (o, [&] { return o.t.message() != "Computing..."; }));
    CHECK (o.now() == start); CHECK (o.t.message().contains ("meantime"));
}

TEST_CASE ("Capture: the variation of the voices does not enter it", "[quick]")
{
    Processor p;
    const auto plain = state::capture (p.sound(), 0)->source();
    const auto set = [&] (int id, float v) { p.setParam (id, p.parameter (id).info().toNorm (v)); };
    set (P::vary (0, P::VaryTune), 50); set (P::vary (0, P::VaryPan), 0.5f); set (P::vary (0, P::VaryTime), 0.5f);
    CHECK (state::capture (p.sound(), 0)->source() == plain);
}

TEST_CASE ("Work in the background ends before the editor, and lack of memory is only a message", "[quick]")
{
    const Folder folder;
    floatWav (folder["long.wav"], tone (55, 44100, 44100 * 60), 44100);
    std::atomic<int> running { 0 };
    {
        Open o;
        o.t.import ({ folder["long.wav"] }, table::Import::Estimate);
        o.t.capture (true);
        o.editor.content.ui.inBackground ([&running]() -> std::function<void()> { ++running; juce::Thread::sleep (100); --running; return {}; }, [] {});
        bool failed = false;
        o.editor.content.ui.inBackground ([]() -> std::function<void()> { throw std::bad_alloc(); }, [&] { failed = true; });
        CHECK (wait (o, [&] { return failed; }));
        const auto t = juce::Time::getMillisecondCounter();
        o.window.reset();
        CHECK (juce::Time::getMillisecondCounter() - t < 5000);
        CHECK (running == 0);
    }
}

TEST_CASE ("The arrows of an oscillator go through every file", "[quick]")
{
    const Folder folder;
    const UserFolder user (folder.at);
    const auto put = [&] (const char* name, uint32_t seed) { const auto f = state::tableFolder().getChildFile (name); REQUIRE (state::saveTable (f, anyFrames (1, seed))); return anyFrames (1, seed); };
    const auto a = put ("A/Same.wav", 1), b = put ("B/Same.wav", 2);
    REQUIRE (state::tableFolder().getChildFile ("C/Bad.wav").create().wasOk()); REQUIRE (state::tableFolder().getChildFile ("C/Bad.wav").replaceWithText ("nothing"));
    const auto d = put ("D/Last.wav", 3);
    Open o;
    const auto basic = o.now();
    o.editor.content.editTable (-1);
    auto* panel = part<OscPanel> (o.editor.content, "Oscillator A"); REQUIRE (panel != nullptr);
    auto* name = part<juce::Button> (*panel, "Wavetable"); REQUIRE (name != nullptr);
    const auto go = [&] (int by) { panel->stepTable (by); wait (o, [&] { return name->getButtonText() != "Loading..."; }); o.editor.frame(); return o.now(); };
    // "Loading..." stays until the table is there, whatever is drawn meanwhile.
    panel->stepTable (1); o.editor.frame(); if (o.now() == basic) CHECK (name->getButtonText() == "Loading...");
    REQUIRE (wait (o, [&] { return o.now() != basic; })); go (-1); CHECK (o.now() == basic);
    std::vector<Frames> ours; // those that come with Luma are first
    for (auto& t : factory::tables()) ours.push_back (factory::table (t.name)->source());
    for (auto& t : ours) CHECK (go (1) == t);
    CHECK (go (1) == a); CHECK (go (1) == b);
    CHECK (go (1) == b); // the damaged one: said, and nothing changes
    CHECK (go (1) == d); CHECK (go (1) == basic);
    CHECK (go (-1) == d); CHECK (go (-1) == d); CHECK (go (-1) == b); CHECK (go (-1) == a); CHECK (go (-1) == ours.back()); CHECK (go (-1) == ours[ours.size() - 2]); CHECK (go (1) == ours.back());
    // Quicker than the files: each click counts.
    panel->stepTable (1); panel->stepTable (1); CHECK (wait (o, [&] { return o.now() == b; }));
}

TEST_CASE ("A picture dropped on an oscillator that plays recordings becomes its wavetable", "[quick]")
{
    const Folder folder;
    juce::Image i (juce::Image::RGB, 64, 8, true); for (int x = 0; x < 64; ++x) i.setPixelAt (x, x / 8, juce::Colours::white);
    { juce::FileOutputStream o (folder["hills.png"]); REQUIRE (juce::PNGImageFormat().writeImageToStream (i, o)); }
    const auto wanted = state::importTable (folder["hills.png"], table::Import (0)); REQUIRE (wanted.table);
    for (int type : { P::TypeSample, P::TypeMultisample, P::TypeGranular })
    {
        Open o; o.editor.content.editTable (-1);
        auto& q = o.p.parameter (P::osc (0, P::OscType)); o.p.setParam (P::osc (0, P::OscType), q.info().toNorm (float (type))); o.editor.frame();
        auto* panel = part<OscPanel> (o.editor.content, "Oscillator A"); REQUIRE (panel != nullptr);
        panel->loadTable ({ folder["hills.png"] }, table::Import (0)); // what the menu of the drop calls
        CAPTURE (type); CHECK (wait (o, [&] { return q.getValue() == 0; })); CHECK (o.now() == wanted.table->source());
        CHECK (o.p.undo()); CHECK (int (q.info().toReal (q.getValue()) + 0.5f) == type); // one step
    }
}

TEST_CASE ("Loading does not stay written when what was there is chosen again", "[quick]")
{
    const Folder folder;
    floatWav (folder["long.wav"], tone (55, 44100, 44100 * 5), 44100);
    Open o; o.editor.content.editTable (-1);
    o.p.edit ([] (Patch& q) { q.fx.slots[0].type = FxKind::Convolution; q.fx.racks[0] = { 0 }; q.fx.slots[0].impulse = Sample::room (2); q.noise = Sample::noise (0); });
    int seen = 0;
    const std::function<void (juce::Component&)> count = [&] (juce::Component& c) { if (auto* b = dynamic_cast<juce::Button*> (&c); b && b->getButtonText() == "Loading...") ++seen; for (auto* k : c.getChildren()) count (*k); };
    const auto written = [&] { seen = 0; count (o.editor.content); return seen; };
    const auto end = [&] { REQUIRE (wait (o, [&] { return ! o.editor.content.ui.working(); })); o.editor.frame(); };
    o.editor.content.showPage ("osc"); o.editor.frame();
    auto* noise = part<NoisePanel> (o.editor.content, ""); REQUIRE (noise != nullptr);
    noise->filesDropped ({ folder["long.wav"].getFullPathName() }, 0, 0); CHECK (written() == 1);
    noise->useNoise (0); end(); CHECK (written() == 0); CHECK (o.p.patch().noise == Sample::noise (0));
    o.editor.content.showPage ("fx"); o.editor.frame();
    EffectPanel* fx = nullptr; const std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* x = dynamic_cast<EffectPanel*> (&c)) fx = x; for (auto* k : c.getChildren()) look (*k); };
    look (o.editor.content); REQUIRE (fx != nullptr);
    fx->loadImpulse (folder["long.wav"]); CHECK (written() == 1);
    fx->useRoom (2); end(); CHECK (written() == 0); CHECK (o.p.patch().fx.slots[0].impulse == Sample::room (2));
}

TEST_CASE ("What loads arrives where it was asked for, even out of sight", "[quick]")
{
    const Folder folder;
    const UserFolder user (folder.at); // the presets of modules go there
    floatWav (folder["long.wav"], tone (55, 44100, 44100 * 5), 44100); floatWav (folder["short.wav"], tone (100, 48000, 4800), 48000);
    Open o; auto& ui = o.editor.content.ui;
    const auto end = [&] { REQUIRE (wait (o, [&] { return ! ui.working(); })); o.editor.frame(); };
    const auto name = [&] (size_t osc) { return o.p.patch().tables[osc]->name(); };
    for (bool listens : { false, true })
    {
        CAPTURE (listens); o.p.initialise(); o.editor.content.editTable (0); o.editor.frame();
        const auto before = o.now();
        if (listens) { o.p.setParam (P::osc (0, P::warp (0, P::WarpKind)), 0.1f); o.t.capture (true); } else o.t.import ({ folder["long.wav"] }, table::Import::Estimate);
        CHECK (ui.working());
        o.editor.content.editTable (1); o.t.import ({ folder["short.wav"] }, table::Import::Count); end();
        CHECK (name (1) == "short"); CHECK (o.now() != before); if (! listens) CHECK (name (0) == "long");
    }
    // The response of an effect, while another rack is shown.
    o.editor.content.editTable (-1);
    o.p.edit ([] (Patch& q) { q.fx.slots[0].type = FxKind::Convolution; q.fx.racks[0] = { 0 }; q.fx.slots[0].impulse = Sample::room (2); });
    o.editor.content.showPage ("fx"); o.editor.frame();
    juce::Component::SafePointer<EffectPanel> fx; const std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* x = dynamic_cast<EffectPanel*> (&c)) fx = x; for (auto* k : c.getChildren()) look (*k); };
    look (o.editor.content); REQUIRE (fx != nullptr); REQUIRE (ui.showRack);
    fx->loadImpulse (folder["long.wav"]); ui.showRack (1); o.editor.frame(); CHECK (fx == nullptr);
    end(); CHECK (o.p.patch().fx.slots[0].impulse->name() == "long");

    // Adding the effect is undone before its response has come: nothing is written there, and it can be redone.
    const Sound withPreset = o.p.sound(); const auto kept = state::moduleFolder (module::Fx1, FxKind::Convolution).getChildFile ("Kept.luma"); REQUIRE (state::saveModule (kept, withPreset, module::Fx1).wasOk());
    for (int way : { 0, 1, 2 }) // a response; the same, then another effect in the same place; a preset of the module
    {
        CAPTURE (way); o.p.initialise(); ui.showRack (0); o.editor.frame();
        const int slot = module::addEffect (o.p, {}, FxKind::Convolution); REQUIRE (slot >= 0); o.editor.frame(); fx = nullptr; look (o.editor.content); REQUIRE (fx != nullptr);
        if (way == 2) loadModulePreset (ui, module::Fx1 + slot, kept, o.editor); else fx->loadImpulse (folder["long.wav"]);
        REQUIRE (o.p.undo()); o.editor.frame();
        if (way == 1) REQUIRE (module::addEffect (o.p, {}, FxKind::Convolution) == slot);
        const auto then = o.p.patch(); end(); CHECK (o.p.patch() == then);
        if (way == 1) continue;
        CHECK (o.p.canRedo()); REQUIRE (o.p.redo()); CHECK (o.p.patch().fx.slots[size_t (slot)].type == FxKind::Convolution);
    }
    // One image dropped on a table, and a long formula, while another oscillator is shown.
    o.p.initialise(); o.editor.content.showPage ("osc"); o.editor.content.editTable (0); o.t.import ({ folder["long.wav"] }, table::Import::Estimate); end();
    const auto first = o.p.patch().tables[0]; REQUIRE (first->frames() > 1);
    o.t.replaceImage (folder["short.wav"], 1); o.editor.content.editTable (1); o.editor.frame(); end();
    const auto second = o.p.patch().tables[0]; CHECK (second != first); CHECK (second->frames() == first->frames()); CHECK (second->source() != first->source());
    o.editor.content.editTable (0); o.editor.frame(); REQUIRE (o.t.applyFormula ("z = sin(2*pi*w + 6*y * sin(4*pi*w))")); const bool later = ui.working();
    o.editor.content.editTable (1); o.t.import ({ folder["short.wav"] }, table::Import::Count); end(); CHECK (later); CHECK (o.p.patch().tables[0] != second); CHECK (name (1) == "short");
}

TEST_CASE ("What was still loading when a preset came does not change it", "[quick]")
{
    const Folder folder;
    floatWav (folder["long.wav"], tone (55, 44100, 44100 * 5), 44100);
    Open o;
    Sound preset = o.p.sound(); preset.patch.name = "New"; preset.patch.tables[0] = Wavetable::create ("Its own", anyFrames (2, 9)); preset.patch.noise = Sample::noise (3);
    const auto quiet = [&] { CHECK (o.editor.content.ui.working()); CHECK (wait (o, [&] { return ! o.editor.content.ui.working(); })); o.editor.frame(); };
    const auto same = [&] { const auto s = o.p.sound(); CHECK (s.patch == preset.patch); CHECK (s.values == preset.values); };
    auto* noise = part<NoisePanel> (o.editor.content, ""); REQUIRE (noise != nullptr);
    auto* panel = part<OscPanel> (o.editor.content, "Oscillator A"); REQUIRE (panel != nullptr);
    o.t.import ({ folder["long.wav"] }, table::Import::Estimate); o.p.load (preset); quiet(); same();
    o.t.capture (true); o.p.load (preset); quiet(); same();
    o.editor.content.editTable (-1);
    panel->loadTable ({ folder["long.wav"] }, table::Import::Estimate); o.p.load (preset); o.editor.frame();
    CHECK (part<juce::Button> (*panel, "Wavetable")->getButtonText() == "Its own"); // at once
    quiet(); same(); CHECK (part<juce::Button> (*panel, "Wavetable")->getButtonText() == "Its own");
    noise->filesDropped ({ folder["long.wav"].getFullPathName() }, 0, 0); o.p.load (preset); quiet(); same();
    // The project of the host, and undo of a preset, are other sounds too. An ordinary change is not.
    noise->filesDropped ({ folder["long.wav"].getFullPathName() }, 0, 0); o.p.setSound (preset); quiet(); same();
    noise->filesDropped ({ folder["long.wav"].getFullPathName() }, 0, 0); o.p.setParam (P::Amp, 0.3f); CHECK (wait (o, [&] { return o.p.patch().noise->name() == "long"; }));
}

TEST_CASE ("A sound dropped on an oscillator is cut at the size typed next", "[quick]")
{
    const Folder folder;
    floatWav (folder["tone.wav"], tone (100, 48000, 24000), 48000); // 480 samples each turn
    Open o;
    o.editor.content.ui.importTyped (0, { folder["tone.wav"] });
    CHECK (o.t.isVisible()); CHECK (o.t.message().contains ("size"));
    CHECK (o.t.applyFormula ("480"));
    CHECK (wait (o, [&] { return o.p.patch().tables[0]->name() == "tone"; }));
    CHECK (o.p.patch().tables[0]->frames() == 50);
}

TEST_CASE ("Table files: several at once, pictures too large, names with a dot", "[quick]")
{
    const Folder folder;
    REQUIRE (state::saveTable (folder["a.wav"], anyFrames (1))); REQUIRE (folder["bad.wav"].replaceWithText ("nothing"));
    CHECK (state::importCycles ({ folder["a.wav"], folder["a.wav"] }).table->frames() == 2);
    CHECK (state::importCycles ({ folder["a.wav"], folder["bad.wav"] }).error.contains ("bad.wav"));
    juce::Image i (juce::Image::RGB, 8, 8, true);
    juce::MemoryOutputStream m; REQUIRE (juce::PNGImageFormat().writeImageToStream (i, m));
    auto data = m.getMemoryBlock();
    REQUIRE (folder["p.png"].replaceWithData (data.getData(), data.getSize()));
    CHECK (state::loadTable (folder["p.png"]).table);
    CHECK (state::importCycles ({ folder["a.wav"], folder["p.png"] }).error.isNotEmpty());
    for (size_t at : { 16u, 20u }) data[at + 1] = 1; // 65544 on each side
    REQUIRE (folder["p.png"].replaceWithData (data.getData(), data.getSize()));
    CHECK (state::loadTable (folder["p.png"]).error.contains ("large"));
    CHECK (state::withWav (folder["Pad 1.5"]).getFileName() == "Pad 1.5.wav"); CHECK (state::withWav (folder["x.wav"]) == folder["x.wav"]);
}
