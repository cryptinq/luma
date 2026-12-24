#include "AudioThread.h"
#include "Helpers.h"
#include "core/Recording.h"
#include <catch2/catch_approx.hpp>
#include <functional>
using namespace luma;

static void playRecording (Patch& p, int osc)
{
    static const auto sweep = [] (double from, double to)
    {
        std::vector<float> x (48000);
        double phase = 0;
        for (size_t i = 0; i < x.size(); ++i) { phase += from * std::pow (to / from, double (i) / 48000) / 48000; x[i] = float (0.5 * std::sin (6.283185307179586 * phase)); }
        auto y = x;
        return Sample::create ("sweep", 48000, std::move (x), std::move (y));
    };
    static const auto up = sweep (200, 1600), down = sweep (1900, 300);
    static const auto instrument = []
    {
        auto i = std::make_shared<Instrument>();
        for (int k = 0; k < 2; ++k) { Zone z; z.sample = k ? down : up; z.lowKey = k ? 61 : 0; z.highKey = k ? 127 : 60; z.env.attack = 0.1f; i->zones.push_back (z); }
        return i;
    }();
    auto& r = p.recordings[size_t (osc)];
    r.sample = up; r.instrument = instrument; r.slices = recording::grid (*up, 100);
}

// The arpeggiator, the clips and the keyboard: something for the parameter d to act on.
static void aroundPlayer (Patch& p, int d, const std::function<void (int, float)>& put)
{
    using namespace P;
    const bool ofArp = d < ArpOn, ofClip = d >= clipBase && d < ClipSlot;
    if (d < clipBase || d == ScaleOut || d == SwingAmount || d == SwingUnit)
    {
        put (ArpOn, 1);
        const int a = ofArp ? (d - arpBase) / ArpParams : 0, which = ofArp ? (d - arpBase) % ArpParams : -1;
        put (ArpSlot, float (a));
        for (int s = 0; s < numArps; ++s) { put (arp (s, ArpDivision), 11); put (arp (s, ArpRange), which == ArpEvery ? 3 : 4); if (! ofArp && s > 0) put (arp (s, ArpDivision), 10); }
        if (which == ArpRate) put (arp (a, ArpSync), 0);
        if (which == ArpRepeats) put (arp (a, ArpRange), 1);
        if (which == ArpVelTarget) put (arp (a, ArpVelTime), 0.3f);
        if (d == ArpLaunch || d == ArpLaunchRestart) for (int s = 0; s < 2; ++s) put (arp (s, ArpRestart), RestartFirst);
        if (d == ArpLaunchRestart) put (ArpOctave, 4);
        if (d == SwingAmount || d == SwingUnit) put (arp (0, ArpDivision), 10);
        if (d == ScaleOut) put (arp (0, ArpShift), 1);
    }
    if (d == SwingUnit) put (SwingAmount, 1);
    if (d == ScaleRoot || d == ScaleIn || d == ScaleOut) put (ScaleKind, 1);
    if (d == ScaleKind || d == ScaleIn) put (ScaleRoot, 1);
    if (ofClip || d == ClipSlot || d == ClipOctave || d == MidiOut)
    {
        const int c = ofClip ? (d - clipBase) / ClipParams : 0, which = ofClip ? (d - clipBase) % ClipParams : -1;
        Clip x; x.length = x.loopEnd = 1; x.notes = { { 0, 0.2f, 0.8f, 60 }, { 0.25f, 0.2f, 0.8f, 64 }, { 0.5f, 0.2f, 0.8f, 67 }, { 0.75f, 0.2f, 0.8f, 71 } }; x.tidy();
        p.score.clips[size_t (c)] = std::make_shared<const Clip> (x);
        for (int k = 0; k < numClips; ++k) { put (clip (k, ClipLaunch), 0); if (d == ClipSlot) put (clip (k, ClipFollow), 1); }
        put (ClipSlot, float (c));
        if (d != ClipOctave && d != ClipSlot) put (ClipOctave, 4);
        if (which == ClipSlice) put (clip (c, ClipMode), ClipShuffles);
    }
}

