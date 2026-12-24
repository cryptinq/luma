#include "Helpers.h"
#include "plugin/Locks.h"
#include "plugin/Processor.h"
#include "state/ModuleFile.h"
#include "state/State.h"
#include <functional>
#include <map>
#include <random>
#include <set>
using namespace luma;

// The arpeggiator, the clips and what the keyboard does to the notes. What is checked is mostly the MIDI output,
// which tells everything that goes to the voices, to the sample.
namespace
{
struct Heard { int64_t at; bool on; int key, velocity, channel = 0; bool operator== (const Heard&) const = default; };
struct Stage
{
    Engine e;
    Patch p;
    double rate = 48000;
    Transport t;
    std::vector<MidiEvent> in;                          // offsets from the beginning
    std::vector<std::pair<int64_t, double>> jumps;      // at this sample, the song is there
    std::function<double (int64_t)> tempo;
    std::function<void (int64_t)> before;               // each block
    std::vector<float> l, r;

    Stage() { t.playing = true; put (P::MidiOut, P::OutAll); put (P::ArpOn, 1); }
    void put (int i, float real) { e.setParam (i, e.info (i).toNorm (real)); }
    void arp (int k, float real) { put (P::arp (0, k), real); }
    void key (double on, double off, int k, int vel = 100) { in.push_back ({ int (std::lround (on * rate)), 0x90, uint8_t (k), uint8_t (vel) }); in.push_back ({ int (std::lround (off * rate)), 0x80, uint8_t (k), 64 }); }
    void chord (double on, double off, std::initializer_list<int> keys) { for (int k : keys) key (on, off, k); }
    std::vector<Heard> play (double seconds, unsigned seed = 1)
    {
        e.setPatch (p); e.prepare (rate);
        std::stable_sort (in.begin(), in.end(), [] (auto& a, auto& b) { return a.offset < b.offset; });
        std::mt19937 g (seed);
        const auto total = int64_t (seconds * rate);
        l.assign (size_t (total), 0); r = l;
        std::vector<Heard> out;
        std::vector<MidiEvent> now;
        size_t next = 0, jump = 0;
        for (int64_t pos = 0; pos < total;)
        {
            int n = seed == 0 ? 256 : 1 + int (g() % (g() % 4 ? 300 : 3000));
            n = int (std::min<int64_t> (n, total - pos));
            if (jump < jumps.size() && jumps[jump].first == pos) { t.ppq = jumps[jump].second; ++jump; }
            if (jump < jumps.size()) n = int (std::min<int64_t> (n, jumps[jump].first - pos));
            if (tempo) t.bpm = tempo (pos);
            if (before) before (pos);
            now.clear();
            for (; next < in.size() && in[next].offset < pos + n; ++next) { auto m = in[next]; m.offset -= int (pos); now.push_back (m); }
            { const AudioThreadScope watched; e.process (l.data() + pos, r.data() + pos, n, now.data(), int (now.size()), t); }
            for (int i = 0; i < e.numMidiOut(); ++i) { const auto& m = e.midiOut()[i]; out.push_back ({ pos + m.offset, (m.status & 0xF0) == 0x90, m.d1, m.d2, m.status & 15 }); }
            if (t.playing) { t.ppq += n / rate * t.bpm / 60; t.seconds += n / rate; if (t.looping && t.ppq >= t.loopEnd - 1e-9) t.ppq -= t.loopEnd - t.loopStart; }
            pos += n;
        }
        return out;
    }
    int64_t sample (double beat) const { return int64_t (std::ceil (beat * 60 / t.bpm * rate - 1e-3)); }
};
std::vector<int> keysOf (const std::vector<Heard>& h) { std::vector<int> k; for (auto& x : h) if (x.on) k.push_back (x.key); return k; }
std::vector<int64_t> timesOf (const std::vector<Heard>& h) { std::vector<int64_t> k; for (auto& x : h) if (x.on) k.push_back (x.at); return k; }
// Each note on has its note off, in order.
int hanging (const std::vector<Heard>& h)
{
    std::map<int, int> down; int wrong = 0;
    for (auto& x : h) { int& d = down[x.key]; if (x.on) wrong += d++ > 0; else wrong += --d < 0; }
    for (auto& [k, d] : down) wrong += d != 0;
    return wrong;
}
std::vector<int> first (std::vector<int> v, size_t n) { v.resize (std::min (n, v.size())); return v; }
using Keys = std::vector<int>;
std::shared_ptr<const Clip> clipOf (std::vector<ClipNote> notes, float length = 4) { Clip c; c.notes = std::move (notes); c.length = c.loopEnd = length; c.tidy(); return std::make_shared<const Clip> (c); }
}

TEST_CASE ("arp_timing", "[quick]")
{
    // Steps fall on the song's own grid, whatever the blocks, the rate and the tempo.
    double worst = 0;
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (double bpm : { 120.0, 133.7, 61.0 })
            for (int division : { 9, 8, 11 })
            {
                Stage s; s.rate = rate; s.t.bpm = bpm; s.arp (P::ArpDivision, float (division));
                s.chord (0, 3.4, { 60, 64, 67 });
                const auto h = s.play (4, unsigned (division));
                const double d = 1.0 / (1 << (division - 7));
                const auto at = timesOf (h);
                REQUIRE (at.size() == size_t (std::ceil (3.4 * bpm / 60 / d - 1e-9)));
                for (size_t i = 0; i < at.size(); ++i) worst = std::max (worst, double (std::llabs (at[i] - s.sample (double (i) * d))));
                CHECK (hanging (h) == 0);
            }
    measure ("arp_timing", worst, "<=", 0, "samples");
}

TEST_CASE ("Arpeggiator: every shape", "[quick]")
{
    const auto shape = [] (int which, std::initializer_list<int> keys, const std::function<void (Stage&)>& more = {})
    {
        Stage s; s.arp (P::ArpShape, float (which));
        if (more) more (s);
        s.chord (0, 3.9, keys);
        const auto h = s.play (4);
        CHECK (hanging (h) == 0);
        return keysOf (h);
    };
    const std::initializer_list<int> four { 67, 60, 72, 64 };
    CHECK (first (shape (P::ShapeUp, four), 6) == Keys { 60, 64, 67, 72, 60, 64 });
    CHECK (first (shape (P::ShapeDown, four), 6) == Keys { 72, 67, 64, 60, 72, 67 });
    CHECK (first (shape (P::ShapeUpDown, four), 8) == Keys { 60, 64, 67, 72, 67, 64, 60, 64 });
    CHECK (first (shape (P::ShapeUpDownTwice, four), 9) == Keys { 60, 64, 67, 72, 72, 67, 64, 60, 60 });
    CHECK (first (shape (P::ShapeConverge, four), 5) == Keys { 60, 72, 64, 67, 60 });
    CHECK (first (shape (P::ShapeDiverge, four), 5) == Keys { 67, 64, 72, 60, 67 });
    CHECK (first (shape (P::ShapePlayed, four), 5) == Keys { 67, 60, 72, 64, 67 });
    CHECK (first (shape (P::ShapeChord, four), 8) == Keys { 60, 64, 67, 72, 60, 64, 67, 72 });
    CHECK (first (shape (P::ShapeUpDown, { 60 }), 3) == Keys { 60, 60, 60 });
    // At random: all of them, and for the shuffle each one once in a turn, never twice in a row.
    const auto random = shape (P::ShapeRandom, four); CHECK (std::set<int> (random.begin(), random.end()).size() == 4);
    for (auto keys : { std::initializer_list<int> { 60, 64, 67, 72 }, { 60, 64, 67 }, { 60, 64 } })
    {
        const auto x = shape (P::ShapeShuffle, keys);
        const size_t n = keys.size();
        for (size_t i = 0; i + n <= x.size(); i += n) CHECK (std::set<int> (x.begin() + long (i), x.begin() + long (i + n)).size() == n);
        for (size_t i = 1; i < x.size(); ++i) CHECK (x[i] != x[i - 1]);
    }
    // Transposed turns.
    const std::initializer_list<int> two { 60, 67 };
    const auto range = [&] (int how) { return first (shape (P::ShapeUp, two, [how] (Stage& s) { s.arp (P::ArpRange, 3); s.arp (P::ArpShift, 5); s.arp (P::ArpRangeShape, float (how)); }), 10); };
    CHECK (range (0) == Keys { 60, 67, 65, 72, 70, 77, 60, 67, 65, 72 });
    CHECK (range (1) == Keys { 70, 77, 65, 72, 60, 67, 70, 77, 65, 72 });
    CHECK (range (2) == Keys { 60, 67, 65, 72, 70, 77, 65, 72, 60, 67 });
    CHECK (first (shape (P::ShapeUp, two, [] (Stage& s) { s.arp (P::ArpOffset, 1); }), 3) == Keys { 67, 60, 67 });
    CHECK (shape (P::ShapeUp, two, [] (Stage& s) { s.arp (P::ArpRange, 2); s.arp (P::ArpRepeats, 2); }) == Keys { 60, 67, 72, 79, 60, 67, 72, 79 });
    CHECK (first (shape (P::ShapeUp, four, [] (Stage& s) { s.arp (P::ArpEvery, 1); s.arp (P::ArpDivision, 8); }), 5) == Keys { 60, 64, 60, 64, 60 }); // each quarter
    const auto some = shape (P::ShapeUp, { 60 }, [] (Stage& s) { s.arp (P::ArpDivision, 13); s.arp (P::ArpChance, 0.5f); }).size();
    CHECK (some > 190); CHECK (some < 310); // of 499
}

