#include "Helpers.h"
#include <catch2/catch_approx.hpp>
#include "UserFolder.h"
#include "core/Number.h"
#include "core/Recording.h"
#include "core/Stop.h"
#include "core/TableImport.h"
#include "state/InstrumentFile.h"
#include "state/SampleFile.h"
#include "state/State.h"
#include "ui/Editor.h"
#include <clocale>
#include <functional>
#include <juce_audio_formats/juce_audio_formats.h>
#include <random>
#include <thread>
using namespace luma;

namespace
{
using Shaped = std::function<double (double)>; // seconds -> value
std::shared_ptr<const Sample> made (const char* name, double rate, double seconds, const Shaped& f)
{
    std::vector<float> x (size_t (rate * seconds));
    for (size_t i = 0; i < x.size(); ++i) x[i] = float (f (double (i) / rate));
    auto y = x;
    return Sample::create (name, rate, std::move (x), std::move (y));
}
Shaped sine (double hz, double level = 0.5) { return [=] (double t) { return level * std::sin (2 * kPi * hz * t); }; }
void put (Engine& e, int p, float real) { e.setParam (p, registry()[size_t (p)].toNorm (real)); }
using Setup = std::function<void (Engine&, Patch&)>;
Rendered play (const Setup& how, double seconds, const std::vector<Note>& notes, int block = 256, double rate = 48000)
{
    Engine e; Patch p;
    put (e, P::osc (0, P::OscType), P::TypeSample); put (e, P::osc (0, P::OscLevel), 1); put (e, P::env (0, P::EnvAttack), 0); put (e, P::env (0, P::EnvSustain), 1); put (e, P::env (0, P::EnvRelease), 0.01f);
    how (e, p);
    e.setPatch (p);
    return render (e, rate, seconds, block, notes);
}
// What a pure tone does not explain, against the tone itself: clicks stand out of it.
double click (const std::vector<float>& x, double hz, double rate, size_t from, size_t to)
{
    const double c = 2 * std::cos (2 * kPi * hz / rate), whole = 0.5;
    double worst = 0;
    for (size_t i = std::max<size_t> (1, from); i + 1 < std::min (to, x.size()); ++i) worst = std::max (worst, std::fabs (double (x[i + 1]) - c * double (x[i]) + double (x[i - 1])));
    return 20 * std::log10 (worst / whole + 1e-12);
}
double level (const Rendered& r, double from, double to, double rate = 48000) { return analysis::level (r.l.data() + size_t (from * rate), size_t ((to - from) * rate)).rms; }
void writeWav (const juce::File& f, const Sample& s, int loopStart = -1, int loopEnd = -1, int root = -1)
{
    f.getParentDirectory().createDirectory(); f.deleteFile();
    juce::WavAudioFormat wav;
    std::unordered_map<juce::String, juce::String> meta;
    if (loopStart >= 0) { meta["NumSampleLoops"] = "1"; meta["Loop0Start"] = juce::String (loopStart); meta["Loop0End"] = juce::String (loopEnd); meta["Loop0Type"] = "0"; }
    if (root >= 0) meta["MidiUnityNote"] = juce::String (root);
    std::unique_ptr<juce::OutputStream> out = f.createOutputStream();
    auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (s.rate()).withNumChannels (2).withBitsPerSample (24).withMetadataValues (meta));
    REQUIRE (w != nullptr);
    const float* sides[] { s.channel (0), s.channel (1) };
    REQUIRE (w->writeFromFloatArrays (sides, 2, s.length()));
}
struct Home
{
    juce::File at = juce::File::createTempFile ("luma");
    UserFolder user { at };
    Home() { at.createDirectory(); }
    ~Home() { at.deleteRecursively(); }
};
}

TEST_CASE ("sample_reading", "[quick]")
{
    // Every way of looping, both directions, with and without a crossfade: a pure tone comes out pure.
    const auto s = made ("tone", 48000, 1, sine (1000));
    double worst = -300, off = 0;
    for (int mode = 0; mode < ReadMode::Count; ++mode)
        for (float speed : { 1.0f, 0.37f, -1.0f, 2.3f })
        {
            const bool turns = mode == ReadMode::PingPong || mode == ReadMode::Backward || mode == ReadMode::Tail;
            const auto r = play ([&] (Engine& e, Patch& p)
            {
                p.recordings[0].sample = s;
                put (e, P::osc (0, P::RecMode), float (mode)); put (e, P::osc (0, P::RecSpeed), speed);
                put (e, P::osc (0, P::RecLoopStart), 0.4f); put (e, P::osc (0, P::RecLoopEnd), 0.7f); put (e, P::osc (0, P::RecFade), 0.3f);
            }, 3, { { 0, 2.9, 60 } });
            const double hz = 1000 * std::fabs (double (speed));
            const double over = mode == ReadMode::OneShot ? 1 / std::fabs (double (speed)) - 0.005 : 2.8;
            INFO (mode << ", speed " << speed << (turns ? ", turns" : ""));
            const double c = click (r.l, hz, 48000, 480, size_t (std::min (over, 2.8) * 48000));
            CHECK (c < -60);
            worst = std::max (worst, c);
            off = std::max (off, std::fabs (analysis::cents (analysis::pitch (r.l.data() + 4800, size_t (std::min (0.3, over - 0.12) * 48000), 48000, hz), hz)));
            if (mode == ReadMode::OneShot) CHECK (level (r, over + 0.05, std::min (2.9, over + 0.5)) < 1e-6); else CHECK (level (r, 2.5, 2.8) == Catch::Approx (0.25).epsilon (0.01)); // half a volt of sine, 3 dB down in the main volume
        }
    measure ("sample_loops", worst, "<=", -60, "dB");
    measure ("sample_tuning", off, "<=", 1, "cents");
}

TEST_CASE ("A recording: pitch, root, tape stop, exit of the loop", "[quick]")
{
    const auto s = made ("tone", 44100, 2, sine (440));
    const auto with = [&] (const Setup& more, int key = 60, double seconds = 1) { return play ([&] (Engine& e, Patch& p) { p.recordings[0].sample = s; more (e, p); }, seconds, { { 0, 0.5, key } }); };
    const auto hz = [] (const Rendered& r, double at, double nearby) { return analysis::pitch (r.l.data() + size_t (at * 48000), 9600, 48000, nearby); };
    CHECK (std::fabs (hz (with ([] (Engine&, Patch&) {}, 67), 0.1, 660) - 440 * std::exp2 (7.0 / 12)) < 0.1);
    CHECK (std::fabs (hz (with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::RecRoot), 72); }, 67), 0.1, 330) - 440 * std::exp2 (-5.0 / 12)) < 0.1);
    CHECK (std::fabs (hz (with ([] (Engine& e, Patch&) { put (e, P::osc (0, P::OscKeyTrack), 0); }, 90), 0.1, 440) - 440) < 0.1);
    // Speed 0: the tape stops, without a click and without a constant left behind being heard as one.
    Engine e; Patch p; p.recordings[0].sample = s;
    p.routes[0] = Route(); p.routes[0].source = Source::ModWheel; p.routes[0].dest = P::osc (0, P::RecSpeed);
    e.setPatch (p); put (e, P::osc (0, P::OscType), P::TypeSample); put (e, P::matrix (0), -0.125f); // from 1 to 0 of -4..4
    e.prepare (48000);
    std::vector<float> l (48000), r (48000);
    std::vector<MidiEvent> ev { { 0, 0x90, 60, 100 }, { 12000, 0xB0, 1, 127 } };
    for (int pos = 0; pos < 48000; pos += 480) { std::vector<MidiEvent> now; for (auto m : ev) if (m.offset >= pos && m.offset < pos + 480) { m.offset -= pos; now.push_back (m); } { const AudioThreadScope watch; e.process (l.data() + pos, r.data() + pos, 480, now.data(), int (now.size()), {}); } }
    double move = 0; for (size_t i = 24000; i + 1 < 48000; ++i) move = std::max (move, std::fabs (double (l[i + 1] - l[i])));
    CHECK (move < 1e-4);
    // Out of the loop once the key is up: the end of the recording is heard.
    const auto tail = [&] (float leaves) { return play ([&] (Engine& e2, Patch& q) { q.recordings[0].sample = made ("two", 48000, 1, [] (double t) { return t < 0.5 ? 0.5 * std::sin (2 * kPi * 400 * t) : 0.5 * std::sin (2 * kPi * 1600 * t); }); put (e2, P::osc (0, P::RecMode), ReadMode::Forward); put (e2, P::osc (0, P::RecLoopStart), 0.1f); put (e2, P::osc (0, P::RecLoopEnd), 0.3f); put (e2, P::osc (0, P::RecLeave), leaves); put (e2, P::env (0, P::EnvRelease), 5); }, 2, { { 0, 0.6, 60 } }); };
    const auto stays = tail (0), goes = tail (1);
    CHECK (level (stays, 1.7, 1.9) > 0.01); CHECK (level (goes, 1.7, 1.9) < 1e-5);
    CHECK (std::fabs (hz (goes, 1.0, 1600) - 1600) < 2);
}