// A session where octaves have nineteen steps, whose A goes up a second and a half later.
struct SessionTuning final : Retuner
{
    bool connected() noexcept override { return true; }
    bool changed() noexcept override { return ++asked == 40; }
    bool mapped (int, int) noexcept override { return true; }
    double frequency (int key, int) noexcept override { return (asked >= 40 ? 470 : 440) * std::pow (2.0, (key - 69) / 19.0); }
    double period() noexcept override { return 12; }
    int asked = 0;
};

// Plays a few notes in a setting where the parameter d matters. change: what is done to it.
static std::vector<float> playAround (int d, int variant, const std::function<void (Engine&, Patch&)>& change)
{
    SessionTuning session;
    Engine e;
    Patch p;
    const auto put = [&] (int i, float real) { e.setParam (i, e.info (i).toNorm (real)); };
    if (const int slot = fxSlotOf (d); slot >= 0) // in a module that uses it: the delay has as many as a module can have
    {
        p.fx.slots[size_t (slot)].type = FxKind::Delay; p.fx.racks[0] = { slot };
        e.setPatch (p);
        for (int k = 0; k < P::FxSlotParams; ++k) e.setParam (P::fx (slot, k), e.info (P::fx (slot, k)).defaultNorm());
        const auto own = [&] (int k) { return P::fx (slot, P::FxFirst + k); };
        const bool free = d == own (FxP::DelayLeft) || d == own (FxP::DelayRight) || d == own (FxP::DelayHq);
        put (own (FxP::DelaySync), free ? 0.0f : 1.0f); put (own (FxP::DelayLeft), 0.0503f); put (own (FxP::DelayRight), 0.0707f); put (own (FxP::DelayDivLeft), 11); put (own (FxP::DelayDivRight), 10); put (own (FxP::DelayFreq), 5000);
    }
    for (int o = 0; o < P::numOscs; ++o) { put (P::osc (o, P::OscOn), 1); put (P::osc (o, P::OscPosition), 0.3f); put (P::osc (o, P::OscPhaseRandom), 0.3f); put (P::osc (o, P::OscLevel), 0.6f); }
    if (d >= P::oscBase && d < P::subBase)
    {
        const int o = (d - P::oscBase) / P::OscParams, which = (d - P::oscBase) % P::OscParams;
        put (P::osc (o, P::OscUnison), 4);
        if (which >= P::OscTuning && which <= P::OscRatioDown) put (P::osc (o, P::OscTuning), which == P::OscHarmonic || which == P::OscTuning ? 1.0f : 2.0f);
        if (which == P::OscTuning) put (P::osc (o, P::OscHarmonic), 3);
        if (which >= P::OscType) // a recording that changes all along, or two for the keys below and above 60
        {
            playRecording (p, o);
            const auto rec = [&] (int k, float real) { put (P::osc (o, k), real); };
            if (which != P::OscType) rec (P::OscType, float (which >= P::SpecLow ? P::TypeSpectral : which >= P::GrnPosition ? P::TypeGranular : which >= P::SetTimbre && which < P::RecBend ? P::TypeMultisample : P::TypeSample));
            rec (P::RecMode, float (which == P::RecEnd || which == P::RecMode ? ReadMode::OneShot : ReadMode::Forward));
            rec (P::RecLoopStart, 0.05f); rec (P::RecLoopEnd, 0.2f);
            if (which == P::RecEnd) rec (P::RecSpeed, 3); // the notes reach the end
            if (which == P::RecSliceKey || which == P::RecSliceToEnd) rec (P::RecSlicing, P::SliceKeys);
            if (which == P::RecSlice) rec (P::RecSlicing, P::SliceOne);
            if (which >= P::SetDelay) { rec (P::SetOwnEnv, 1); rec (P::SetAttack, 0.05f); rec (P::SetHold, 0.05f); rec (P::SetDecay, 0.1f); rec (P::SetSustain, 0.4f); rec (P::SetRelease, 0.1f); }
            put (P::env (0, P::EnvRelease), 0.5f);
            if (which == P::RecBend) { rec (P::OscKeyTrack, 0); put (P::BendUp, 5); }
            if (which >= P::GrnPosition && which < P::SpecLow)
            {
                rec (P::GrnLength, 0.05f); rec (P::GrnRandPosition, 0);
                if (which == P::GrnRandWarp) { rec (P::warp (0, P::WarpKind), float (WarpMode::LowPass)); rec (P::warp (0, P::WarpAmount), 0.4f); }
            }
            if (which == P::SpecKeep) rec (P::OscCoarse, 7);
        }
        else if (which >= P::OscWarp) // each in turn: the first slot, the second, then the spread
        {
            const int slot = which < P::OscWarp2 ? 0 : 1;
            put (P::osc (o, P::warp (slot, P::WarpKind)), P::warp (slot, P::WarpVar) == which ? float (WarpMode::LowPass) : float (WarpMode::Bend));
            put (P::osc (o, P::warp (slot, P::WarpAmount)), 0.4f);
        }
    }
    if ((d >= P::varyBase && d < P::fxBase) || d == P::VarySteps) { put (P::VarySteps, 8); put (P::vary (1, P::VaryTune), 60); }
    if (d >= P::subBase && d < P::noiseBase) put (P::sub (P::SubOn), 1);
    if (d >= P::noiseBase && d < P::filterBase) { put (P::noise (P::NoiseOn), 1); put (P::noise (P::NoiseStartRandom), d == P::noise (P::NoiseStartRandom) ? 0.3f : 0.0f); if (d == P::noise (P::NoiseLoop)) put (P::noise (P::NoiseCoarse), 40); }
    put (P::PortaTime, 0.1f); put (P::BendUp, 5);
    const auto isBalance = [&] { for (int s = 0; s < P::numSources; ++s) if (d == P::sourceBalance (s) || d == P::sourceRoute (s)) return true; return false; };
    // The mixer: every source plays, only its own filter is on, and a bus that is looked at gets something.
    if (d >= P::mixBase)
    {
        put (P::sub (P::SubOn), 1); put (P::noise (P::NoiseOn), 1); put (P::noise (P::NoiseStartRandom), 0);
        for (int f = 0; f < P::numFilters; ++f)
            if (P::stripOf (d) == P::numSources + f || d == P::filterPan (f)) { put (P::filter (f, P::FltOn), 1); put (P::filter (f, P::FltCutoff), 900); for (int o = 0; o < P::numSources; ++o) put (P::sourceBalance (o), float (f)); }
        for (int m = P::ToBus1; m <= P::ToDirect; ++m) if ((d >= P::mixStrip (m, 0) && d < P::mixStrip (m, P::MixParams)) || (m < P::ToDirect && d == P::busOut (m - 1))) put (P::strip (0, P::StripOut), float (m));
        put (P::mixStrip (P::ToMain, P::MixLevel), d == P::mixStrip (P::ToMain, P::MixLevel) ? 1.0f : 0.6f);
    }
    if (d >= P::filterBase && d < P::filterBase + P::numFilters * P::FltParams && (d - P::filterBase) % P::FltParams == P::FltY) put (d - P::FltY + P::FltType, float (findFilterType ("drawn")));
    if ((d >= P::filterBase && d < P::mixBase) || isBalance())
        for (int f = 0; f < P::numFilters; ++f)
        {
            put (P::filter (f, P::FltOn), 1); put (P::filter (f, P::FltCutoff), f ? 3000.0f : 600.0f); put (P::filter (f, P::FltRes), 0.4f); put (P::filter (f, P::FltDrive), 0.3f);
            for (int o = 0; o < P::numSources; ++o) put (P::sourceBalance (o), d >= P::filterBase ? 0.5f : 0.1f);
        }
    if (P::isMacro (d)) p.routes[0] = { Source::Macro1 + d - P::macroBase, Source::None, P::osc (0, P::OscCoarse) };
    if (P::isMatrix (d)) p.routes[size_t (d - P::matrixBase)] = { Source::Constant, Source::None, P::osc (0, P::OscCoarse) };
    if (P::isLfo (d))
    {
        const int l = (d - P::lfoBase) / P::LfoParams, which = (d - P::lfoBase) % P::LfoParams;
        p.routes[0] = { Source::Lfo1 + l, Source::None, P::osc (0, P::OscCoarse) };
        put (P::lfo (l, P::LfoMode), float (variant)); put (P::lfo (l, P::LfoSync), which == P::LfoRate || which == P::LfoTimesTen ? 0.0f : 1.0f);
        p.lfos[size_t (l)].points = { { 0, 0, 0 }, { 0.2f, 1, 0 }, { 1, 0, 0 } }; // not the same both ways
    }
    if (d >= P::envBase && d < P::lfoBase)
    {
        const int v = (d - P::envBase) / P::EnvParams;
        if (v > 0) p.routes[0] = { Source::Env1 + v, Source::None, P::osc (0, P::OscCoarse) };
        put (P::env (v, P::EnvAttack), 0.05f); put (P::env (v, P::EnvHold), 0.05f); put (P::env (v, P::EnvDecay), 0.1f); put (P::env (v, P::EnvSustain), 0.4f); put (P::env (v, P::EnvRelease), 0.1f);
        put (P::env (0, P::EnvRelease), 0.2f);
    }
    put (P::matrix (0), 0.2f);
    const bool sequenced = d >= P::arpBase && d < P::zoneBase;
    if (sequenced) { aroundPlayer (p, d, put); p.routes[1] = { Source::Velocity, Source::None, P::osc (0, P::OscLevel) }; put (P::matrix (1), 0.5f); } // so that the velocity is heard
    if (P::isLfo (d) && (d - P::lfoBase) % P::LfoParams == P::LfoSwing) put (P::SwingAmount, 1);
    if (d == P::Mono || d == P::Legato || d == P::PortaScaled || d == P::PortaAlways || (P::isLfo (d) && (d - P::lfoBase) % P::LfoParams == P::LfoMono)
        || (d >= P::envBase && d < P::lfoBase && (d - P::envBase) % P::EnvParams == P::EnvLegatoInvert)) put (P::Mono, d == P::Mono || P::isLfo (d) ? 0.0f : 1.0f);
    if (d == P::Legato) { put (P::env (0, P::EnvDecay), 0.1f); put (P::env (0, P::EnvSustain), 0.2f); }
    if (d == P::StealPriority || d == P::Polyphony) put (P::Polyphony, 2);
    if (d == P::MtsEsp || d == P::MtsNoteOn) e.setRetuner (&session);
    if (d == P::MpeBend) put (P::Mpe, 1);
    change (e, p);
    e.setPatch (p);

    std::vector<Note> notes { { 0, 0.5, 48 }, { 0.3, 0.6, 55 } };
    double seconds = 0.8;
    if ((d >= P::varyBase && d < P::fxBase) || d == P::VarySteps) // one note for each step of the variation
    {
        notes.clear(); seconds = 1.8;
        for (int s = 0; s < P::maxVarySteps; ++s) notes.push_back ({ s * 0.2, s * 0.2 + 0.15, 48 + s });
    }
    if (d == P::PortaAlways) notes = { { 0, 0.2, 48 }, { 0.3, 0.6, 60 } };
    if (d == P::StealPriority) notes = { { 0, 0.7, 60, 40 }, { 0.1, 0.7, 48, 120 }, { 0.2, 0.7, 55, 90 }, { 0.4, 0.7, 72, 60 } };
    if (d == P::SameNote) notes = { { 0, 0.2, 48 }, { 0.21, 0.5, 48 } };
    const bool wheel = d >= P::oscBase && d < P::subBase && (d - P::oscBase) % P::OscParams == P::RecBend;
    if (d == P::BendUp || d == P::BendDown || wheel || d == P::Mpe || d == P::MpeBend)
    {
        const bool ofMpe = d == P::Mpe || d == P::MpeBend;
        std::vector<float> l (38400), r (38400);
        const MidiEvent ev[] = { { 0, uint8_t (ofMpe ? 0x91 : 0x90), 48, 100 }, { 4800, uint8_t (ofMpe ? 0xE1 : 0xE0), 0, uint8_t (d == P::BendDown ? 0 : 127) } };
        e.complete();
        e.prepare (48000);
        for (int i = 0; i < 38400; i += 256) { MidiEvent now[2]; int n = 0; for (auto x : ev) if (x.offset >= i && x.offset < i + 256) { x.offset -= i; now[n++] = x; } const int before = AudioThreadScope::violations(); { const AudioThreadScope scope; e.process (l.data() + i, r.data() + i, 256, now, n, {}); } CHECK (AudioThreadScope::violations() == before); }
        return l;
    }
    if (d == P::OfflineQuality) e.setOffline (true);
    e.complete();
    Transport t;
    if (sequenced)
    {
        t.playing = true; t.ppq = 3.3; t.seconds = 1.65;
        // Keys of the octave that commands: the clip that is looked at, the first slot, or the second one a little later.
        if (d == P::ArpOctave || d == P::ClipOctave || d == P::MidiOut) notes.insert (notes.begin(), { 0, 0.3, 36 });
        else if (d == P::ArpLaunchRestart) notes.insert (notes.begin() + 1, { 0.17, 0.2, 37 });
        else if (d >= P::clipBase && d < P::ClipSlot) notes.insert (notes.begin(), { 0, 0.3, 36 + (d - P::clipBase) / P::ClipParams });
    }
    if (d == P::MidiOut) // not heard in this sound, by nature: what goes out is looked at instead
    {
        std::vector<float> out (38400), l (256), r (256);
        const MidiEvent on[] = { { 0, 0x90, 36, 100 }, { 0, 0x90, 48, 100 } };
        e.prepare (48000);
        for (int i = 0; i + 256 <= 38400; i += 256) { const int before = AudioThreadScope::violations(); { const AudioThreadScope scope; e.process (l.data(), r.data(), 256, on, i == 0 ? 2 : 0, t); } CHECK (AudioThreadScope::violations() == before); t.ppq += 256 / 24000.0; for (int k = 0; k < e.numMidiOut(); ++k) out[size_t (i + e.midiOut()[k].offset)] += float (e.midiOut()[k].d1) / 127; }
        return out;
    }
    if (P::isLfo (d)) { t.playing = true; t.ppq = 3.3; t.seconds = 1.65; }
    auto y = render (e, 48000, seconds, 256, notes, t);
    y.l.insert (y.l.end(), y.r.begin(), y.r.end());
    return y.l;
}