TEST_CASE ("Arpeggiator: length, velocity, restart, latch, pedal", "[quick]")
{
    {
        Stage s; s.arp (P::ArpGate, 0.5f); s.key (0, 1.9, 60); const auto h = s.play (3); // a sixteenth: 6000 samples
        for (size_t i = 0; i + 1 < h.size(); i += 2) { CHECK (h[i].on); CHECK (! h[i + 1].on); CHECK (h[i + 1].at - h[i].at == 3000); }
    }
    {
        Stage s; s.arp (P::ArpVelTime, 2); s.arp (P::ArpVelTarget, 0.2f); s.key (0, 3.9, 60, 127); const auto h = s.play (4);
        int last = 128; for (auto& x : h) if (x.on) { CHECK (x.velocity <= last); last = x.velocity; }
        CHECK (h[0].velocity == 127); CHECK (last < 28); CHECK (last >= 25);
    }
    {
        // Free: the song decides. First Note: the first one is heard at once, and begins the turn. Each Note: all of them do.
        for (int how : { P::RestartSong, P::RestartFirst, P::RestartNote })
        {
            Stage s; s.arp (P::ArpRestart, float (how)); s.key (0.55, 1.99, 60); s.key (1.3, 1.99, 64); s.key (1.4, 1.99, 67);
            const auto h = s.play (2.5); const auto at = timesOf (h);
            if (how == P::RestartSong) CHECK (at[0] == 30000); else CHECK (at[0] == int64_t (0.55 * 48000));
            CHECK (at[1] - at[0] == 6000);
            if (how == P::RestartNote) CHECK (std::find (at.begin(), at.end(), int64_t (1.4 * 48000)) != at.end());
        }
        Stage s; s.arp (P::ArpRestart, P::RestartFirst); s.put (P::ArpLaunch, 3); s.key (0.55, 3, 60); CHECK (timesOf (s.play (2))[0] == 48000); // waits for the quarter
        // A few milliseconds late for a step of the song: it is heard all the same.
        Stage late; late.key (0.51, 1, 60); const auto at = timesOf (late.play (1.2)); CHECK (at[0] == int64_t (0.51 * 48000)); CHECK (at[1] == 30000);
    }
    {
        Stage s; s.put (P::ArpLatch, 1); s.chord (0, 0.3, { 60, 64 }); s.chord (1.01, 1.3, { 48, 52, 55 }); const auto h = s.play (2);
        for (auto& x : h) if (x.on) CHECK ((x.at < 48480 ? x.key >= 60 : x.key < 60));
        CHECK (h.size() > 24);
    }
    {
        Stage s; s.key (0, 0.3, 60); s.in.push_back ({ 4800, 0xB0, 64, 127 }); s.in.push_back ({ 48000, 0xB0, 64, 0 }); const auto h = s.play (2);
        CHECK (hanging (h) == 0); CHECK (timesOf (h).back() <= 48000); CHECK (timesOf (h).back() >= 40000); // held by the pedal, then not
        CHECK (s.e.activeVoices() == 0);
    }
    {
        // Switched off in the middle: nothing is left.
        Stage s; s.key (0, 1.5, 60); s.before = [&] (int64_t at) { if (at > 24000) s.put (P::ArpOn, 0); }; const auto h = s.play (2); CHECK (hanging (h) == 0); CHECK (timesOf (h).back() < 30000);
    }
    {
        // The first step comes at once when the song is stopped.
        Stage s; s.t.playing = false; s.chord (0.337, 1.337, { 60, 64 }); const auto at = timesOf (s.play (2)); CHECK (at[0] == int64_t (std::lround (0.337 * 48000))); CHECK (at[1] - at[0] == 6000); CHECK (at.size() == 8);
    }
    {
        // Rate in hertz.
        Stage s; s.arp (P::ArpSync, 0); s.arp (P::ArpRate, 10); s.arp (P::ArpRestart, P::RestartFirst); s.put (P::SwingAmount, 1); s.key (0, 0.99, 60); const auto at = timesOf (s.play (1.5));
        CHECK (at.size() == 10); for (size_t i = 1; i < at.size(); ++i) CHECK (std::llabs (at[i] - at[i - 1] - 4800) <= 1);
    }
}

TEST_CASE ("Arpeggiator: a pattern of one's own", "[quick]")
{
    ArpPattern p; p.steps.resize (8);
    p.steps[0] = { 1 }; p.steps[1] = { 2, 1, 0.5f, 0.5f }; p.steps[2] = { ArpStep::Rest }; p.steps[3] = { ArpStep::All };
    p.steps[4] = { 5 }; p.steps[5] = { 1, 0, 1, 1, 1, true }; p.steps[6] = { 3, -1, 1, 1, 1, false, 0.5f, 0.7f }; p.steps[7] = { 1, 0, 1, 1, 0 };
    Stage s; s.p.score.patterns[0] = std::make_shared<const ArpPattern> (p); s.arp (P::ArpShape, P::ShapePattern); s.arp (P::ArpGate, 1);
    float expression = 0;
    s.before = [&] (int64_t at) { if (at > 38000 && at < 41000) expression = std::max (expression, s.e.shownSource (Source::ArpExpression)); };
    s.chord (0, 0.99, { 60, 64, 67 });
    const auto h = s.play (1.5);
    CHECK (keysOf (h) == Keys { 60, 76, 60, 64, 67, 76, 55 }); // the fifth note of three is the second one, an octave up; the last step has no chance
    const auto at = timesOf (h);
    CHECK (Keys (at.begin(), at.end()) == Keys { 0, 6000, 18000, 18000, 18000, 24000, 36000 });
    CHECK (h[2].velocity == 50); CHECK (std::llabs (h[3].at - 9000) <= 1); // half as loud, half as long
    for (auto& x : h) if (! x.on && x.key == 76 && x.at > 24000) CHECK (std::llabs (x.at - 36000) <= 1); // tied
    CHECK (std::fabs (expression - 0.7f) < 0.01f);
    CHECK (hanging (h) == 0);

    // A slide: the pitch comes from the note before.
    const auto pitchAt = [] (float slide, double second)
    {
        ArpPattern q; q.steps = { { 1 }, { 1, 1, 1, 1, 1, false, slide } };
        Stage x; x.p.score.patterns[0] = std::make_shared<const ArpPattern> (q); x.arp (P::ArpShape, P::ShapePattern); x.arp (P::ArpDivision, 7); x.arp (P::ArpGate, 0.9f); x.put (P::PortaCurve, 0);
        x.put (P::osc (0, P::OscPhaseRandom), 0); x.key (0, 0.99, 57); x.play (1);
        double first = -1, last = 0; int turns = -1; // of a sine: from one rise through zero to another
        for (size_t i = size_t (second * 48000), end = i + 4096; i < end; ++i) if (x.l[i] < 0 && x.l[i + 1] >= 0) { last = double (i) + double (x.l[i] / (x.l[i] - x.l[i + 1])); if (first < 0) first = last; ++turns; }
        return 48000 * turns / (last - first);
    };
    CHECK (std::fabs (pitchAt (0, 0.6) - 440) < 1);
    const double half = pitchAt (1, 0.5 + 0.25 - 2048.0 / 48000);
    CHECK (half > 290); CHECK (half < 340); CHECK (std::fabs (pitchAt (0.2f, 0.7) - 440) < 1);
}