// Nothing left to read, nothing left to loop: the last 16 samples are what is read. The place in an empty loop was not a
// number: silence on a PC, not a number either at the output on a Mac.
TEST_CASE ("A recording read from its very end is still heard", "[quick]")
{
    const auto s = made ("buzz", 48000, 0.5, [] (double t) { return 0.5 * std::sin (2 * kPi * 3000 * t); }); // one cycle: 16 samples
    for (const int mode : { ReadMode::Forward, ReadMode::Backward, ReadMode::PingPong, ReadMode::Tail })
        for (const float speed : { 1.0f, -1.0f })
        {
            const auto r = play ([&] (Engine& e, Patch& p)
            {
                p.recordings[0].sample = s;
                put (e, P::osc (0, P::RecStart), 1); put (e, P::osc (0, P::RecEnd), 1); put (e, P::osc (0, P::RecMode), float (mode)); put (e, P::osc (0, P::RecSpeed), speed);
            }, 0.5, { { 0, 0.4, 60 } });
            bool sound = true; for (const auto* side : { &r.l, &r.r }) for (const float x : *side) sound &= std::isfinite (x);
            INFO ("mode " << mode << ", speed " << speed);
            CHECK (sound); CHECK (level (r, 0.1, 0.3) > 0.01);
        }
}

TEST_CASE ("Slices: where the attacks are, one for each key", "[quick]")
{
    // Eight strokes of noise, each followed by a tone of its own.
    std::mt19937 g (3); std::uniform_real_distribution<double> d (-1, 1);
    const auto s = made ("strokes", 48000, 2, [&] (double t) { const double k = std::floor (t * 4), u = t * 4 - k; return std::exp (-u * 6) * (0.3 * d (g) * std::exp (-u * 40) + 0.5 * std::sin (2 * kPi * 200 * (k + 2) * (u / 4))); });
    const auto v = recording::slices (*s, 0.1f);
    REQUIRE (v.size() == 8);
    for (size_t i = 0; i < 8; ++i) CHECK (std::fabs (v[i] * 2 - float (i) * 0.25f) < 0.004f);
    CHECK (recording::slices (*s, 1).size() <= 2);
    const auto with = [&] (int key, const Setup& more = {}) { return play ([&] (Engine& e, Patch& p) { p.recordings[0].sample = s; p.recordings[0].slices = v; put (e, P::osc (0, P::RecSlicing), P::SliceKeys); if (more) more (e, p); }, 1, { { 0, 0.9, key } }); };
    for (int k : { 0, 3, 7 })
    {
        const auto r = with (48 + k);
        CHECK (std::fabs (analysis::pitch (r.l.data() + 2400, 6000, 48000, 200 * (k + 2)) - 200 * (k + 2)) < 3); // as recorded, whatever the key
        CHECK (level (r, 0.27, 0.5) < 1e-5); // and it stops where the next one begins
    }
    CHECK (level (with (47), 0, 0.5) == 0); CHECK (level (with (56), 0, 0.5) == 0);
    CHECK (level (with (50, [] (Engine& e, Patch&) { put (e, P::osc (0, P::RecSliceToEnd), 1); }), 0.3, 0.5) > 0.01);
    // One slice for all the keys: the key gives the pitch.
    const auto one = with (72, [] (Engine& e, Patch&) { put (e, P::osc (0, P::RecSlicing), P::SliceOne); put (e, P::osc (0, P::RecSlice), 0.3f); });
    CHECK (std::fabs (analysis::pitch (one.l.data() + 1200, 4096, 48000, 1600) - 1600) < 12);
}

TEST_CASE ("Tools of the recordings", "[quick]")
{
    const auto s = made ("note", 44100, 2, [] (double t) { return 0.4 * std::exp (-t) * (std::sin (2 * kPi * 220 * t) + 0.5 * std::sin (2 * kPi * 440 * t)); });
    CHECK (std::fabs (analysis::cents (recording::pitchOf (*s), 220)) < 3);
    CHECK (recording::pitchOf (*made ("nothing", 48000, 1, [] (double) { return 0.0; })) == 0);
    CHECK (std::fabs (analysis::cents (recording::pitchOf (*made ("low rate", 1000, 8, sine (60))), 60)) < 10); // nothing is read before the first lag
    const auto l = recording::findLoop (*s, 0, 1);
    const double turns = double (l.end - l.start) * 2 * 220;
    CHECK (l.end - l.start > 0.15f); CHECK (std::fabs (turns - std::round (turns)) < 0.03);
    CHECK (recording::reverse (*recording::reverse (*s))->channel (0)[1234] == s->channel (0)[1234]);
    CHECK (recording::cut (*s, 0.25f, 0.5f)->length() == 22050);
    float top = 0; const auto n = recording::normalise (*s); for (int i = 0; i < n->length(); ++i) top = std::max (top, std::fabs (n->channel (0)[i]));
    CHECK (std::fabs (top - 1) < 1e-4f);
    CHECK (recording::fadeEdges (*s, 0.01)->channel (0)[0] == 0);
    CHECK (recording::noteInName ("Morning Bass F2") == 53); CHECK (recording::noteInName ("Ashes_Eb3") == 63); CHECK (recording::noteInName ("Ashes D#3") == 63);
    CHECK (recording::noteInName ("Bag") == -1); CHECK (recording::noteInName ("A long name") == -1); CHECK (recording::noteInName ("") == -1);
    // The key is written with its cents, and read back.
    const auto& root = registry()[size_t (P::osc (0, P::RecRoot))];
    CHECK (root.text (root.toNorm (60)) == "C3"); CHECK (root.text (root.toNorm (53.25f)) == "F2 +25 ct");
    for (float k : { 0.0f, 53.25f, 61.0f, 126.6f }) { float x = 0; REQUIRE (root.parse (root.text (root.toNorm (k)), x)); CHECK (std::fabs (root.toReal (x) - k) < 0.006f); }
}

