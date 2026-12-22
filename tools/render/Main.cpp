// houle-render --preset P --midi M --sr 48000 --block 128 --seconds 8 --out a.wav --report a.json
// --sound NAME: one of the test sounds of Sounds.h. --save F: writes the state that was played.
// Without --preset: Init. Without --midi: one held note, chosen with --note 69 --velocity 100 --hold 2.
// --fx distortion,delay: effects of the main rack.
// --set id=value (repeatable) changes a parameter; the value is read with its unit ("440 Hz").
#include "Analysis.h"
#include "Args.h"
#include "Sounds.h"
#include "plugin/Processor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <chrono>
#include <iostream>

using namespace juce;

// Plays like a host would, at a constant tempo, when --bpm is given.
struct Head final : AudioPlayHead
{
    double bpm = 120, rate = 48000; int64 sample = 0;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (true); p.setBpm (bpm); p.setTimeInSamples (sample); p.setTimeInSeconds (double (sample) / rate);
        p.setPpqPosition (double (sample) / rate * bpm / 60); p.setTimeSignature (TimeSignature { 4, 4 });
        return p;
    }
};

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const Args args (argc, argv);
    const auto num = [&] (const char* n, double d) { return args.num (n, d); };
    const double rate = num ("--sr", 48000), seconds = num ("--seconds", 8);
    const int block = jlimit (1, 8192, int (num ("--block", 128))), total = int (seconds * rate);

    houle::Processor p;
    p.enableAllBuses();
    p.setRateAndBufferSizeDetails (rate, block);
    if (args.has ("--preset"))
    {
        MemoryBlock data;
        const auto f = args.file ("--preset");
        if (! f.loadFileAsData (data)) { std::cerr << "cannot read " << f.getFullPathName() << "\n"; return 2; }
        p.setStateInformation (data.getData(), int (data.getSize()));
    }
    if (args.has ("--sound") && ! makeSound (p, args.get ("--sound"))) { std::cerr << "unknown sound\n"; return 2; }
    if (args.has ("--fx") && ! addEffects (p, args.get ("--fx"))) { std::cerr << "unknown effect\n"; return 2; }
    for (const auto& [name, setting] : args.list)
        if (name == "--set")
        {
            const auto id = setting.upToFirstOccurrenceOf ("=", false, false), v = setting.fromFirstOccurrenceOf ("=", false, false);
            const int k = houle::findParam (id.toStdString());
            float n;
            if (k < 0 || ! p.parameter (k).info().parse (v.toStdString(), n)) { std::cerr << "bad --set " << setting << "\n"; return 2; }
            p.parameter (k).setValueNotifyingHost (n);
        }
    if (args.has ("--save"))
    {
        MemoryBlock data; p.getStateInformation (data);
        args.file ("--save").replaceWithData (data.getData(), data.getSize());
    }

    MidiMessageSequence seq;
    if (args.has ("--midi"))
    {
        MidiFile mf; FileInputStream in (args.file ("--midi"));
        if (! in.openedOk() || ! mf.readFrom (in)) { std::cerr << "cannot read the MIDI file\n"; return 2; }
        mf.convertTimestampTicksToSeconds();
        for (int t = 0; t < mf.getNumTracks(); ++t) seq.addSequence (*mf.getTrack (t), 0);
    }
    else
    {
        const int note = int (num ("--note", 69));
        seq.addEvent (MidiMessage::noteOn (1, note, uint8 (num ("--velocity", 100))), 0);
        seq.addEvent (MidiMessage::noteOff (1, note), num ("--hold", 2));
    }
    seq.sort();

    Head head;
    head.bpm = num ("--bpm", 120); head.rate = rate;
    if (args.has ("--bpm")) p.setPlayHead (&head);
    p.setNonRealtime (true);
    p.prepareToPlay (rate, block);
    AudioBuffer<float> out (2, total), chunk (2, block);
    int next = 0;
    double cpu = 0;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = jmin (block, total - pos);
        head.sample = pos;
        AudioBuffer<float> view (chunk.getArrayOfWritePointers(), 2, n);
        MidiBuffer midi;
        for (; next < seq.getNumEvents(); ++next)
        {
            const auto& m = seq.getEventPointer (next)->message;
            const int at = roundToInt (m.getTimeStamp() * rate);
            if (at >= pos + n) break;
            if (! m.isMetaEvent()) midi.addEvent (m, jmax (0, at - pos));
        }
        const auto t0 = std::chrono::steady_clock::now();
        p.processBlock (view, midi);
        cpu += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, view, c, 0, n);
    }

    if (args.has ("--out"))
    {
        const auto f = args.file ("--out");
        f.deleteFile();
        std::unique_ptr<OutputStream> os = f.createOutputStream();
        WavAudioFormat wav;
        auto w = os ? wav.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)
                                                   .withSampleFormat (AudioFormatWriterOptions::SampleFormat::floatingPoint)) : nullptr;
        if (! w || ! w->writeFromAudioSampleBuffer (out, 0, total)) { std::cerr << "cannot write the WAV file\n"; return 2; }
    }

    const auto l = analysis::level (out.getReadPointer (0), size_t (total)), r = analysis::level (out.getReadPointer (1), size_t (total));
    size_t win = 1; while (win * 2 <= size_t (total) && win < 65536) win *= 2;
    const size_t start = jmin (size_t (rate * 0.25), size_t (total) - win);
    const float* x = out.getReadPointer (0) + start;
    const double f0guess = analysis::fundamental (x, win, rate);
    auto* o = new DynamicObject(); var rep (o);
    o->setProperty ("sampleRate", rate); o->setProperty ("block", block); o->setProperty ("seconds", seconds);
    o->setProperty ("peakDb", analysis::db (jmax (l.peak, r.peak))); o->setProperty ("rmsDb", analysis::db (jmax (l.rms, r.rms)));
    o->setProperty ("dc", std::abs (l.dc) > std::abs (r.dc) ? l.dc : r.dc); o->setProperty ("nanCount", l.nan + r.nan);
    double f0 = 0;
    if (f0guess > 0)
    {
        const auto m = analysis::spectrum (x, win);
        f0 = analysis::peakFrequency (m, rate, f0guess, 60);
        const auto w = analysis::worstInharmonic (m, rate, f0, 20000);
        o->setProperty ("worstInharmonicDb", w.db); o->setProperty ("worstInharmonicHz", w.frequency);
    }
    o->setProperty ("fundamentalHz", f0);
    o->setProperty ("cpuPercent", 100 * cpu / seconds);
    const auto text = JSON::toString (rep);
    if (args.has ("--report")) args.file ("--report").replaceWithText (text); else std::cout << text << "\n";
    return l.nan + r.nan ? 1 : 0;
}