TEST_CASE ("sequence_jumps", "[quick]")
{
    // Loops of the host, jumps, changes of tempo: the steps are always those of the song, and nothing hangs.
    double worst = 0;
    const auto check = [&] (Stage& s, double seconds, const std::function<double (int64_t)>& beatAt, double d, unsigned seed)
    {
        const auto h = s.play (seconds, seed);
        CHECK (hanging (h) == 0);
        const auto at = timesOf (h);
        CHECK (at.size() > 10);
        for (auto t : at) { const double b = beatAt (t), off = b - std::floor (b / d + 1e-6) * d; worst = std::max (worst, off * 60 / s.t.bpm * s.rate); }
        return at;
    };
    for (unsigned seed : { 1u, 2u, 3u })
    {
        Stage s; s.chord (0, 7.9, { 60, 64, 67 }); s.jumps = { { 50001, 7.1 }, { 120000, 0.33 }, { 200000, 100.77 } };
        check (s, 9, [] (int64_t t) { return t < 50001 ? double (t) / 24000 : t < 120000 ? 7.1 + double (t - 50001) / 24000 : t < 200000 ? 0.33 + double (t - 120000) / 24000 : 100.77 + double (t - 200000) / 24000; }, 0.25, seed);
        Stage loop; loop.t.looping = true; loop.t.loopStart = 1; loop.t.loopEnd = 2.3; loop.t.ppq = 1; loop.chord (0, 7.9, { 60, 64, 67 }); // the end of the loop falls inside blocks
        const auto at = check (loop, 9, [] (int64_t t) { return 1 + std::fmod (double (t) / 24000 + 1e-9, 1.3); }, 0.25, seed);
        CHECK (at.size() >= 6 * 11);
    }
    {
        // A tempo that moves all the time: compared with the position the host tells.
        Stage s; s.chord (0, 7.9, { 60, 64, 67 });
        std::map<int64_t, std::pair<double, double>> told;
        s.tempo = [] (int64_t t) { return 100 + 60 * std::sin (double (t) / 40000); };
        s.before = [&] (int64_t t) { told[t] = { s.t.ppq, s.t.bpm }; };
        const auto h = s.play (9, 5);
        CHECK (hanging (h) == 0);
        const auto at = timesOf (h);
        for (size_t i = 0; i < at.size(); ++i)
        {
            const auto b = std::prev (told.upper_bound (at[i]));
            worst = std::max (worst, std::fabs (b->second.first + double (at[i] - b->first) * b->second.second / (60 * 48000) - double (i) * 0.25) * 60 / b->second.second * 48000);
        }
    }
    {
        // Stopped, then started again: the clip stops with the song.
        Stage s; s.put (P::ArpOn, 0); s.p.score.clips[0] = clipOf ({ { 0, 0.5f, 0.8f, 60 }, { 2, 0.5f, 0.8f, 62 } }); s.put (P::clip (0, P::ClipLaunch), 0);
        s.before = [&] (int64_t t) { if (t == 0) s.e.player().launchClip (0); s.t.playing = t < 60000; };
        const auto h = s.play (4); CHECK (hanging (h) == 0); CHECK (timesOf (h).size() == 2); CHECK (s.e.player().shownClip() == -1);
    }
    measure ("sequence_jumps", worst, "<=", 1, "samples");
}