TEST_CASE ("Numbers do not depend on the language of the host", "[quick]")
{
    for (const char* t : { "0", "-1.5", "3.14159265358979", "1e-7", ".5", "12.", "6.02e23", "0.1", "123456789012345678901234567890", "-0.000001234", "1e400" })
    {
        char *a = nullptr, *b = nullptr;
        const double x = readNumber (t, &a), y = std::strtod (t, &b);
        INFO (t);
        CHECK (a == b); CHECK ((x == y || std::fabs (x - y) <= std::fabs (y) * 5e-16));
    }
    for (const char* t : { "", "abc", "-", ".", "e5" }) { char* a = nullptr; readNumber (t, &a); CHECK (a == t); }
    char* rest = nullptr; readNumber (" 2.5e hello", &rest); CHECK (std::string (rest) == "e hello");
    const std::string before = std::setlocale (LC_NUMERIC, nullptr);
    for (const char* name : { "fr_FR.UTF-8", "de_DE.UTF-8", "fr-FR" })
        if (std::setlocale (LC_NUMERIC, name))
        {
            const auto& p = registry()[size_t (P::osc (0, P::OscFine))];
            CHECK (p.text (p.toNorm (12.5f)).find (',') == std::string::npos);
            float x = 0; CHECK (p.parse ("12.5", x)); CHECK (std::fabs (p.toReal (x) - 12.5f) < 0.01f);
            const auto z = sfz::parse ("<region> sample=a.wav volume=-6.5"); REQUIRE (z.regions.size() == 1);
            CHECK (std::fabs (sfz::zone (z.regions[0], nullptr, {}).gain - std::pow (10.0f, -6.5f / 20)) < 1e-4f);
        }
    std::setlocale (LC_NUMERIC, before.c_str());
}

// Closing the window waits for the thread that loads: it has to give up soon after being told.
TEST_CASE ("Long loads give up as soon as nobody waits for them", "[quick]")
{
    struct Asked { std::atomic<bool> stop { false }; Asked() { stopFlag = &stop; } ~Asked() { stopFlag = nullptr; } } asked;
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("luma-stop", ""); REQUIRE (folder.createDirectory().wasOk());
    const auto sfz = folder.getChildFile ("many.sfz");
    juce::String text; for (int i = 0; i < 100; ++i) text << "<region> sample=" << i << ".wav key=" << i << "\n";
    REQUIRE (sfz.replaceWithText (text));
    int regions = 0;
    const auto r = state::loadInstrument (sfz, {}, [&] (float) { if (++regions == 3) asked.stop = true; });
    CHECK (regions == 3); CHECK (r.instrument == nullptr);
    folder.deleteRecursively();

    // The same instrument, inside a preset; the attacks of a long recording.
    asked.stop = false;
    auto one = std::make_shared<Instrument>(); { Zone q; q.sample = made ("q", 48000, 0.1, sine (500)); one->zones.push_back (q); }
    juce::MemoryBlock d; REQUIRE (state::encodeInstrument (*one, d));
    const auto beat = made ("beat", 48000, 1, sine (300));
    CHECK (state::decodeInstrument (d.getData(), d.getSize()) != nullptr); CHECK (recording::attacks (*beat).rise.size() > 200);
    asked.stop = true;
    CHECK (state::decodeInstrument (d.getData(), d.getSize()) == nullptr); CHECK (recording::attacks (*beat).rise.empty());
    CHECK (Spectrum::of (beat, stopFlag) == nullptr);

    // The import of a table: the images that were not made yet stay empty.
    std::vector<float> x (48000); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * float (std::sin (2 * kPi * 220 * double (i) / 48000));
    const auto silent = [] (const table::Imported& r) { return std::all_of (r.frames.begin(), r.frames.end(), [] (float v) { return v == 0; }); };
    asked.stop = false; CHECK (! silent (table::fromAudio (x, 48000, table::Import::Fixed, 218)));
    asked.stop = true; const auto none = table::fromAudio (x, 48000, table::Import::Fixed, 218); CHECK (! none.frames.empty()); CHECK (silent (none));
}

// The three texts below are written the way three families of tools write theirs.
TEST_CASE ("SFZ: files from several origins", "[quick]")
{
    // By hand, with comments, one opcode after the other, names with spaces, sharps, backslashes.
    const auto a = sfz::parse ("// Piano\r\n/* on\r\n several lines */\r\n<control> default_path=Samples\\Soft Piano\\\r\n<global> ampeg_release=0.4\r\n<group> lovel=1 hivel=63 volume=-3\r\n"
                               "<region> sample=C4 soft.wav lokey=c4 hikey=d#4 pitch_keycenter=c4 // the middle\r\n<region> sample=G4 soft.wav key=67\r\n<group> lovel=64\r\n<region>sample=C4 loud.wav lokey=60 hikey=63 pitch_keycenter=60 tune=-12\r\n");
    REQUIRE (a.error.empty()); REQUIRE (a.regions.size() == 3); CHECK (a.ignored.empty());
    CHECK (sfz::samplePath (a.regions[0]) == "Samples/Soft Piano/C4 soft.wav");
    const auto z0 = sfz::zone (a.regions[0], nullptr, {}), z1 = sfz::zone (a.regions[1], nullptr, {}), z2 = sfz::zone (a.regions[2], nullptr, {});
    CHECK (z0.lowKey == 60); CHECK (z0.highKey == 63); CHECK (z0.root == 60); CHECK (z0.lowVelocity == 1); CHECK (z0.highVelocity == 63); CHECK (z0.env.release == 0.4f); CHECK (std::fabs (z0.gain - 0.7079f) < 1e-3f);
    CHECK (z1.lowKey == 67); CHECK (z1.highKey == 67); CHECK (z1.root == 67);
    CHECK (z2.highVelocity == 127); CHECK (z2.lowVelocity == 64); CHECK (z2.gain == 1); CHECK (std::fabs (z2.tune + 0.12f) < 1e-6f);

    // From a converter: one opcode on each line, <master>, #define, #include, round robin, loops.
    const auto b = sfz::parse ("#define $KEY 48\n#define $REL 1.5\n<master>\nampeg_release=$REL\n#include \"parts/rr.sfz\"\n<group>\nkey=$KEY\nseq_length=2\n<region>\nseq_position=1\nsample=../rr/a 1.flac\n<region>\nseq_position=2\nsample=../rr/a 2.flac\nloop_mode=loop_continuous\nloop_start=100\nloop_end=899\noffset=10\nend=949\n",
        [] (const std::string& f, std::string& t) { t = "<global>\nampeg_attack=0.01\n<master>\nampeg_release=2\n"; return f == "parts/rr.sfz"; });
    REQUIRE (b.regions.size() == 2);
    const auto s = made ("x", 48000, 1000.0 / 48000, sine (1000));
    const auto y = sfz::zone (b.regions[1], s, {});
    CHECK (y.sequence == 2); CHECK (y.position == 2); CHECK (y.lowKey == 48); CHECK (y.loop == Zone::Loop); CHECK (std::fabs (y.loopStart - 0.1f) < 1e-6f); CHECK (std::fabs (y.loopEnd - 0.9f) < 1e-6f); CHECK (std::fabs (y.start - 0.01f) < 1e-6f); CHECK (std::fabs (y.end - 0.95f) < 1e-6f);
    CHECK (y.env.attack == 0.01f); CHECK (y.env.release == 2);

    // From an old editor: old names of the opcodes, chance, what is not followed, keys below everything.
    const auto c = sfz::parse ("<region> sample=k.wav loopmode=loop_sustain loopstart=0 loopend=10 lorand=0 hirand=0.5 cutoff=800 fil_type=lpf_2p\n<region> sample=r.wav trigger=release\n<region> sample=*sine\n<region> sample=k.wav lokey=-1 hikey=-1 locc64=64\n");
    REQUIRE (c.regions.size() == 2);
    CHECK (sfz::zone (c.regions[0], s, {}).loop == Zone::Sustain); CHECK (sfz::zone (c.regions[1], s, {}).lowKey > 127);
    CHECK (std::find (c.ignored.begin(), c.ignored.end(), "cutoff") != c.ignored.end()); CHECK (std::find (c.ignored.begin(), c.ignored.end(), "trigger=release") != c.ignored.end());
    // What a WAV file says of itself serves when the text says nothing.
    const auto own = sfz::zone (sfz::parse ("<region> sample=a.wav pitch_keycenter=sample").regions[0], s, { 100, 499, 55, 0 });
    CHECK (own.root == 55); CHECK (own.loop == Zone::Loop); CHECK (own.loopEnd == 0.5f);

    CHECK (! sfz::parse ("").error.empty()); CHECK (! sfz::parse ("<region> key=60").error.empty()); CHECK (! sfz::parse ("#include \"no.sfz\"").error.empty());
    CHECK (! sfz::parse ("#include \"me.sfz\"", [] (const std::string&, std::string& t) { t = "#include \"me.sfz\""; return true; }).error.empty());

    // Written and read again: the same zone.
    auto z = y; z.pan = -0.25f; z.velocity = 0.5f; z.tune = 0.07f; z.lowRandom = 0.25f;
    const auto again = sfz::zone (sfz::parse (sfz::write (z, "0")).regions[0], s, {});
    CHECK (again.lowKey == z.lowKey); CHECK (again.start == z.start); CHECK (again.end == z.end); CHECK (again.loopStart == z.loopStart); CHECK (again.loopEnd == z.loopEnd); CHECK (std::fabs (again.gain - z.gain) < 1e-6f); CHECK (std::fabs (again.tune - z.tune) < 1e-6f); CHECK (again.env == z.env); CHECK (again.pan == z.pan); CHECK (again.lowRandom == z.lowRandom); CHECK (again.position == z.position);

    // Anything at all: no crash, no endless work.
    std::mt19937 g (5);
    const std::string bits[] = { "<region>", "<group>", "<", ">", "=", "sample=", "key=", " ", "\n", "$A", "#define $A $A$A", "#define $B $A", "//", "/*", "*/", "c#9", "-1", "1e999", "\\", "\"", "#include \"x\"", "end=-1", "lokey=" };
    for (int i = 0; i < 3000; ++i)
    {
        std::string t; for (int k = int (g() % 40); k-- > 0;) t += bits[g() % std::size (bits)];
        for (auto& r : sfz::parse (t, [] (const std::string&, std::string& o) { o = "<region> sample=b"; return true; }).regions) { const auto q = sfz::zone (r, s, {}); CHECK (q.start <= 1); CHECK (std::isfinite (q.gain)); }
    }
}

