#include "Helpers.h"
#include "plugin/Processor.h"
#include "state/Factory.h"
#include "state/State.h"
#include <random>
using namespace luma;

// Something to read for the oscillators: short, long, loud, empty zones, slices anywhere.
static void anyRecording (Processor& p, std::mt19937& g)
{
    const auto uni = [&] { return float (g() % 1000001) / 1000000.0f; };
    std::vector<float> x (1 + g() % (g() % 4 ? 30000 : 3)), y (x.size());
    const float f = uni() * 0.5f;
    for (size_t i = 0; i < x.size(); ++i) { x[i] = std::sin (f * float (i)); y[i] = 2 * uni() - 1; }
    const auto s = Sample::create ("any", 8000 + double (g() % 184000), std::move (x), std::move (y));
    auto set = std::make_shared<Instrument>();
    for (int k = int (g() % 9); k-- > 0;)
    {
        Zone z; z.sample = s; z.root = uni() * 127; z.lowKey = int (g() % 100); z.highKey = z.lowKey + int (g() % 100); z.lowVelocity = int (g() % 64);
        z.start = uni(); z.end = uni(); z.loop = int (g() % 3); z.loopStart = uni(); z.loopEnd = uni(); z.sequence = 1 + int (g() % 4); z.position = 1 + int (g() % 4);
        z.env.attack = uni(); z.env.decay = uni(); z.env.sustain = uni(); z.env.release = uni();
        set->zones.push_back (z);
    }
    std::vector<float> slices { 0 }; for (int k = int (g() % 20); k-- > 0;) slices.push_back (uni());
    std::sort (slices.begin(), slices.end());
    const int o = int (g() % P::numOscs);
    p.edit ([&] (Patch& q) { auto& r = q.recordings[size_t (o)]; r.sample = s; if (! set->zones.empty()) r.instrument = set; r.slices = slices; });
    p.setParam (P::osc (o, P::OscType), registry()[size_t (P::osc (o, P::OscType))].toNorm (float (1 + g() % 4)));
}