TEST_CASE ("Clips: loop, once, slices, launch, transposition", "[quick]")
{
    const auto scale = clipOf ({ { 0, 0.5f, 0.8f, 60 }, { 1, 0.5f, 0.4f, 62 }, { 2, 0.5f, 0.8f, 64 }, { 3.5f, 2, 0.8f, 65 } });
    const auto with = [&] (const std::function<void (Stage&)>& more, double seconds = 4, bool launch = true)
    {
        auto s = std::make_unique<Stage>(); s->put (P::ArpOn, 0); s->p.score.clips[0] = scale; s->put (P::ClipOctave, 1); // keys 0 to 11
        for (int c = 0; c < P::numClips; ++c) s->put (P::clip (c, P::ClipLaunch), 0);
        if (launch) s->key (0, 0.2, 0);
        if (more) more (*s);
        const auto h = s->play (seconds);
        return h;
    };
    {
        const auto h = with ({}, 4.4); CHECK (timesOf (h) == std::vector<int64_t> { 0, 24000, 48000, 84000, 96000, 120000, 144000, 180000, 192000 });
        CHECK (first (keysOf (h), 5) == Keys { 60, 62, 64, 65, 60 });
        for (auto& x : h) if (! x.on && x.key == 65) CHECK (x.at % 96000 == 0); // cut where the loop ends
    }
    { const auto h = with ([] (Stage& s) { s.put (P::clip (0, P::ClipMode), P::ClipOnce); }); CHECK (keysOf (h) == Keys { 60, 62, 64, 65 }); CHECK (hanging (h) == 0); }
    { const auto h = with ([] (Stage& s) { s.put (P::clip (0, P::ClipRate), 8); }); CHECK (timesOf (h)[1] == 12000); }
    { const auto h = with ([] (Stage& s) { s.put (P::clip (0, P::ClipShift), -5); }); CHECK (first (keysOf (h), 2) == Keys { 55, 57 }); }
    { const auto h = with ([] (Stage& s) { s.put (P::clip (0, P::ClipVelocity), 1); s.in[0].d2 = 64; }); CHECK (h[0].velocity == 51); }
    // Launched in the middle of a bar: at the next one, or with the song.
    { const auto h = with ([] (Stage& s) { s.in.clear(); s.key (0.8, 1, 0); s.put (P::clip (0, P::ClipLaunch), 5); }); CHECK (timesOf (h)[0] == 96000); }
    { const auto h = with ([] (Stage& s) { s.in.clear(); s.key (0.8, 1, 0); s.put (P::clip (0, P::ClipFromStart), 0); }); CHECK (timesOf (h)[0] == 48000); CHECK (keysOf (h)[0] == 64); }
    // Stopped by its key: a second time, or when it goes up.
    { const auto h = with ([] (Stage& s) { s.key (1.2, 1.3, 0); }); CHECK (keysOf (h) == Keys { 60, 62, 64 }); CHECK (hanging (h) == 0); }
    { const auto h = with ([] (Stage& s) { s.put (P::clip (0, P::ClipGate), 1); }); CHECK (keysOf (h) == Keys { 60 }); CHECK (h.back().at == 9600); CHECK (hanging (h) == 0); }
    // Played by the notes, moved with them.
    { const auto h = with ([] (Stage& s) { s.in.clear(); s.put (P::clip (0, P::ClipFollow), 1); s.put (P::clip (0, P::ClipGate), 1); s.key (0, 0.9, 65); s.key (1, 1.4, 48); }); CHECK (keysOf (h) == Keys { 65, 67, 48 }); CHECK (hanging (h) == 0); }
    // Random slices: all of them, in an order that never says the same one twice in a row.
    {
        const auto h = with ([] (Stage& s) { s.put (P::clip (0, P::ClipMode), P::ClipShuffles); s.put (P::clip (0, P::ClipSlice), 2); s.p.score.clips[0] = clipOf ({ { 0, 0.5f, 0.8f, 60 }, { 1, 0.5f, 0.4f, 62 }, { 2, 0.5f, 0.8f, 64 }, { 3, 0.5f, 0.8f, 65 } }); }, 8);
        const auto k = keysOf (h);
        CHECK (k.size() == 16); for (size_t i = 0; i + 4 <= k.size(); i += 4) CHECK (std::set<int> (k.begin() + long (i), k.begin() + long (i + 4)).size() == 4);
        for (size_t i = 1; i < k.size(); ++i) CHECK (k[i] != k[i - 1]);
        CHECK (first (k, 8) != Keys { 60, 62, 64, 65, 60, 62, 64, 65 });
    }
    // Another clip takes the place of the first.
    { const auto h = with ([] (Stage& s) { s.p.score.clips[3] = clipOf ({ { 0, 1, 0.8f, 40 } }); s.key (1.1, 1.2, 3); }); CHECK (keysOf (h) == Keys { 60, 62, 64, 40, 40 }); CHECK (hanging (h) == 0); }
    // Start and loop of their own.
    { const auto h = with ([] (Stage& s) { Clip c = *s.p.score.clips[0]; c.start = 1; c.loopStart = 2; c.loopEnd = 3; s.p.score.clips[0] = std::make_shared<const Clip> (c); }, 2); CHECK (keysOf (h) == Keys { 62, 64, 64, 64 }); }
    // Through the arpeggiator; and the output of the clips alone tells what the clip plays.
    {
        const auto on = [] (Stage& s) { s.put (P::ArpOn, 1); s.p.score.clips[0] = clipOf ({ { 0, 2, 0.8f, 60 }, { 0, 2, 0.8f, 67 } }); };
        const auto h = with (on, 1); CHECK (keysOf (h) == Keys { 60, 67, 60, 67, 60, 67, 60, 67 });
        const auto alone = with ([&] (Stage& s) { on (s); s.put (P::MidiOut, P::OutClips); s.put (P::ScaleKind, 1); s.put (P::ScaleRoot, 1); }, 1.5); CHECK (keysOf (alone) == Keys { 60, 67 }); CHECK (hanging (alone) == 0);
        CHECK (with ([&] (Stage& s) { on (s); s.put (P::MidiOut, P::OutOff); }, 1).empty());
    }
}

TEST_CASE ("Clips: what they move", "[quick]")
{
    Clip c; c.length = c.loopEnd = 4;
    c.lanes.push_back ({ P::macro (1), { { 0, 0 }, { 2, 1 }, { 3, 0.25f, true }, { 3.5f, 0.75f } } });
    c.lanes.push_back ({ Lane::Expression2, { { 0, 0.5f, true }, { 2, 0.9f } } });
    c.tidy();
    Stage s; s.put (P::ArpOn, 0); s.put (P::macro (1), 0.6f); s.p.score.clips[2] = std::make_shared<const Clip> (c); s.put (P::clip (2, P::ClipLaunch), 0);
    std::map<int64_t, std::pair<float, float>> seen;
    s.before = [&] (int64_t at)
    {
        seen[at] = { s.e.shownDriven (P::macro (1)) ? s.e.shownValue (P::macro (1)) : -1, s.e.shownSource (Source::ClipExpression2) };
        if (at == 4096) s.e.player().launchClip (2);
        if (at == 4096 + 256 * 700) s.e.player().launchClip (-1);
    };
    s.play (5, 0);
    const auto nearby = [&] (double beat) { return seen.lower_bound (4096 + int64_t (beat * 24000))->second; };
    CHECK (seen[2048].first == -1);
    CHECK (std::fabs (nearby (1).first - 0.5f) < 0.02f); CHECK (std::fabs (nearby (1.9).first - 0.95f) < 0.02f);
    CHECK (std::fabs (nearby (3.2).first - 0.25f) < 0.01f); CHECK (std::fabs (nearby (3.9).first - 0.75f) < 0.01f); CHECK (std::fabs (nearby (5).first - 0.5f) < 0.02f);
    CHECK (std::fabs (nearby (1).second - 0.5f) < 0.01f); CHECK (std::fabs (nearby (3).second - 0.9f) < 0.01f);
    CHECK (nearby (7.6).first == -1); CHECK (nearby (7.6).second < 0.01f); // let go
}

TEST_CASE ("Clips: what they moved comes back", "[quick]")
{
    Clip c; c.length = c.loopEnd = 4; c.lanes.push_back ({ P::osc (0, P::OscLevel), { { 0, 0.1f, true } } }); c.tidy();
    for (bool swap : { false, true })
    {
        CAPTURE (swap);
        Stage s; s.put (P::ArpOn, 0); s.p.score.clips[0] = std::make_shared<const Clip> (c); s.put (P::clip (0, P::ClipLaunch), 0); s.key (0, 2.9, 60);
        bool during = false;
        s.before = [&] (int64_t at)
        {
            if (at == 24064) s.e.player().launchClip (0);
            if (at == 60160) during = s.e.shownDriven (P::osc (0, P::OscLevel));
            if (at == 71936) { if (swap) { s.e.hold (true); s.e.setPatch (s.p); s.e.hold (false); } else s.e.player().launchClip (-1); }
        };
        s.play (2.8, 0);
        const auto level = [&] (double from) { double t = 0; for (int i = 0; i < 9600; ++i) t += std::pow (double (s.l[size_t (from * 48000) + size_t (i)]), 2); return std::sqrt (t / 9600); };
        CHECK (during); CHECK (level (1.2) < 0.5 * level (0.2)); CHECK (level (1.2) > 0);
        CHECK (! s.e.shownDriven (P::osc (0, P::OscLevel))); if (! swap) CHECK (std::fabs (level (2.4) / level (0.2) - 1) < 0.02);
    }
}

// The clip holds the level at 0, and lets go while its sound fades out for another one, which has no volume.
// The level that comes back must not be that of the next sound: nothing at all is heard.
TEST_CASE ("Clips: what they let go while another sound comes takes nothing from it", "[quick]")
{
    Clip c; c.length = c.loopEnd = 4; c.lanes.push_back ({ P::osc (0, P::OscLevel), { { 0, 0.0f, true } } }); c.tidy();
    for (bool written : { false, true }) // the other sound is still being written; it is there
    {
        CAPTURE (written);
        Stage s; s.put (P::ArpOn, 0); s.p.score.clips[0] = std::make_shared<const Clip> (c); s.put (P::clip (0, P::ClipLaunch), 0); s.key (0, 2.9, 60);
        bool during = false;
        s.before = [&] (int64_t at)
        {
            if (at == 24064) s.e.player().launchClip (0);
            if (at == 71936)
            {
                during = s.e.shownDriven (P::osc (0, P::OscLevel));
                s.e.hold (true); s.e.setParam (P::osc (0, P::OscLevel), 1); s.e.setParam (P::MasterVolume, 0); if (written) s.e.hold (false);
                s.t.playing = false; s.e.player().launchClip (-1);
            }
            if (at == 96000 && ! written) s.e.hold (false);
        };
        s.play (2.8, 0);
        const auto top = [&] (size_t from, size_t to) { float t = 0; for (size_t i = from; i < to; ++i) t = std::max (t, std::fabs (s.l[i])); return t; };
        CHECK (during); CHECK (top (0, 24000) > 0.01f); CHECK (top (60000, 71936) < 1e-5f); CHECK (top (71936, s.l.size()) < 1e-5f);
    }
}