TEST_CASE ("An instrument: the right recording for each note", "[quick]")
{
    auto i = std::make_shared<Instrument>();
    const auto zone = [&] (double hz, int lo, int hi, int root, int v0 = 0, int v1 = 127) { Zone z; z.sample = made ("z", 48000, 1, sine (hz, 0.4)); z.lowKey = lo; z.highKey = hi; z.root = float (root); z.lowVelocity = v0; z.highVelocity = v1; z.velocity = 0; i->zones.push_back (z); return i->zones.size() - 1; };
    zone (440, 0, 59, 48); zone (1000, 60, 71, 60, 0, 63); zone (1500, 60, 71, 60, 64, 127);
    const auto r1 = zone (700, 80, 80, 80), r2 = zone (900, 80, 80, 80);
    i->zones[r1].sequence = i->zones[r2].sequence = 2; i->zones[r2].position = 2;
    const auto with = [&] (const std::vector<Note>& n, const Setup& more = {}, double seconds = 1) { return play ([&] (Engine& e, Patch& p) { p.recordings[0].instrument = i; put (e, P::osc (0, P::OscType), P::TypeMultisample); if (more) more (e, p); }, seconds, n); };
    const auto nearby = [] (const Rendered& r, double at, double hz) { return std::fabs (analysis::pitch (r.l.data() + size_t (at * 48000), 8192, 48000, hz) - hz) < 0.3; };
    CHECK (nearby (with ({ { 0, 0.8, 48, 100 } }), 0.1, 440)); CHECK (nearby (with ({ { 0, 0.8, 53, 100 } }), 0.1, 440 * std::exp2 (5.0 / 12)));
    CHECK (nearby (with ({ { 0, 0.8, 60, 40 } }), 0.1, 1000)); CHECK (nearby (with ({ { 0, 0.8, 60, 90 } }), 0.1, 1500));
    CHECK (level (with ({ { 0, 0.8, 75, 90 } }), 0, 0.5) == 0);
    // Each its turn.
    const auto turns = with ({ { 0, 0.3, 80 }, { 0.4, 0.7, 80 }, { 0.8, 1.1, 80 } }, {}, 1.3);
    const bool first = nearby (turns, 0.05, 700);
    CHECK (nearby (turns, 0.05, first ? 700 : 900)); CHECK (nearby (turns, 0.45, first ? 900 : 700)); CHECK (nearby (turns, 0.85, first ? 700 : 900));
    // Timbre: the recording of another key, at the pitch of this one.
    CHECK (nearby (with ({ { 0, 0.8, 58, 100 } }, [] (Engine& e, Patch&) { put (e, P::osc (0, P::SetTimbre), 12); }), 0.1, 1500 * std::exp2 (-2.0 / 12)));
    // The envelope of the zone, then ours in its place.
    i->zones[0].env.attack = 0.4f; i->zones[0].env.release = 0.2f;
    const auto slow = with ({ { 0, 0.6, 48 } }, [] (Engine& e, Patch&) { put (e, P::env (0, P::EnvRelease), 2); });
    CHECK (level (slow, 0.04, 0.06) < 0.25 * level (slow, 0.45, 0.55)); CHECK (level (slow, 0.85, 0.95) < 1e-6);
    const auto ours = with ({ { 0, 0.6, 48 } }, [] (Engine& e, Patch&) { put (e, P::osc (0, P::SetOwnEnv), 1); put (e, P::osc (0, P::SetDelay), 0.2f); });
    CHECK (level (ours, 0, 0.19) == 0); CHECK (level (ours, 0.25, 0.5) == Catch::Approx (0.2).epsilon (0.01));
    // Louder when it is played louder.
    i->zones[0].env = {}; i->zones[0].velocity = 1;
    CHECK (std::fabs (level (with ({ { 0, 0.5, 48, 127 } }), 0.1, 0.4) / level (with ({ { 0, 0.5, 48, 64 } }), 0.1, 0.4) - std::pow (127.0 / 64, 2)) < 0.05);
}

