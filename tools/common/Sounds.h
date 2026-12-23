#pragma once
#include "plugin/Modules.h"
#include "plugin/Processor.h"
#include "core/Filter.h"

// "distortion,delay": these effects in the main rack, with their usual settings.
inline bool addEffects (houle::Processor& p, const juce::String& names)
{
    for (auto& n : juce::StringArray::fromTokens (names, ",", ""))
        if (const int t = houle::findFxType (n.trim().toStdString()); t < 0 || houle::module::addEffect (p, 0, t) < 0) return false;
    return true;
}

// Sounds made for the tests, by name. Every render that uses them is reproducible.
inline bool makeSound (houle::Processor& p, const juce::String& name)
{
    using namespace houle;
    const auto put = [&] (int i, float real) { p.setParam (i, registry()[size_t (i)].toNorm (real)); };
    if (name == "init") return true;
    if (name == "samples") // a recording cut in slices, one that loops, and an instrument with zones
    {
        const auto strokes = [] (double hz, int count)
        {
            std::vector<float> x (96000);
            for (size_t i = 0; i < x.size(); ++i) { const double t = double (i) / 48000, u = std::fmod (t * count / 2, 1.0), k = std::floor (t * count / 2); x[i] = float (0.7 * std::exp (-u * 4) * std::sin (2 * kPi * hz * (1 + 0.25 * k) * t)); }
            auto y = x;
            return Sample::create ("Strokes", 48000, std::move (x), std::move (y));
        };
        auto keys = std::make_shared<Instrument>(); keys->name = "Keys";
        for (int i = 0; i < 6; ++i) { Zone z; z.sample = strokes (110 * std::exp2 (i / 2.0), 1); z.root = float (45 + 6 * i); z.lowKey = i ? 42 + 6 * i : 0; z.highKey = i < 5 ? 47 + 6 * i : 127; z.lowVelocity = 0; z.highVelocity = i % 2 ? 127 : 90; keys->zones.push_back (z); if (i % 2 == 0) { z.lowVelocity = 91; z.highVelocity = 127; keys->zones.push_back (z); } }
        p.edit ([&] (Patch& x) { x.recordings[0].sample = strokes (220, 8); x.recordings[0].slices = recording::grid (*x.recordings[0].sample, 8); x.recordings[1].sample = strokes (110, 1); x.recordings[2].instrument = keys; });
        for (int o = 0; o < 3; ++o) { put (P::osc (o, P::OscOn), 1); put (P::osc (o, P::OscType), o < 2 ? P::TypeSample : P::TypeMultisample); }
        put (P::osc (0, P::RecSlicing), P::SliceKeys);
        put (P::osc (1, P::RecMode), ReadMode::Forward); put (P::osc (1, P::RecLoopStart), 0.2f); put (P::osc (1, P::RecLoopEnd), 0.6f); put (P::osc (1, P::RecFade), 0.3f);
        return true;
    }
    if (name == "mpe") // a sine per note: its pressure is its level, its vertical axis its place from left to right
    {
        put (P::Mpe, 1); put (P::env (0, P::EnvAttack), 0); put (P::env (0, P::EnvRelease), 0.001f);
        put (P::osc (0, P::OscLevel), 0); put (P::osc (0, P::OscPan), -1);
        p.addRoute (Source::MpeZ, P::osc (0, P::OscLevel), 1);
        p.addRoute (Source::MpeY, P::osc (0, P::OscPan), 1);
        return true;
    }
    if (name == "macro") // macro 1 is the only thing that opens the level
    {
        put (P::osc (0, P::OscLevel), 0);
        p.addRoute (Source::Macro1, P::osc (0, P::OscLevel), 1);
        return true;
    }
    if (name == "gate") // open during the first half of every eighth note of the song
    {
        put (P::osc (0, P::OscLevel), 0);
        p.addRoute (Source::Lfo1, P::osc (0, P::OscLevel), 1);
        put (P::lfo (0, P::LfoDivision), 8);
        p.edit ([] (Patch& s) { s.lfos[0].points = { { 0, 1, 0 }, { 0.5f, 1, 0 }, { 0.5f, 0, 0 }, { 1, 0, 0 } }; });
        return true;
    }
    if (name == "short" || name == "arp" || name == "arp-out" || name == "clip") // notes with straight edges; the last three play an eighth note, half of its length, while a key is held
    {
        put (P::env (0, P::EnvAttack), 0); put (P::env (0, P::EnvRelease), 0);
        if (name == "short") return true;
        if (name == "clip")
        {
            put (P::ClipOctave, registry()[size_t (P::ClipOctave)].toReal (0)); // off: the key does not choose the clip
            put (P::clip (0, P::ClipFollow), 1); put (P::clip (0, P::ClipLaunch), 0); put (P::clip (0, P::ClipFromStart), 0); put (P::clip (0, P::ClipGate), 1);
            p.edit ([] (Patch& s) { Clip c; for (int i = 0; i < 8; ++i) c.notes.push_back ({ float (i) * 0.5f, 0.25f, 1, 60 }); s.score.clips[0] = std::make_shared<const Clip> (c); });
            return true;
        }
        put (P::ArpOn, 1); put (P::arp (0, P::ArpDivision), 8); put (P::arp (0, P::ArpGate), 0.5f); put (P::arp (0, P::ArpRestart), P::RestartSong);
        if (name == "arp-out") { put (P::MidiOut, P::OutAll); put (P::osc (0, P::OscLevel), 0); }
        return true;
    }
    if (name == "filters") // both filters, in series, moved by an envelope and an LFO
    {
        put (P::osc (0, P::OscPosition), 2.0f / 7); put (P::osc (1, P::OscOn), 1); put (P::osc (1, P::OscPosition), 0.5f); put (P::osc (1, P::OscBalance), 1);
        for (int o = 0; o < 2; ++o) { put (P::osc (o, P::OscPhaseRandom), 0); put (P::osc (o, P::OscUnison), 3); }
        for (int f = 0; f < 2; ++f) put (P::filter (f, P::FltOn), 1);
        put (P::filter (0, P::FltCutoff), 300); put (P::filter (0, P::FltRes), 0.6f); put (P::filter (0, P::FltDrive), 0.4f); put (P::filter (0, P::FltKey), 0.5f);
        put (P::filter (1, P::FltType), float (findFilterType ("comb_hl"))); put (P::filter (1, P::FltRes), 0.7f); put (P::FilterSeries, 1);
        put (P::env (1, P::EnvDecay), 0.4f); put (P::env (1, P::EnvSustain), 0.2f);
        p.addRoute (Source::Env1 + 1, P::filter (0, P::FltCutoff), 0.5f);
        p.addRoute (Source::Lfo1, P::filter (1, P::FltCutoff), 0.2f);
        return true;
    }
    if (name == "effects") // six of them, one moved by an LFO
    {
        put (P::osc (0, P::OscPosition), 2.0f / 7); put (P::osc (0, P::OscPhaseRandom), 0); put (P::env (0, P::EnvDecay), 0.3f); put (P::env (0, P::EnvSustain), 0.3f);
        if (! addEffects (p, "distortion,chorus,delay,eq,compressor,reverb")) return false;
        p.addRoute (Source::Lfo1, P::fx (0, P::FxFirst + int (FxP::DriveAmount)), 0.4f);
        return true;
    }
    if (name == "everything") // something in every part of the state
    {
        put (P::osc (0, P::OscUnison), 5); put (P::osc (0, P::OscSmooth), 1); put (P::osc (1, P::OscOn), 1); put (P::osc (1, P::OscSemi), 7);
        put (P::env (1, P::EnvSustain), 0.2f); put (P::env (0, P::EnvRelease), 0.4f); put (P::macro (3), 0.37f);
        put (P::strip (0, P::StripOut), P::ToBus1); put (P::strip (1, P::StripBus2), 0.5f); put (P::busOut (1), P::BusToMainEffects); put (P::mixStrip (P::ToBus1, P::MixPan), -0.3f);
        put (P::filter (1, P::FltOn), 1); put (P::filter (1, P::FltType), float (findFilterType ("drawn"))); put (P::sourceBalance (0), 1); put (P::filter (1, P::FltY), 0.7f);
        put (P::lfo (2, P::LfoType), LfoKind::Path); p.addRoute (Source::LfoY1 + 2, P::osc (1, P::OscPan), 0.5f);
        p.addRoute (Source::Lfo1 + 2, P::osc (0, P::OscPosition), 0.6f);
        p.addRoute (Source::Env1 + 1, P::osc (1, P::OscPosition), 0.8f);
        p.addRoute (Source::Velocity, P::osc (0, P::OscPan), -0.5f);
        p.addRoute (Source::Macro1 + 3, P::osc (1, P::OscLevel), 0.4f);
        p.addRoute (Source::Random1, P::osc (0, P::OscFine), 0.05f);
        addEffects (p, "distortion,flanger,delay,reverb");
        module::moveEffect (p, 2, 0, 0); p.setParam (P::fx (1, P::FxOn), 0);
        const int halves = module::addEffect (p, 1, FxKind::SplitThree), wet = module::addEffect (p, { 1, halves, 2 }, FxKind::Shifter); // slots 4 and 5
        module::addEffect (p, 2, FxKind::Utility); module::addEffect (p, { 1, halves, 0 }, FxKind::Convolution); juce::ignoreUnused (wet);
        p.addRoute (Source::Lfo1 + 2, P::fx (2, P::FxFirst + int (FxP::DelayFeedback)), 0.3f);
        p.edit ([] (Patch& s)
        {
            s.fx.slots[0].curves[1].points = { { 0, 0.2f, 0 }, { 0.4f, 0.8f, 0.1f }, { 1, 1, 0 } };
            s.name = "Everything";
            Clip c; c.name = "Swell"; c.length = 6; c.loopStart = 1; c.loopEnd = 5; c.notes = { { 0.5f, 1, 0.7f, 62 }, { 2, 0.25f, 1, 50 } }; c.lanes = { { P::macro (5), { { 0, 0.1f }, { 4, 0.9f, true } } } };
            s.score.clips[3] = std::make_shared<const Clip> (c); s.previewClip = 3;
            ArpPattern a; a.name = "Steps"; a.steps = { { 1, 1, 0.5f }, { ArpStep::Rest }, { ArpStep::All, 0, 1, 0.5f, 0.8f, true, 0.3f, 0.6f } };
            s.score.patterns[2] = std::make_shared<const ArpPattern> (a);
            s.paths[2] = { { { 0.1f, 0.2f }, { 0.7f, 0.9f }, { 0.4f, 0.3f } }, false, false };
            s.drawn[1] = DrawnFilter::make ({ std::vector<DrawnElement> { { DrawnElement::Bell, 440, 3, 12 } }, {}, { { DrawnElement::Low, 900, 2, 0 }, { DrawnElement::Notch, 200, 1, 0 } }, {} });
            std::vector<float> h[2] { std::vector<float> (3000), std::vector<float> (3000) };
            for (size_t i = 0; i < 3000; ++i) for (size_t c = 0; c < 2; ++c) h[c][i] = std::round (std::sin (float (i * i) * 0.001f * float (c + 1)) * (1 - float (i) / 3000) * 8388607.0f) / 8388608.0f;
            s.fx.slots[7].impulse = Sample::create ("Chirp", 48000, h[0], h[1]);
            s.routes[2].aux = Source::NoteNumber; s.routes[2].curve.points = { { 0, 0, 0.5f }, { 1, 1, 0 } };
            s.lfos[2].points = { { 0, 0.2f, 0.4f }, { 0.3f, 1, -0.4f }, { 1, 0, 0 } };
            s.macroNames[3] = "Tide";
            std::vector<float> w (size_t (kFrameSize) * 5);
            for (size_t i = 0; i < w.size(); ++i) w[i] = std::sin (float (i % 2048) * 6.2831853f / 2048 * float (1 + i / 2048)) * 0.8f;
            s.tables[0] = Wavetable::create ("Five Sines", w);
        });
        return true;
    }
    return false;
}