TEST_CASE ("Clips: recording", "[quick]")
{
    for (bool withSong : { false, true })
    for (int mode : { int (Player::Overdub), int (Player::Extend) })
    {
        CAPTURE (withSong, mode);
        Stage s; if (withSong) { s.put (P::clip (0, P::ClipFromStart), 0); s.t.ppq = 400; } s.put (P::ArpOn, 0); s.p.score.clips[0] = clipOf ({ { 0, 0.5f, 0.8f, 40 } }, 1); s.put (P::clip (0, P::ClipLaunch), 0); s.put (P::ClipFollow + P::clip (0, 0), 1);
        std::vector<Player::Taken> taken;
        s.before = [&] (int64_t at) { if (at == 0) { s.e.player().record (mode); s.e.player().launchClip (0); } Player::Taken t[8]; for (int i = 0, n = s.e.player().take (t, 8); i < n; ++i) taken.push_back (t[i]); };
        s.key (0.125, 0.25, 60, 90); s.key (0.75, 0.875, 62);
        const auto h = s.play (1.5);
        REQUIRE (taken.size() == 4);
        CHECK (std::fabs (taken[0].position - 0.25) < 1e-3); CHECK (taken[0].on); CHECK (taken[0].key == 60); CHECK (taken[0].velocity == 90); CHECK (std::fabs (taken[1].position - 0.5) < 1e-3); CHECK (! taken[1].on);
        CHECK (std::fabs (taken[2].position - (mode == Player::Overdub ? 0.5 : 1.5)) < 1e-3);
        const auto k = keysOf (h); CHECK (std::count (k.begin(), k.end(), 40) == (mode == Player::Overdub ? 3 : 1));
    }
}

TEST_CASE ("Swing, scale, transposition, zones", "[quick]")
{
    {
        Stage s; s.put (P::SwingAmount, 0.6f); s.key (0, 3.9, 60); const auto at = timesOf (s.play (4));
        for (size_t i = 0; i < at.size(); ++i) CHECK (std::llabs (at[i] - int64_t (i / 2 * 12000 + (i % 2) * 7800)) <= 1); // 65 % of an eighth
        Swing w (0.25, 0.6); for (double x = -3; x < 3; x += 0.013) CHECK (std::fabs (w.written (w.played (x)) - x) < 1e-12);
    }
    {
        // An LFO in time with the song follows it, unless told not to.
        const auto value = [] (float swing, bool follows, bool anchored)
        {
            Stage s; s.put (P::ArpOn, 0); s.put (P::SwingAmount, swing); s.put (P::lfo (0, P::LfoDivision), 8); s.put (P::lfo (0, P::LfoSwing), follows); s.put (P::lfo (0, P::LfoHost), anchored); s.p.lfos[0].points = { { 0, 0, 0 }, { 1, 1, 0 } };
            s.p.routes[0].source = Source::Lfo1; s.p.routes[0].dest = P::osc (0, P::OscPan); s.key (0, 1, 60);
            s.play (0.125 + 0.0002, 0); // half an eighth
            return s.e.shownSource (Source::Lfo1);
        };
        for (bool anchored : { true, false }) { CHECK (std::fabs (value (0, true, anchored) - 0.5f) < 0.01f); CHECK (std::fabs (value (1, true, anchored) - 1.0f / 3) < 0.01f); CHECK (std::fabs (value (1, false, anchored) - 0.5f) < 0.01f); }
    }
    {
        Stage s; s.put (P::ArpOn, 0); s.put (P::Transpose, 5); s.put (P::ScaleKind, 1); s.put (P::ScaleRoot, 2); // D major
        for (int i = 0; i < 12; ++i) s.key (0.1 * i, 0.1 * i + 0.05, 55 + i);
        const auto h = s.play (2); CHECK (hanging (h) == 0); CHECK (keysOf (h) == Keys { 59, 61, 62, 62, 64, 64, 66, 67, 67, 69, 69, 71 });
        // The setting moves while a key is held: its end is still found.
        Stage t; t.put (P::ArpOn, 0); t.key (0, 1, 60); t.before = [&] (int64_t at) { if (at > 10000) t.put (P::Transpose, 7); }; const auto g = t.play (2, 0); CHECK (hanging (g) == 0); CHECK (t.e.activeVoices() == 0);
        // On what the arpeggiator adds.
        Stage a; a.put (P::ScaleKind, 1); a.arp (P::ArpRange, 2); a.arp (P::ArpShift, 1); a.key (0, 0.4, 64); CHECK (first (keysOf (a.play (1)), 2) == Keys { 64, 65 });
        Stage b; b.put (P::ScaleKind, 1); b.put (P::ScaleOut, 0); b.arp (P::ArpRange, 2); b.arp (P::ArpShift, 2); b.key (0, 0.4, 64); CHECK (first (keysOf (b.play (1)), 2) == Keys { 64, 66 });
    }
    {
        // Each oscillator in its own part of the keyboard; the arpeggiator too.
        const auto level = [] (int key, int vel) { Stage s; s.put (P::ArpOn, 0); s.put (P::osc (0, P::OscOn), 1); s.put (P::zone (0, P::ZoneKeyLow), 60); s.put (P::zone (0, P::ZoneVelHigh), 100); s.key (0, 1, key, vel); s.play (0.5); return analysis::level (s.l.data() + 4800, 9600).rms; };
        CHECK (level (60, 100) > 0.01); CHECK (level (59, 100) == 0); CHECK (level (60, 101) == 0);
        Stage s; s.put (P::ArpKeyLow, 60); s.put (P::ArpVelLow, 50); s.key (0, 1, 48); s.key (0, 1, 72, 40); s.key (0, 1, 60); const auto k = keysOf (s.play (1.5)); CHECK (std::count (k.begin(), k.end(), 48) == 1); CHECK (std::count (k.begin(), k.end(), 72) == 1); CHECK (std::count (k.begin(), k.end(), 60) == 8);
    }
}

TEST_CASE ("The slots of the arpeggiator", "[quick]")
{
    Stage s; s.put (P::ArpOctave, 1); s.put (P::ArpLaunch, 3); s.put (P::arp (2, P::ArpShape), P::ShapeDown); s.put (P::arp (2, P::ArpDivision), 8);
    s.chord (0, 3.9, { 60, 64, 67 }); s.key (0.6, 0.7, 2);
    const auto h = s.play (4); const auto at = timesOf (h);
    CHECK (hanging (h) == 0); CHECK (s.e.player().shownArp() == 2);
    for (size_t i = 1; i < at.size(); ++i) CHECK (at[i] - at[i - 1] == (at[i] <= 48000 ? 6000 : 12000)); // from the next quarter on
    Stage p; p.put (P::arp (2, P::ArpDivision), 8); p.key (0, 2, 60); p.before = [&] (int64_t t) { if (t > 24000) p.put (P::ArpSlot, 2); }; CHECK (timesOf (p.play (1.9)).size() < 14);
}