TEST_CASE ("Recordings: whatever the block, and never an allocation", "[quick]")
{
    const auto s = made ("rich", 44100, 1, [] (double t) { return 0.2 * std::sin (2 * kPi * 200 * t) + 0.2 * std::sin (2 * kPi * 777 * t) * std::exp (-t); });
    auto i = std::make_shared<Instrument>();
    for (int k = 0; k < 6; ++k) { Zone z; z.sample = s; z.loop = k % 3; z.loopStart = 0.2f; z.loopEnd = 0.6f; z.pan = float (k) * 0.3f - 0.8f; z.env.attack = 0.01f * float (k); z.env.release = 0.1f; i->zones.push_back (z); }
    const Setup everything = [&] (Engine& e, Patch& p)
    {
        for (int o = 0; o < 3; ++o)
        {
            p.recordings[size_t (o)] = { s, { 0, 0.2f, 0.4f, 0.7f }, i };
            put (e, P::osc (o, P::OscOn), 1); put (e, P::osc (o, P::OscType), float (o == 1 ? P::TypeMultisample : P::TypeSample)); put (e, P::osc (o, P::OscUnison), float (1 + 3 * o)); put (e, P::osc (o, P::OscLevel), 0.4f);
            put (e, P::osc (o, P::RecMode), float (3 - o)); put (e, P::osc (o, P::RecLoopStart), 0.3f); put (e, P::osc (o, P::RecLoopEnd), 0.6f); put (e, P::osc (o, P::RecRandom), 0.1f);
        }
        put (e, P::osc (2, P::RecSlicing), P::SliceOne);
        put (e, P::osc (0, P::warp (0, P::WarpKind)), WarpMode::LowPass); put (e, P::osc (0, P::warp (0, P::WarpAmount)), 0.6f);
        put (e, P::osc (0, P::warp (1, P::WarpKind)), float (WarpMode::Pd + NodeB)); put (e, P::osc (0, P::warp (1, P::WarpAmount)), 0.3f);
        put (e, P::osc (1, P::warp (0, P::WarpKind)), float (WarpMode::Fm + NodeC)); put (e, P::osc (1, P::warp (0, P::WarpAmount)), 0.2f);
        put (e, P::osc (2, P::warp (0, P::WarpKind)), WarpMode::Tube); put (e, P::osc (2, P::warp (0, P::WarpAmount)), 0.5f);
        for (int r = 0; r < 4; ++r) { p.routes[size_t (r)].source = Source::Lfo1 + r % 2; p.routes[size_t (r)].dest = P::osc (r % 3, std::array { int (P::RecStart), int (P::RecSpeed), int (P::RecLoopEnd), int (P::RecFade) }[size_t (r)]); put (e, P::matrix (r), 0.2f); }
    };
    const std::vector<Note> notes { { 0, 0.5, 48 }, { 0.1234, 0.8, 60 }, { 0.3, 0.31, 63 }, { 0.6, 1.2, 55 } };
    const int before = AudioThreadScope::violations();
    const auto a = play (everything, 1.5, notes, 512);
    CHECK (analysis::level (a.l.data(), a.l.size()).rms > 0.01);
    double worst = -300;
    for (int block : { 1, 37, 1024 }) { const auto b = play (everything, 1.5, notes, block); worst = std::max ({ worst, analysis::differenceDb (a.l, b.l), analysis::differenceDb (a.r, b.r) }); }
    CHECK (AudioThreadScope::violations() == before);
    measure ("sample_blocks", worst, "<=", -100, "dB");
}

TEST_CASE ("sample_change", "[quick]")
{
    // A recording is loaded while notes are held: those of the other oscillators do not notice, and nothing clicks.
    const auto one = made ("one", 48000, 1, sine (500)), two = made ("two", 48000, 1, sine (500));
    const auto run = [&] (bool changes, bool other)
    {
        Engine e; Patch p; p.recordings[0].sample = one;
        put (e, P::osc (0, P::OscType), P::TypeSample); put (e, P::osc (0, P::OscOn), other ? 0 : 1); put (e, P::osc (0, P::RecMode), ReadMode::Forward); put (e, P::osc (0, P::RecFade), 0.2f);
        put (e, P::osc (1, P::OscOn), other ? 1 : 0); put (e, P::osc (1, P::OscPhaseRandom), 0);
        e.setPatch (p); e.prepare (48000);
        std::vector<float> l (96000), r (96000);
        const MidiEvent on { 0, 0x90, 60, 100 };
        for (int pos = 0; pos < 96000; pos += 480)
        {
            if (changes && pos == 24000) { p.recordings[0].sample = two; e.setPatch (p); }
            if (changes && pos == 48000) { auto i = std::make_shared<Instrument>(); Zone z; z.sample = one; z.loop = Zone::Loop; z.loopStart = 0.25f; z.loopEnd = 0.75f; z.velocity = 0; i->zones.push_back (z); p.recordings[0].instrument = i; e.setPatch (p); put (e, P::osc (0, P::OscType), P::TypeMultisample); }
            if (changes && pos == 72000) put (e, P::osc (0, P::OscType), P::TypeSample);
            e.collect();
            const AudioThreadScope watched;
            { const AudioThreadScope watch; e.process (l.data() + pos, r.data() + pos, 480, &on, pos == 0 ? 1 : 0, {}); }
        }
        return l;
    };
    CHECK (analysis::differenceDb (run (true, true), run (false, true)) < -200);
    const auto x = run (true, false);
    CHECK (analysis::level (x.data() + 86400, 4800).rms > 0.05); // and the note that is held plays the new one
    measure ("click_sample_change", click (x, 500, 48000, 4800, 96000), "<=", -60, "dB");
}

TEST_CASE ("Instruments on the disk, and in a sound", "[quick]")
{
    const Home home;
    const auto pad = made ("pad", 48000, 0.5, sine (440)), bell = made ("bell", 44100, 0.25, sine (880));
    const auto folder = home.at.getChildFile ("elsewhere/Set");
    writeWav (folder.getChildFile ("Samples/Pad A.wav"), *pad, 4800, 14399, 69); writeWav (folder.getChildFile ("Samples/bell.wav"), *bell);
    const auto file = folder.getChildFile ("Set.sfz");
    REQUIRE (file.replaceWithText ("<control> default_path=samples\\\n<region> sample=pad a.WAV hikey=70 pitch_keycenter=69\n<region> sample=Bell.wav lokey=71 pitch_keycenter=81\n")); // the case is that of another system
    const auto r = state::loadInstrument (file);
    REQUIRE (r.instrument); CHECK (r.error.isEmpty()); CHECK (r.missing.isEmpty()); REQUIRE (r.instrument->zones.size() == 2);
    CHECK (r.instrument->zones[0].loop == Zone::Loop); CHECK (std::fabs (r.instrument->zones[0].loopStart - 0.2f) < 1e-4f);

    // With the sound, or only named; both come back the same.
    Sound s; for (auto& p : registry()) s.values.push_back (p.defaultNorm());
    s.patch.recordings[1] = { pad, { 0, 0.5f }, r.instrument };
    for (bool embed : { true, false })
    {
        state::Extras x; x.embed = embed;
        juce::MemoryBlock data; state::write (s, x, data);
        Sound t; REQUIRE (state::read (data.getData(), int (data.getSize()), t, x));
        CHECK (x.missing.isEmpty());
        juce::String error; const auto original = state::loadSample (folder.getChildFile ("Samples/Pad A.wav"), error); REQUIRE (original);
        const auto& a = t.patch.recordings[1];
        REQUIRE (a.sample); REQUIRE (a.instrument); CHECK (a.slices == s.patch.recordings[1].slices); CHECK (a.sample->length() == pad->length()); for (int i = 0; i < 100; ++i) CHECK (std::fabs (a.sample->channel (0)[i] - original->channel (0)[i]) < 3e-7f); // a step of 24 bits
        REQUIRE (a.instrument->zones.size() == 2); CHECK (a.instrument->name == "Set"); CHECK (a.instrument->zones[1].lowKey == 71); CHECK (a.instrument->zones[0].loopEnd == r.instrument->zones[0].loopEnd);
        // Cut anywhere: refused, never a crash.
        for (size_t n = 0; n < data.getSize(); n += 1 + data.getSize() / 97) { Sound u; state::Extras y; state::read (data.getData(), int (n), u, y); }
    }
    // Moved: said so, kept in mind, and found in another folder.
    state::Extras x; x.embed = false;
    juce::MemoryBlock data; state::write (s, x, data);
    const auto moved = home.at.getChildFile ("moved");
    REQUIRE (folder.getChildFile ("Samples").moveFileTo (moved));
    const auto gone = state::loadInstrument (file);
    CHECK (! gone.instrument); INFO (gone.error); CHECK (gone.error.containsIgnoreCase ("pad a")); CHECK (gone.missing.size() == 2);
    const auto found = state::loadInstrument (file, moved);
    REQUIRE (found.instrument); CHECK (found.instrument->zones.size() == 2);
    REQUIRE (moved.getChildFile ("bell.wav").replaceWithText ("not a sound"));
    const auto part = state::loadInstrument (file, moved);
    REQUIRE (part.instrument); CHECK (part.instrument->zones.size() == 1); CHECK (part.missing.size() == 1);
    REQUIRE (file.deleteFile());
    Sound t; REQUIRE (state::read (data.getData(), int (data.getSize()), t, x));
    CHECK (x.missing.size() == 1); REQUIRE (t.patch.recordings[1].instrument); CHECK (t.patch.recordings[1].instrument->zones.empty());
    juce::MemoryBlock again; state::write (t, x, again); Sound u; REQUIRE (state::read (again.getData(), int (again.getSize()), u, x)); REQUIRE (u.patch.recordings[1].instrument); CHECK (u.patch.recordings[1].instrument->file == r.instrument->file);
    CHECK (state::findInstrument ("//server/x.sfz") == juce::File()); CHECK (state::findInstrument ("../../x.sfz") == juce::File());
}