// SPEC 5.2: parameters, MIDI and automation at random during ten minutes of sound, through the plug-in
// itself. Never a NaN nor an infinity, and silence once the notes are released.
TEST_CASE ("fuzz")
{
    const char* given = std::getenv ("LUMA_SEED");
    double played = 0, loudest = 0;
    int wrong = 0, left = 0;
    const unsigned only = given ? unsigned (std::atoi (given)) - 1000 : 0; // the same round, alone
    for (unsigned round = only; round < 30 + only; ++round) // 20 seconds each
    {
        const unsigned seed = 1000 + round;
        CAPTURE (seed);
        std::mt19937 g (seed);
        const auto pick = [&] (int n) { return int (g() % unsigned (n)); };
        const auto uni = [&] { return float (g() % 1000001) / 1000000.0f; };
        static constexpr double rates[] = { 48000, 44100, 96000, 48000, 192000, 88200 };
        const double rate = rates[pick (6)];
        const int most = 1 << (4 + pick (10)); // 16 to 8192
        Processor p;
        p.setPlayConfigDetails (0, 2, rate, most);
        p.prepareToPlay (rate, most);
        if (round % 3) p.setSound (factory::preset (size_t (pick (int (factory::presets().size())))));
        juce::AudioBuffer<float> x (2, most);
        juce::MidiBuffer kept; kept.ensureSize (2048); // the same one at each block, as the VST3 wrapper and the standalone do
        const auto block = [&] (const juce::MidiBuffer& m, int n)
        {
            juce::AudioBuffer<float> part (x.getArrayOfWritePointers(), 2, n);
            if (pick (4) == 0) p.engine.collect(); // what the background made arrives during the notes
            kept.clear(); kept.addEvents (m, 0, n, 0);
            { const AudioThreadScope watch; p.processBlock (part, kept); }
            double top = 0;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { const float v = part.getSample (c, i); if (! std::isfinite (v)) { if (wrong++ == 0) WARN ("not a number, sample " << i << " of " << n << ", after " << played << " s in all, rate " << rate << ", seed " << seed); } else top = std::max (top, double (std::fabs (v))); }
            played += n / rate;
            return top;
        };
        for (double t = 0; t < 12;)
        {
            const int n = 1 + pick (most);
            juce::MidiBuffer m;
            for (int k = pick (6); k-- > 0;)
            {
                const int at = pick (n), ch = 1 + pick (16);
                switch (pick (9))
                {
                    case 0: case 1: case 2: m.addEvent (juce::MidiMessage::noteOn (ch, pick (128), juce::uint8 (1 + pick (127))), at); break;
                    case 3: case 4: m.addEvent (juce::MidiMessage::noteOff (ch, pick (128)), at); break;
                    case 5: m.addEvent (juce::MidiMessage::controllerEvent (ch, pick (128), pick (128)), at); break;
                    case 6: m.addEvent (juce::MidiMessage::pitchWheel (ch, pick (16384)), at); break;
                    case 7: m.addEvent (juce::MidiMessage::channelPressureChange (ch, pick (128)), at); break;
                    default: m.addEvent (juce::MidiMessage::aftertouchChange (ch, pick (128), pick (128)), at); break;
                }
            }
            for (int k = pick (4); k-- > 0;) p.parameter (pick (P::Count)).setValueNotifyingHost (pick (4) ? uni() : float (pick (2)));
            if (pick (12) == 0)
                switch (pick (12))
                {
                    case 10: case 11: anyRecording (p, g); break;
                    case 0: p.loadPreset (factory::preset (size_t (pick (int (factory::presets().size()))))); break;
                    case 1: p.undo(); break;
                    case 2: module::addEffect (p, pick (3), pick (FxKind::Count)); break;
                    case 3: p.addRoute (1 + pick (Source::Count - 1), pick (P::Count), uni() * 2 - 1); break;
                    case 4: if (const auto r = p.patch().fx.racks[0]; ! r.empty()) module::removeEffect (p, r[size_t (pick (int (r.size())))]); break;
                    case 5: // anywhere: another rack, a lane
                    {
                        const auto fx = p.patch().fx;
                        const int slot = pick (kFxSlots), into = pick (kFxSlots);
                        if (fx.slots[size_t (slot)].type < 0 || slot == into) break;
                        const int lanes = fx.slots[size_t (into)].type < 0 ? 0 : fxLanes (fx.slots[size_t (into)].type);
                        int rack = pick (kRacks);
                        if (lanes > 0) { module::Place in; int at = 0; if (module::placeOf (fx, into, in, at)) rack = in.rack; }
                        module::moveEffect (p, slot, lanes > 0 && fxLanes (fx.slots[size_t (slot)].type) == 0 ? module::Place (rack, into, pick (lanes)) : module::Place (rack), pick (3));
                        break;
                    }
                    case 6: p.edit ([&] (Patch& q) { q.fx.slots[size_t (pick (kFxSlots))].impulse = Sample::room (pick (int (Sample::roomNames().size()))); }); break;
                    case 7: p.edit ([&] (Patch& q) { const auto& all = DrawnFilter::presets(); const auto& d = all[size_t (pick (int (all.size())))].second; if (pick (2)) q.drawn[size_t (pick (P::numFilters))] = d; else q.fx.slots[size_t (pick (kFxSlots))].drawn = d; }); break;
                    case 8: p.edit ([&] (Patch& q) { auto& path = q.paths[size_t (pick (P::numLfos))]; path = {}; path.points.clear(); for (int i = 2 + pick (20); i-- > 0;) path.points.push_back ({ uni(), uni() }); path.closed = pick (2); path.round = pick (2); }); break;
                    default:
                    {
                        juce::MemoryBlock b;
                        p.getStateInformation (b);
                        if (pick (2)) for (int i = 0; i < 4; ++i) b[pick (int (b.getSize()))] = char (g()); // damaged on its way
                        p.setStateInformation (b.getData(), int (b.getSize()));
                    }
                }
            loudest = std::max (loudest, block (m, n));
            t += n / rate;
        }
        // Everything is released: pedal, notes, and the settings that may last for ever.
        juce::MidiBuffer off;
        for (int ch = 1; ch <= 16; ++ch) { off.addEvent (juce::MidiMessage::controllerEvent (ch, 64, 0), 0); for (int k = 0; k < 128; ++k) off.addEvent (juce::MidiMessage::noteOff (ch, k), 0); }
        for (int e = 0; e < P::numEnvs; ++e) p.setParam (P::env (e, P::EnvRelease), registry()[size_t (P::env (e, P::EnvRelease))].toNorm (0.5f));
        for (int s = 0; s < kFxSlots; ++s)
        {
            const int type = p.patch().fx.slots[size_t (s)].type;
            if (type == FxKind::Delay) p.setParam (P::fx (s, P::FxFirst + int (FxP::DelayFeedback)), 0.2f);
            if (type == FxKind::Shifter) p.setParam (P::fx (s, P::FxFirst + int (FxP::ShiftFeedback)), 0.2f);
            if (type == FxKind::Reverb) p.setParam (P::fx (s, P::FxFirst + int (FxP::ReverbDecay)), 0.2f);
        }
        double top = 1;
        double waited = 0;
        for (; waited < 60 && (waited < 8 || top > 1e-6); waited += most / rate) { juce::MidiBuffer m; if (waited > 0) off.clear(); top = block (off, most); }
        if (top > 1e-6) { ++left; WARN ("still " << top << " after " << waited << " s, " << p.engine.activeVoices() << " voices, seed " << seed); if (std::getenv ("LUMA_DUMP")) { juce::MemoryBlock b; p.getStateInformation (b); juce::File::getCurrentWorkingDirectory().getChildFile ("out/fuzz.state").replaceWithData (b.getData(), b.getSize()); } }
        if (given) break;
    }
    CAPTURE (loudest);
    CHECK (loudest > 0.01);
    if (given) return; // one round is not the measure
    CHECK (played >= 600);
    measure ("fuzz", double (wrong + left), "<=", 0, "faults");
}