TEST_CASE ("sequence_blocks")
{
    // Everything at once: the sound does not depend on the blocks.
    const auto sound = [] (unsigned seed)
    {
        Stage s; s.put (P::SwingAmount, 0.4f); s.arp (P::ArpShape, P::ShapeShuffle); s.arp (P::ArpChance, 0.8f); s.arp (P::ArpRange, 2); s.put (P::osc (0, P::OscPhaseRandom), 0); s.put (P::ClipOctave, 1); s.put (P::filter (0, P::FltOn), 1);
        Clip c = *clipOf ({ { 0, 1, 0.8f, 48 }, { 0.75f, 1, 0.8f, 55 }, { 1.5f, 1.3f, 0.8f, 58 }, { 3, 1, 0.6f, 63 } }); c.lanes.push_back ({ P::filter (0, P::FltCutoff), { { 0, 0.4f }, { 2, 0.8f }, { 4, 0.4f } } });
        s.p.score.clips[1] = std::make_shared<const Clip> (c); s.key (0.3, 0.4, 1);
        s.p.routes[0].source = Source::Lfo1; s.p.routes[0].dest = P::osc (0, P::OscPosition); s.put (P::matrix (0), 0.5f);
        s.play (6, seed);
        return Rendered { s.l, s.r };
    };
    const auto a = sound (0);
    double worst = -300;
    for (unsigned seed : { 1u, 2u, 3u }) { const auto b = sound (seed); worst = std::max ({ worst, analysis::differenceDb (b.l, a.l), analysis::differenceDb (b.r, a.r) }); }
    CHECK (analysis::level (a.l.data(), a.l.size()).rms > 0.01);
    measure ("sequence_blocks", worst, "<=", -100, "dB");
}

TEST_CASE ("sequence_fuzz")
{
    // Anything, at any time: once everything is released, nothing plays any more.
    int wrong = 0;
    const int violations = AudioThreadScope::violations();
    for (unsigned seed = 0; seed < 40; ++seed)
    {
        std::mt19937 g (seed);
        const auto pick = [&] (int n) { return int (g() % unsigned (n)); };
        const auto uni = [&] { return float (g() % 1000001) / 1000000.0f; };
        Stage s; s.t.playing = pick (3); s.t.bpm = 60 + pick (140);
        for (int c = 0; c < kNumClips; ++c)
        {
            Clip x; x.length = uni() * 8; x.loopStart = uni() * 4; x.loopEnd = uni() * 8; x.start = uni() * 6;
            for (int i = pick (30); i-- > 0;) x.notes.push_back ({ uni() * 8, uni() * 3, uni(), pick (128) });
            if (pick (2)) x.lanes.push_back ({ P::arp (0, pick (P::ArpParams)), { { 0, uni() }, { 1, uni() }, { 3, uni() } } });
            x.tidy(); s.p.score.clips[size_t (c)] = std::make_shared<const Clip> (x);
            ArpPattern y; y.steps.resize (size_t (1 + pick (16))); for (auto& t : y.steps) t = { pick (6) - 1, pick (3) - 1, uni(), uni(), uni(), pick (3) == 0, uni(), uni() };
            y.tidy(); s.p.score.patterns[size_t (c)] = std::make_shared<const ArpPattern> (y);
        }
        for (int i = 0; i < 150; ++i) s.in.push_back ({ pick (48000 * 6), uint8_t ((pick (2) ? 0x90 : 0x80) | pick (2)), uint8_t (pick (3) ? 40 + pick (40) : pick (24)), uint8_t (1 + pick (127)) });
        for (int i = 0; i < 6; ++i) s.in.push_back ({ pick (48000 * 6), 0xB0, uint8_t (pick (8) ? 64 : 123), uint8_t (pick (128)) });
        for (int c = 0; c < 2; ++c) { s.in.push_back ({ 48000 * 6, uint8_t (0xB0 | c), 64, 0 }); for (int k = 0; k < 128; ++k) s.in.push_back ({ 48000 * 6 + 1, uint8_t (0x80 | c), uint8_t (k), 64 }); }
        s.before = [&] (int64_t at)
        {
            if (at < 48000 * 6)
            {
                for (int i = pick (3); i-- > 0;) { const int q = P::arpBase + pick (P::zoneBase - P::arpBase); if (q != P::MidiOut || pick (4) == 0) s.e.setParam (q, uni()); }
                if (pick (20) == 0) { s.t.ppq = uni() * 40 - 4; s.t.playing = pick (4); }
                if (pick (30) == 0) { auto& c = s.p.score.clips[size_t (pick (12))]; Clip x = *c; if (! x.notes.empty()) x.notes.erase (x.notes.begin()); c = std::make_shared<const Clip> (x); s.e.setPatch (s.p); }
                if (pick (40) == 0) { s.e.hold (true); s.e.setPatch (s.p); s.e.hold (false); }
                if (pick (20) == 0) s.e.player().launchClip (pick (13) - 1);
            }
            else { s.put (P::ArpLatch, 0); s.e.player().launchClip (-1); }
        };
        const auto h = s.play (7.5, seed + 1);
        std::map<int, bool> down; int64_t last = 0;
        for (auto& x : h) { down[x.channel * 128 + x.key] = x.on; if (x.at < last) ++wrong; last = x.at; }
        for (auto& [k, d] : down) if (d) { ++wrong; WARN ("seed " << seed << ": the output holds key " << k % 128); }
        bool left = s.e.activeVoices() > 0 || s.e.player().shownClip() >= 0;
        if (left) { ++wrong; WARN ("seed " << seed << ": " << s.e.activeVoices() << " voices left"); }
        for (float x : s.l) if (! std::isfinite (x)) { ++wrong; break; }
    }
    CHECK (AudioThreadScope::violations() == violations);
    measure ("sequence_fuzz", wrong, "<=", 0, "faults");
}

TEST_CASE ("Clips and arpeggios in files, copies and locks", "[quick]")
{
    Processor p; p.prepareToPlay (48000, 512);
    Clip c; c.name = "One"; c.length = 8; c.loopEnd = 6; c.loopStart = 1; c.start = 0.5f; c.notes = { { 0, 1, 0.5f, 60 }, { 1.0f / 3, 0.25f, 0.9f, 64 } };
    c.lanes = { { P::macro (0), { { 0, 0.2f, true }, { 2, 0.8f } } }, { Lane::Expression2, { { 1, 1 } } } }; c.tidy();
    ArpPattern a; a.name = "Two"; a.steps = { { 2, -1, 0.5f, 0.3f, 0.7f, true, 0.2f, 0.9f }, { ArpStep::Rest } }; a.tidy();
    p.edit ([&] (Patch& q) { q.score.clips[4] = std::make_shared<const Clip> (c); q.score.patterns[7] = std::make_shared<const ArpPattern> (a); q.previewClip = 4; });
    p.setParam (P::clip (4, P::ClipShift), 0.9f); p.setParam (P::arp (7, P::ArpGate), 0.3f);
    juce::MemoryBlock b; p.getStateInformation (b);
    Processor o; o.setStateInformation (b.getData(), int (b.getSize()));
    CHECK (*o.patch().score.clips[4] == c); CHECK (*o.patch().score.patterns[7] == a); CHECK (o.patch().previewClip == 4); CHECK (o.patch().score.clips[3]->blank());

    module::paste (p, module::Clip1 + 1, module::copy (p, module::Clip1 + 4), false); CHECK (*p.patch().score.clips[1] == c); CHECK (p.parameter (P::clip (1, P::ClipShift)).getValue() == p.parameter (P::clip (4, P::ClipShift)).getValue());
    module::paste (p, module::Arp1, module::copy (p, module::Arp1 + 7), false); CHECK (*p.patch().score.patterns[0] == a);
    module::initialise (p, module::Clip1 + 4); CHECK (p.patch().score.clips[4]->blank());
    p.undo(); CHECK (*p.patch().score.clips[4] == c);

    const auto file = juce::File::createTempFile (".luma");
    CHECK (state::saveBank (file, p.sound(), true).wasOk());
    Processor q; juce::StringArray missing; CHECK (state::loadBank (file, q, true, missing).wasOk()); CHECK (*q.patch().score.clips[1] == c); CHECK (*q.patch().score.patterns[0] == *Score::plainPattern());
    state::clearBank (q, true); CHECK (q.patch().score.clips[1]->blank());
    file.deleteFile();

    module::Locks l {}; l[module::Clips] = true;
    auto next = Processor().sound(); module::keepLocked (p.sound(), l, next);
    CHECK (*next.patch.score.clips[4] == c); CHECK (*next.patch.score.patterns[0] == *Score::plainPattern()); CHECK (next.values[size_t (P::clip (4, P::ClipShift))] == p.sound().values[size_t (P::clip (4, P::ClipShift))]);
}