TEST_CASE ("The oscillator with recordings, on screen", "[quick]")
{
    const Home home;
    writeWav (state::sampleFolder().getChildFile ("Hum F2.wav"), *made ("hum", 48000, 1, sine (174.614)));
    writeWav (state::instrumentFolder().getChildFile ("Keys/a.wav"), *made ("a", 48000, 0.3, sine (440)));
    REQUIRE (state::instrumentFolder().getChildFile ("Keys/Keys.sfz").replaceWithText ("<region> sample=a.wav pitch_keycenter=69"));
    { const auto r = state::loadInstrument (state::instrumentFolder().getChildFile ("Keys/Keys.sfz")); INFO (r.error); REQUIRE (r.instrument); }
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    auto& e = dynamic_cast<Editor&> (*window);
    const auto wait = [&] (auto&& done) { for (int i = 0; i < 1000; ++i) { e.frame(); if (done()) return true; std::this_thread::sleep_for (std::chrono::milliseconds (5)); } return false; };
    OscPanel* panel = nullptr;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* o = dynamic_cast<OscPanel*> (&c); o && ! panel) panel = o; for (auto* k : c.getChildren()) look (*k); };
    look (e.content);
    REQUIRE (panel);
    const auto value = [&] (int q) { auto& x = p.parameter (P::osc (0, q)); return x.info().toReal (x.getValue()); };
    panel->filesDropped ({ state::instrumentFolder().getChildFile ("Keys/Keys.sfz").getFullPathName() }, 0, 0);
    REQUIRE (wait ([&] { return p.patch().recordings[0].instrument != nullptr; })); CHECK (value (P::OscType) == P::TypeMultisample);
    panel->filesDropped ({ state::sampleFolder().getChildFile ("Hum F2.wav").getFullPathName() }, 0, 0);
    REQUIRE (wait ([&] { return p.patch().recordings[0].sample != nullptr; }));
    CHECK (value (P::OscType) == P::TypeSample); CHECK (value (P::RecRoot) == 53); // its name says so
    REQUIRE (p.undo()); CHECK (value (P::OscType) == P::TypeMultisample); REQUIRE (p.redo()); e.frame();
    RecordingView* view = nullptr;
    const std::function<void (juce::Component&)> find = [&] (juce::Component& c) { if (auto* v = dynamic_cast<RecordingView*> (&c); v && ! view) view = v; for (auto* k : c.getChildren()) find (*k); };
    find (*panel);
    REQUIRE (view); REQUIRE (e.content.ui.visible (*view));
    view->findRoot(); REQUIRE (wait ([&] { return std::fabs (value (P::RecRoot) - 53) < 0.05f && value (P::RecRoot) != 53; }));
    view->loopItself(); REQUIRE (wait ([&] { return value (P::RecMode) == ReadMode::Forward; })); CHECK (value (P::RecLoopEnd) > value (P::RecLoopStart));
    view->slice (8); REQUIRE (wait ([&] { return p.patch().recordings[0].slices.size() == 8; })); CHECK (value (P::RecSlicing) == P::SliceKeys);
    // A mark is dragged: one step of undo, and it lands where the sound crosses zero.
    p.setParam (P::osc (0, P::RecSlicing), 0); e.frame();
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    const auto at = [&] (float x, float y, juce::Point<float> from) { return juce::MouseEvent (mouse, { x, y }, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, view, view, juce::Time(), from, juce::Time(), 1, true); };
    const float y = float (view->getHeight()) * 0.8f;
    view->mouseDown (at (6, y, { 6, y })); view->mouseDrag (at (80, y, { 6, y })); view->mouseUp (at (80, y, { 6, y }));
    const float start = value (P::RecStart);
    CHECK (start > 0.02f); CHECK (std::fabs (p.patch().recordings[0].sample->channel (0)[int (start * 48000 + 0.5f)]) < 0.03f);
    REQUIRE (p.undo()); CHECK (value (P::RecStart) == 0);
    for (auto c : { RecordingView::Change::Reverse, RecordingView::Change::Normalise, RecordingView::Change::FadeEdges, RecordingView::Change::Trim })
    {
        const auto old = p.patch().recordings[0].sample;
        view->change (c); REQUIRE (wait ([&] { return p.patch().recordings[0].sample != old; }));
    }
    view->toWavetable (table::Import::Average); REQUIRE (wait ([&] { return value (P::OscType) == P::TypeWavetable; })); CHECK (p.patch().tables[0] != Wavetable::basicShapes());
}