TEST_CASE ("Every destination changes the sound, not only the display", "[quick]")
{
    // The same line, with an amount of zero, is the reference.
    int silent = 0;
    for (int d = 0; d < P::Count; ++d)
    {
        const auto& info = registry()[size_t (d)];
        if (! info.modulatable || d == P::matrix (63)) continue;
        if (P::isFx (d) && ! fxMeaning (d, FxKind::Delay)->modulatable) continue;
        for (int variant = 0; variant < 2; ++variant) // LFOs: shared by the voices, then one for each
        {
            if (variant == 1 && ! P::isLfo (d)) continue;
            const auto play = [&] (float amount)
            {
                return playAround (d, variant, [&] (Engine& e, Patch& p)
                {
                    p.routes[63] = { Source::Constant, Source::None, d };
                    e.setParam (P::matrix (63), registry()[size_t (P::matrix (63))].toNorm (amount));
                });
            };
            const auto a = play (0), b = play (info.toNorm (info.def) > 0.6f ? -0.35f : 0.35f);
            CAPTURE (info.id, variant);
            const double change = analysis::differenceDb (a, b);
            CHECK (change > -50);
            silent += change <= -50;
        }
    }
    measure ("destinations_without_effect", silent, "<=", 0, "");
}

TEST_CASE ("param_has_effect", "[quick]")
{
    // Every parameter of the registry, set to its other values one after the other. The list of
    // exceptions is empty: each one has a setting where it is heard.
    int silent = 0;
    for (int d = 0; d < P::Count; ++d)
    {
        const auto& info = registry()[size_t (d)];
        const auto play = [&] (float norm) { return playAround (d, P::isLfo (d) && (d - P::lfoBase) % P::LfoParams == P::LfoHost ? 0 : 1, [&] (Engine& e, Patch&) { if (norm >= 0) e.setParam (d, norm); }); };
        const int choices = info.discrete() ? int (info.max - info.min) + 1 : 3;
        const auto a = play (0);
        double change = -300;
        for (int i = 1; i < std::min (choices, 6) && change < -60; ++i) change = std::max (change, analysis::differenceDb (a, play (float (i) / float (std::min (choices, 6) - 1))));
        CAPTURE (info.id);
        CHECK (change > -60);
        silent += change <= -60;
    }
    measure ("param_has_effect", silent, "<=", 0, "without effect");
}