// What a review of the player found.
TEST_CASE ("Sequencer: a loop that ends between two samples loses nothing", "[quick]")
{
    for (double rate : { 44100.0, 48000.0 })
        for (double bpm : { 140.0, 133.7 })
            for (bool clip : { false, true })
            {
                CAPTURE (rate, bpm, clip);
                Stage s; s.rate = rate; s.t.bpm = bpm; s.t.looping = true; s.t.loopEnd = 4;
                if (clip) { s.put (P::ArpOn, 0); s.p.score.clips[0] = clipOf ({ { 0, 0.5f, 0.8f, 60 }, { 1, 0.5f, 0.8f, 62 }, { 3.75f, 0.25f, 0.8f, 64 } }); s.put (P::clip (0, P::ClipLaunch), 0); s.put (P::clip (0, P::ClipFromStart), 0); s.before = [&] (int64_t at) { if (at == 0) s.e.player().launchClip (0); }; }
                else s.chord (0, 11.9, { 60, 64, 67, 72 });
                const double seconds = clip ? 11.7 : 12; // no note is held at the end
                const auto h = s.play (seconds); CHECK (hanging (h) == 0);
                std::vector<int64_t> want; std::vector<int> keys;
                for (int turn = 0; turn < 20; ++turn)
                    for (int i = 0; i < (clip ? 3 : 16); ++i)
                    {
                        const double beat = turn * 4 + (clip ? std::array { 0.0, 1.0, 3.75 }[size_t (i)] : i * 0.25), at = beat * 60 / bpm * rate;
                        if (at < (clip ? seconds : 11.9) * rate - 2) { want.push_back (int64_t (std::ceil (at - 1e-3))); keys.push_back (clip ? std::array { 60, 62, 64 }[size_t (i)] : std::array { 60, 64, 67, 72 }[size_t (i % 4)]); }
                    }
                CHECK (keysOf (h) == keys);
                const auto at = timesOf (h); REQUIRE (at.size() == want.size());
                int64_t worst = 0; for (size_t i = 0; i < at.size(); ++i) worst = std::max (worst, int64_t (std::llabs (at[i] - want[i])));
                CHECK (worst <= 1); // each turn rounds the position of the host once
            }
}

TEST_CASE ("Sequencer: no burst and no silence after a jump or another sound", "[quick]")
{
    const auto even = [] (Stage& s, double seconds, int64_t from)
    {
        const auto h = s.play (seconds); auto over = h; if (over.back().on) over.pop_back(); CHECK (hanging (over) == 0); // the key is still down at the end
        const auto at = timesOf (h); int64_t last = from, close = 1 << 30, farther = 0;
        for (auto x : at) if (x > from) { if (last > from) close = std::min (close, x - last); farther = std::max (farther, x - last); last = x; }
        CHECK (close >= 5900); CHECK (farther < 12200); CHECK (int64_t (seconds * 48000) - last < 12200);
    };
    for (double to : { 60.13, 1.37 }) { Stage s; s.key (0.505, 9, 60); s.jumps = { { 100003, to } }; even (s, 5, 100003); } // late for its step, then the song goes elsewhere
    for (int before : { P::RestartSong, P::RestartFirst })
        for (int after : { P::RestartSong, P::RestartFirst })
        {
            CAPTURE (before, after);
            Stage s; s.arp (P::ArpRestart, float (before)); s.key (0.505, 9, 60);
            s.before = [&] (int64_t at) { static thread_local bool done; if (at == 0) done = false; if (at > 96000 && ! done) { done = true; s.e.hold (true); s.arp (P::ArpRestart, float (after)); s.e.setPatch (s.p); s.e.hold (false); } };
            even (s, 5, 100000);
        }
    { Stage s; s.arp (P::ArpRestart, P::RestartFirst); s.put (P::ArpLaunch, 5); s.key (0.1, 9, 60); s.jumps = { { 120000, 21.3 } }; even (s, 6, 120000 + 40000); }
    {
        // A clip that feeds the arpeggiator, then another sound: its keys are let go.
        Stage s; s.p.score.clips[0] = clipOf ({ { 0, 4, 0.8f, 60 } }); s.put (P::clip (0, P::ClipLaunch), 0); bool done = false;
        s.before = [&] (int64_t at) { if (at == 0) s.e.player().launchClip (0); if (at > 48000 && ! done) { done = true; s.e.hold (true); s.e.setPatch (s.p); s.e.hold (false); } };
        const auto h = s.play (3); CHECK (hanging (h) == 0); CHECK (timesOf (h).back() < 52000);
    }
}

TEST_CASE ("Arpeggiator: ties, turns and hertz, wherever the steps fall", "[quick]")
{
    for (double bpm : { 133.7, 140.0, 97.3 })
    {
        CAPTURE (bpm);
        ArpPattern p; p.steps.resize (4); p.steps[1].tie = p.steps[2].tie = true;
        Stage s; s.rate = 44100; s.t.bpm = bpm; s.put (P::SwingAmount, bpm > 135 ? 0.7f : 0); s.p.score.patterns[0] = std::make_shared<const ArpPattern> (p); s.arp (P::ArpShape, P::ShapePattern); s.key (0, 7.9, 60);
        const auto h = s.play (8); CHECK (hanging (h) == 0);
        const double steps = std::ceil (7.9 * bpm / 15); CHECK (std::abs (int (keysOf (h).size()) - int (steps / 2)) <= 1); // two notes for four steps
    }
    { Stage s; s.arp (P::ArpRepeats, 2); s.t.ppq = 17; s.chord (0, 3, { 60, 64, 67 }); CHECK (keysOf (s.play (3)).size() == 6); }
    { Stage s; s.arp (P::ArpRepeats, 2); s.arp (P::ArpOffset, 2); s.chord (0, 3, { 60, 64, 67 }); CHECK (keysOf (s.play (3)).size() == 6); }
    for (double beat : { 0.0, 400.0 })
    {
        Stage s; s.t.ppq = beat; s.arp (P::ArpSync, 0); s.arp (P::ArpRate, 8); s.key (0, 1, 60);
        s.before = [&] (int64_t at) { s.arp (P::ArpRate, 8 + 2 * float (at) / 48000); };
        const auto n = keysOf (s.play (1)).size(); CHECK (n >= 8); CHECK (n <= 10);
    }
    { // Out of the pattern: its expression is let go.
        ArpPattern p; p.steps = { { 1, 0, 1, 1, 1, false, 0, 0.8f } }; Stage s; s.p.score.patterns[0] = std::make_shared<const ArpPattern> (p); s.arp (P::ArpShape, P::ShapePattern); s.key (0, 2, 60); float at1 = 0;
        s.before = [&] (int64_t at) { if (at > 20000 && at < 23000) at1 = s.e.shownSource (Source::ArpExpression); if (at > 24000) s.arp (P::ArpShape, P::ShapeUp); };
        s.play (1.5); CHECK (std::fabs (at1 - 0.8f) < 0.01f); CHECK (s.e.shownSource (Source::ArpExpression) < 0.01f);
    }
}