TEST_CASE ("SFZ: turns for each key, one shot, tracking, too many at once", "[quick]")
{
    // K H K H: each of them alternates.
    auto i = std::make_shared<Instrument>();
    for (int k : { 48, 60 }) for (int turn : { 1, 2 }) { Zone z; z.sample = made ("z", 48000, 0.3, sine ((k == 48 ? 500 : 900) + 200 * turn)); z.lowKey = z.highKey = z.root = float (k) == 48 ? 48 : 60; z.sequence = 2; z.position = turn; z.velocity = 0; i->zones.push_back (z); }
    const auto with = [&] (const std::shared_ptr<Instrument>& x, const std::vector<Note>& n, double seconds, const Setup& more = {}) { return play ([&] (Engine& e, Patch& p) { p.recordings[0].instrument = x; put (e, P::osc (0, P::OscType), P::TypeMultisample); if (more) more (e, p); }, seconds, n); };
    // Which of the two is heard: the other one must be far below, or neither counts. A foot of the spectrum of one may peak at the other.
    const auto hz = [] (const Rendered& r, double at, double low, double high)
    {
        const float* x = r.l.data() + size_t (at * 48000);
        const auto level = [&] (double f) { std::complex<double> s; for (int i = 0; i < 4096; ++i) s += double (x[i]) * (0.5 - 0.5 * std::cos (2 * 3.14159265358979 * i / 4096)) * std::polar (1.0, -2 * 3.14159265358979 * f * i / 48000); return std::abs (s); };
        const double a = level (low), b = level (high), f = a > b ? low : high;
        return std::max (a, b) > 100 * std::min (a, b) && std::fabs (analysis::pitch (x, 4096, 48000, f) - f) < 1 ? f : 0.0;
    };
    std::vector<Note> beat; for (int k = 0; k < 8; ++k) beat.push_back ({ k * 0.2, k * 0.2 + 0.15, k % 2 ? 60 : 48 });
    const auto r = with (i, beat, 1.8);
    for (int k = 0; k < 6; ++k) { const double a = hz (r, k * 0.2 + 0.02, k % 2 ? 1100 : 700, k % 2 ? 1300 : 900), b = hz (r, (k + 2) * 0.2 + 0.02, k % 2 ? 1100 : 700, k % 2 ? 1300 : 900); CAPTURE (k, a, b); CHECK (a > 0); CHECK (b > 0); CHECK (a != b); }
    // One shot: a short key, and it is still heard to its end, as long as the envelope of the sound lets it.
    const auto drum = [&] (const char* mode)
    {
        auto x = std::make_shared<Instrument>();
        const auto text = sfz::parse (std::string ("<region> sample=a key=60 pitch_keytrack=0 loop_mode=") + mode, {});
        x->zones.push_back (sfz::zone (text.regions.at (0), made ("a", 48000, 0.6, sine (700)), {}));
        const auto again = sfz::parse (sfz::write (x->zones[0], "a"), {});
        CHECK (sfz::zone (again.regions.at (0), x->zones[0].sample, {}) == x->zones[0]);
        return x;
    };
    const Setup lasts = [] (Engine& e, Patch&) { put (e, P::env (0, P::EnvRelease), 5); };
    CHECK (level (with (drum ("one_shot"), { { 0, 0.02, 60 } }, 1, lasts), 0.4, 0.55) > 0.05);
    CHECK (level (with (drum ("no_loop"), { { 0, 0.02, 60 } }, 1, lasts), 0.4, 0.55) < 1e-5);
    // The keys do not matter for it, the tuning does.
    const auto up = with (drum ("one_shot"), { { 0, 0.5, 60 } }, 0.6, [] (Engine& e, Patch&) { put (e, P::osc (0, P::OscSemi), 7); });
    CHECK (std::fabs (analysis::pitch (up.l.data() + 4800, 8192, 48000, 700 * std::exp2 (7.0 / 12)) - 700 * std::exp2 (7.0 / 12)) < 0.5);
    // Any number is survived: far keys, a huge tracking, no speed.
    for (float speed : { 0.0f, 1.0f, -4.0f })
    {
        auto x = drum ("no_loop"); x->zones[0].track = 12; x->zones[0].lowKey = 0; x->zones[0].highKey = 127; x->zones[0].root = 0; x->zones[0].tune = 200;
        const auto y = with (x, { { 0, 0.2, 127 } }, 0.3, [&] (Engine& e, Patch&) { put (e, P::osc (0, P::RecSpeed), speed); put (e, P::osc (0, P::OscCoarse), 64); });
        CHECK (analysis::level (y.l.data(), y.l.size()).nan == 0);
    }
    // Four at once, repeated without legato: the ones on their way out are not cut.
    auto four = std::make_shared<Instrument>();
    for (int k = 0; k < 4; ++k) { Zone z; z.sample = made ("s", 48000, 3, sine (500, 0.1)); z.velocity = 0; z.loop = Zone::Loop; four->zones.push_back (z); }
    CHECK_FALSE (four->tooMany());
    const auto mono = with (four, { { 0, 1, 60 }, { 0.3, 1, 60 }, { 0.5, 1, 60 } }, 1, [] (Engine& e, Patch&) { put (e, P::Mono, 1); });
    CHECK (click (mono.l, 500, 48000, 2400, 45000) < -40);
    four->zones.push_back (four->zones[0]); CHECK (four->tooMany());
}

TEST_CASE ("Out of a loop on its way back: it still goes on to the end", "[quick]")
{
    for (int mode : { int (ReadMode::Backward), int (ReadMode::PingPong) })
        for (double up : { 0.45, 0.6, 0.75 })
        {
            CAPTURE (mode, up);
            const auto r = play ([&] (Engine& e, Patch& p)
            {
                p.recordings[0].sample = made ("two", 48000, 1, [] (double t) { return 0.5 * std::sin (2 * kPi * (t < 0.5 ? 400 : 1600) * t); });
                put (e, P::osc (0, P::RecMode), float (mode)); put (e, P::osc (0, P::RecLoopStart), 0.1f); put (e, P::osc (0, P::RecLoopEnd), 0.3f); put (e, P::osc (0, P::RecFade), 0); put (e, P::osc (0, P::RecLeave), 1); put (e, P::env (0, P::EnvRelease), 10);
            }, 3, { { 0, up, 60 } });
            size_t last = r.l.size(); while (last > 0 && std::fabs (r.l[last - 1]) < 1e-4f) --last;
            REQUIRE (last > 24000); CHECK (last < 120000);
            CHECK (std::fabs (analysis::pitch (r.l.data() + last - 12000, 8192, 48000, 1600) - 1600) < 3);
        }
}

TEST_CASE ("From a wavetable to recordings while a key is held", "[quick]")
{
    auto i = std::make_shared<Instrument>(); { Zone z; z.sample = made ("z", 48000, 3, sine (700)); i->zones.push_back (z); }
    for (int type : { P::TypeSample, P::TypeMultisample })
    {
        Engine e; Patch p; p.recordings[0].sample = made ("s", 48000, 3, sine (700)); p.recordings[0].instrument = i;
        e.setPatch (p); e.prepare (48000); put (e, P::env (0, P::EnvRelease), 0.001f);
        std::vector<float> l (48000), r (48000);
        const MidiEvent on { 0, 0x90, 60, 100 }, off { 0, 0x80, 60, 0 };
        for (int b = 0; b < 100; ++b)
        {
            if (b == 50) put (e, P::osc (0, P::OscType), float (type));
            { const AudioThreadScope watch; e.process (l.data() + b * 480, r.data() + b * 480, 480, b == 10 ? &off : &on, b == 0 || b == 10 || b == 20 ? 1 : 0, {}); } // the same voice, a second time
        }
        CAPTURE (type);
        CHECK (std::fabs (analysis::pitch (l.data() + 30000, 8192, 48000, 700) - 700) < 1);
    }
}