TEST_CASE ("Clips: bars of the song, gate, overlaps, launches that wait", "[quick]")
{
    { // a bar of three, then bars of four: 3, 7, 11
        Stage s; s.put (P::ArpOn, 0); s.t.ppq = 3.5; s.t.bar = 3; s.p.score.clips[0] = clipOf ({ { 0, 0.5f, 0.8f, 60 } }); s.put (P::clip (0, P::ClipLaunch), 5);
        s.before = [&] (int64_t at) { if (at == 0) s.e.player().launchClip (0); };
        CHECK (timesOf (s.play (3)).at (0) == int64_t (3.5 * 24000));
    }
    { // two notes of the same key, one over the other
        Stage s; s.put (P::ArpOn, 0); s.put (P::MidiOut, P::OutClips); s.put (P::clip (0, P::ClipLaunch), 0); s.p.score.clips[0] = clipOf ({ { 0, 2, 0.8f, 60 }, { 1, 2, 0.8f, 60 } });
        s.before = [&] (int64_t at) { if (at == 0) s.e.player().launchClip (0); };
        const auto h = s.play (1.9); REQUIRE (h.size() == 4);
        CHECK (h[1].at == 24000); CHECK (! h[1].on); CHECK (h[2].at == 24000); CHECK (h[2].on); CHECK (h[3].at == 72000); CHECK (! h[3].on);
    }
    { // the key stops what it launched, whatever is shown since
        Stage s; s.put (P::ArpOn, 0); s.put (P::clip (0, P::ClipLaunch), 0); s.put (P::clip (0, P::ClipFollow), 1); s.put (P::clip (0, P::ClipGate), 1); s.p.score.clips[0] = clipOf ({ { 0, 0.5f, 0.8f, 60 } }, 1);
        s.before = [&] (int64_t at) { if (at > 10000) s.put (P::ClipSlot, 1); };
        s.key (0, 1, 60); const auto h = s.play (3); CHECK (s.e.player().shownClip() == -1); CHECK (timesOf (h).back() < 48000);
    }
    { // asked for the next bar, but the song stops before
        Stage s; s.put (P::ArpOn, 0); s.t.ppq = 0.5; s.p.score.clips[0] = clipOf ({ { 0, 0.5f, 0.8f, 60 } }); s.put (P::clip (0, P::ClipLaunch), 5);
        s.before = [&] (int64_t at) { if (at == 0) s.e.player().launchClip (0); s.t.playing = at < 20000; };
        CHECK (s.play (4).empty());
    }
    { // a note that comes while the sound changes, let go right after: in order at the output
        for (int late : { 350, 420, 500 })
        {
            Stage s; s.put (P::ArpOn, 0); s.key (0, 0.45, 40); s.in.push_back ({ 24000 + late, 0x90, 60, 100 }); s.in.push_back ({ 24000 + late + 420, 0x80, 60, 64 }); bool done = false;
            s.before = [&] (int64_t at) { if (at >= 23800 && ! done) { done = true; s.e.hold (true); s.e.setPatch (s.p); s.e.hold (false); } };
            const auto h = s.play (1, 0); CHECK (hanging (h) == 0); int64_t last = 0; for (auto& x : h) { CHECK (x.at >= last); last = x.at; }
        }
    }
    { // the pedal holds what is played outside the zone of the arpeggiator
        Stage s; s.put (P::ArpKeyLow, 60); s.in.push_back ({ 0, 0xB0, 64, 127 }); s.key (0.1, 0.2, 48); s.in.push_back ({ 48000, 0xB0, 64, 0 }); int held = 0;
        s.before = [&] (int64_t at) { if (at > 24000 && at < 40000) held = std::max (held, s.e.activeVoices()); };
        s.put (P::env (0, P::EnvRelease), 0.01f); s.play (2); CHECK (held == 1); CHECK (s.e.activeVoices() == 0);
    }
}

TEST_CASE ("Sequencer: a slot, a rate or a sound that comes with the chord", "[quick]")
{
    // Another slot at the very moment of the chord, whatever the way each of them restarts.
    for (int before = 0; before < 3; ++before)
        for (int after = 0; after < 3; ++after)
            for (bool same : { false, true }) // the setting of the slot itself moves instead
            {
                CAPTURE (before, after, same);
                Stage s; s.put (P::ArpOctave, 1); s.put (P::arp (0, P::ArpRestart), float (before)); s.put (P::arp (2, P::ArpRestart), float (after)); s.put (P::arp (2, P::ArpDivision), 9);
                if (same) s.before = [&] (int64_t at) { if (at == 24064) s.put (P::arp (0, P::ArpRestart), float (after)); };
                else s.key (0.5, 0.51, 2);
                s.chord (0.5, 2.9, { 60, 64, 67 });
                const auto at = timesOf (s.play (3, 0)); REQUIRE (at.size() > 10); CHECK (at[0] <= 24000 + 6000); CHECK (at.back() > 48000 * 2.9 - 6100);
            }
    // Long steps begin at once too.
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (double bpm : { 60.0, 120.0, 140.0 })
            for (int division = 0; division < 14; ++division)
            {
                CAPTURE (rate, bpm, division);
                Stage s; s.rate = rate; s.t.bpm = bpm; s.t.playing = false; s.arp (P::ArpDivision, float (division)); s.key (0, 0.05, 60);
                const auto at = timesOf (s.play (0.06)); REQUIRE (at.size() >= 1); CHECK (at[0] == 0);
            }
    {
        Stage s; s.put (P::ArpSlot, 3); s.chord (0, 1, { 60 }); s.play (0.5); CHECK (s.e.player().shownArp() == 3);
    }
    {
        // A sound whose slot is another one: nothing is heard of the slot of before.
        Stage s; s.put (P::ArpLaunch, 7); s.put (P::arp (0, P::ArpShift), 12); s.put (P::arp (4, P::ArpShape), P::ShapeChord); s.chord (0, 3.9, { 60, 64, 67 }); bool done = false; int64_t swapped = 0;
        s.before = [&] (int64_t at) { if (at > 48000 && ! done) { done = true; swapped = at; s.e.hold (true); s.put (P::ArpSlot, 4); s.e.setPatch (s.p); s.e.hold (false); } };
        const auto h = s.play (4); std::map<int64_t, int> together; for (auto& x : h) if (x.on && x.at > swapped + 3000) ++together[x.at];
        CHECK (together.size() > 10); for (auto& [t, n] : together) { CAPTURE (t); CHECK (n == 3); }
    }
    {
        // All notes off while the sound changes, then the same key again.
        Stage s; s.put (P::ArpOn, 0); s.key (0, 0.45, 40); bool done = false; const int block = 256, from = 24064;
        s.in.push_back ({ from + 90, 0x90, 60, 100 }); s.in.push_back ({ from + 200, 0xB0, 123, 0 }); s.in.push_back ({ from + 4 * block + 10, 0x90, 60, 100 }); s.in.push_back ({ from + 9000, 0x80, 60, 64 });
        s.before = [&] (int64_t at) { if (at >= from && ! done) { done = true; s.e.hold (true); s.e.setPatch (s.p); s.e.hold (false); } };
        const auto h = s.play (1, 0); CHECK (hanging (h) == 0); int64_t last = 0; for (auto& x : h) { CHECK (x.at >= last); last = x.at; }
    }
}