TEST_CASE ("Recordings of an instrument that are elsewhere: same names, kept in a sound, in packs", "[quick]")
{
    const Home home;
    const auto there = home.at.getChildFile ("Disk/Library"), here = home.at.getChildFile ("Set/two.sfz");
    writeWav (there.getChildFile ("Soft/C4.wav"), *made ("a", 48000, 0.3, sine (500))); writeWav (there.getChildFile ("Loud/C4.wav"), *made ("b", 48000, 0.3, sine (900)));
    here.getParentDirectory().createDirectory();
    REQUIRE (here.replaceWithText ("<region> sample=Soft/C4.wav hivel=63 cutoff=100\n<region> sample=Loud\\C4.wav lovel=64\n"));
    const auto none = state::loadInstrument (here); CHECK (! none.instrument); CHECK (none.missing.size() == 2);
    const auto found = state::loadInstrument (here, home.at.getChildFile ("Disk"));
    REQUIRE (found.instrument); REQUIRE (found.instrument->zones.size() == 2);
    const auto pitch = [] (const Zone& z, double hz) { return analysis::pitch (z.sample->channel (0) + 100, 8192, 48000, hz); };
    CHECK (std::fabs (pitch (found.instrument->zones[0], 500) - 500) < 2); CHECK (std::fabs (pitch (found.instrument->zones[1], 900) - 900) < 2);
    CHECK (found.instrument->ignored == std::vector<std::string> { "cutoff" });
    // Only named: the folder comes back too.
    Sound s; s.values.assign (size_t (P::Count), 0); for (size_t k = 0; k < s.values.size(); ++k) s.values[k] = registry()[k].defaultNorm();
    s.patch.recordings[0].instrument = found.instrument;
    state::Extras x; x.embed = false; juce::MemoryBlock b; state::write (s, x, b);
    Sound t; REQUIRE (state::read (b.getData(), int (b.getSize()), t, x)); CHECK (x.missing.isEmpty());
    REQUIRE (t.patch.recordings[0].instrument); CHECK (t.patch.recordings[0].instrument->zones.size() == 2);
    // Large: a project names it, a preset with its content inside carries it.
    auto large = std::make_shared<Instrument> (*found.instrument);
    { Zone z; z.sample = made ("long", 48000, 180, sine (300)); large->zones.push_back (z); }
    s.patch.recordings[0].instrument = large;
    state::Extras y; juce::MemoryBlock project; state::write (s, y, project);
    const auto preset = home.at.getChildFile ("Presets/Large.luma"); REQUIRE (state::savePreset (preset, s, true).wasOk());
    CHECK (preset.getSize() > juce::int64 (project.getSize()) + 1000000);
    REQUIRE (home.at.getChildFile ("Set").deleteRecursively());
    Sound u; juce::StringArray missing; REQUIRE (state::loadPreset (preset, u, missing).wasOk()); CHECK (missing.isEmpty()); CHECK (u.patch.recordings[0].instrument->zones.size() == 3); CHECK (u.patch.recordings[0].instrument->ignored == found.instrument->ignored);
    // Some are missing: the rest is not written as if it were the whole.
    auto part = std::make_shared<Instrument> (*found.instrument); part->missing = 1; s.patch.recordings[0].instrument = part;
    juce::MemoryBlock c; state::Extras z; state::write (s, z, c); CHECK (c.getSize() < 40000);
    // A region that is switched off, in a damaged sound: nothing to click on.
    auto odd = std::make_shared<Instrument>(); { Zone q; q.sample = made ("q", 48000, 0.1, sine (500)); q.end = 0; odd->zones.push_back (q); }
    juce::MemoryBlock d; REQUIRE (state::encodeInstrument (*odd, d)); const auto back = state::decodeInstrument (d.getData(), d.getSize()); REQUIRE (back); for (auto& q : back->zones) CHECK (q.sample != nullptr);
}

TEST_CASE ("On screen: slices that are asked for, an instrument whose recordings are elsewhere", "[quick]")
{
    const Home home;
    writeWav (state::sampleFolder().getChildFile ("Beat.wav"), *made ("beat", 48000, 2, [] (double t) { const double u = std::fmod (t, 0.5); return 0.7 * std::exp (-u * 20) * std::sin (2 * kPi * 300 * u); }));
    writeWav (home.at.getChildFile ("Elsewhere/a.wav"), *made ("a", 48000, 0.3, sine (440)));
    const auto file = home.at.getChildFile ("Piano.sfz"); REQUIRE (file.replaceWithText ("<region> sample=a.wav pitch_keycenter=69"));
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    auto& e = dynamic_cast<Editor&> (*window);
    const auto wait = [&] (auto&& done) { for (int i = 0; i < 1000; ++i) { e.frame(); if (done()) return true; std::this_thread::sleep_for (std::chrono::milliseconds (5)); } return false; };
    RecordingPart* part = nullptr;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* o = dynamic_cast<RecordingPart*> (&c); o && ! part) part = o; for (auto* k : c.getChildren()) look (*k); };
    look (e.content); REQUIRE (part);
    part->load (file); REQUIRE (wait ([&] { return part->looksForThem(); })); CHECK (! p.patch().recordings[0].instrument);
    part->lookIn (home.at.getChildFile ("Elsewhere"));
    REQUIRE (wait ([&] { return p.patch().recordings[0].instrument != nullptr; })); CHECK (p.patch().recordings[0].instrument->zones.size() == 1); e.frame(); CHECK_FALSE (part->looksForThem());
    part->load (state::sampleFolder().getChildFile ("Beat.wav")); REQUIRE (wait ([&] { return p.patch().recordings[0].sample != nullptr; })); e.frame();
    const auto set = [&] (int q, float v) { p.setParam (P::osc (0, q), p.parameter (P::osc (0, q)).info().toNorm (v)); };
    set (P::RecSlicing, P::SliceKeys); REQUIRE (wait ([&] { return ! p.patch().recordings[0].slices.empty(); })); CHECK (p.patch().recordings[0].slices.size() == 4);
    // By hand, on a recording without slices: the place that was clicked stays.
    p.edit ([] (Patch& x) { x.recordings[0].slices.clear(); }); e.frame();
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource(); auto& view = part->view; const float x = float (view.getWidth()) * 0.4f, y = 30;
    view.mouseDown (juce::MouseEvent (mouse, { x, y }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier), 0, 0, 0, 0, 0, &view, &view, juce::Time(), { x, y }, juce::Time(), 1, false));
    const auto cut = p.patch().recordings[0].slices; REQUIRE (cut.size() == 2); CHECK (cut[0] == 0); CHECK (std::fabs (cut[1] - 0.4f) < 0.05f);
}

TEST_CASE ("The threshold of the slices acts again on a recording that went and came back", "[quick]")
{
    const Home home;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window { p.createEditor() };
    auto& e = dynamic_cast<Editor&> (*window);
    const auto end = [&] { for (int i = 0; i < 2000 && e.content.ui.working(); ++i) { std::this_thread::sleep_for (std::chrono::milliseconds (5)); e.frame(); } CHECK (! e.content.ui.working()); e.frame(); };
    RecordingPart* part = nullptr;
    const std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* o = dynamic_cast<RecordingPart*> (&c); o && ! part) part = o; for (auto* k : c.getChildren()) look (*k); };
    look (e.content); REQUIRE (part); auto& view = part->view;
    const auto a = made ("strokes", 48000, 8, [] (double t) { const double k = std::floor (t * 2), u = t * 2 - k; return (int (k) % 2 ? 0.8 : 0.08) * std::exp (-u * 12) * std::sin (2 * kPi * 300 * u); });
    const auto b = made ("other", 48000, 1, sine (440));
    const auto put = [&] (std::shared_ptr<const Sample> s) { p.edit ([&] (Patch& x) { x.recordings[0].sample = s; x.recordings[0].slices.clear(); }); };
    p.setParam (P::osc (0, P::OscType), p.parameter (P::osc (0, P::OscType)).info().toNorm (float (P::TypeSample)));
    put (a); e.frame(); end();
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    const auto event = [&] (juce::Point<float> at, juce::Point<float> from) { return juce::MouseEvent (mouse, at, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &view, &view, juce::Time(), from, juce::Time(), 1, true); };
    const auto drag = [&] (float to) // of the line of the threshold, 0 to 1
    {
        const float h = float (view.getHeight()), x = 6 + 0.031f * float (view.getWidth() - 12); // between two slices
        const juce::Point<float> from { x, h - 6 - view.threshold * (h - 12) }, there { x, h - 6 - to * (h - 12) };
        view.mouseDown (event (from, from)); view.mouseDrag (event (there, from)); view.mouseUp (event (there, from));
    };
    const auto slices = [&] { return p.patch().recordings[0].slices.size(); };
    view.slice (0); end(); REQUIRE (slices() > 1);
    drag (0.95f); CHECK (e.content.ui.working()); put (b); end(); CHECK (slices() == 0); // analysed too late: the other recording is left alone
    put (a); e.frame(); view.slice (0); end();
    drag (0.95f); end(); const auto few = slices(); drag (0.02f); end(); CHECK (slices() != few);
}
