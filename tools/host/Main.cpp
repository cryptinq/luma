// houle-host --plugin Houle.vst3 --from a.houle --to b.houle --note 105 --seconds 6 --out x.f32
// houle-host --plugin Houle.vst3 --mpe a.houle --seconds 4 --out x.f32: one instance, the notes of scenario N12
// Two instances of the plug-in, as VST3s: the MIDI output of the first plays the second, whose sound is written.
#include <juce_audio_processors/juce_audio_processors.h>
#include "Args.h"
#include <iostream>

struct Song final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (true); p.setBpm (120.0); p.setTimeInSamples (sample); p.setTimeInSeconds (double (sample) / 48000); p.setPpqPosition (double (sample) / 24000);
        p.setPpqPositionOfLastBarStart (std::floor (double (sample) / 96000) * 4); p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return p;
    }
    int64_t sample = 0;
};

static void give (juce::AudioPluginInstance& p, const juce::File& f)
{
    // What JUCE's loader expects: the state of the component, in its own envelope.
    juce::MemoryBlock b, whole; f.loadFileAsData (b);
    juce::XmlElement x ("VST3PluginState");
    x.createNewChildElement ("IComponent")->addTextElement (b.toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary (x, whole);
    p.setStateInformation (whole.getData(), int (whole.getSize()));
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const Args args (argc, argv);
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, args.file ("--plugin").getFullPathName());
    if (found.isEmpty()) { std::cerr << "no plug-in there\n"; return 2; }
    constexpr int block = 512;
    Song song;
    const bool mpe = args.has ("--mpe");
    std::unique_ptr<juce::AudioPluginInstance> two[2];
    for (int i = 0; i < (mpe ? 1 : 2); ++i)
    {
        juce::String error;
        two[i] = format.createInstanceFromDescription (*found[0], 48000, block, error);
        if (! two[i]) { std::cerr << error << "\n"; return 2; }
        two[i]->setPlayHead (&song);
        two[i]->setNonRealtime (true);
        two[i]->prepareToPlay (48000, block);
        give (*two[i], args.file (mpe ? "--mpe" : i ? "--to" : "--from"));
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    juce::FileOutputStream out (args.file ("--out"));
    if (! out.openedOk()) { std::cerr << "cannot write\n"; return 2; }
    out.setPosition (0); out.truncate();
    juce::AudioBuffer<float> audio (std::max (2, two[0]->getTotalNumOutputChannels()), block);
    const auto end = int64_t (args.num ("--seconds", 6) * 48000);
    for (; song.sample < end; song.sample += block)
    {
        juce::MidiBuffer midi;
        using M = juce::MidiMessage;
        if (mpe)
        {
            const auto at = [&] (int64_t when, const M& m) { if (when >= song.sample && when < song.sample + block) midi.addEvent (m, int (when - song.sample)); };
            for (int c : { 2, 3 }) { at (0, M::pitchWheel (c, 8192)); at (0, M::controllerEvent (c, 74, 0)); at (0, M::noteOn (c, c == 2 ? 57 : 69, uint8_t (100))); at (0, M::channelPressureChange (c, 127)); }
            at (48000, M::pitchWheel (2, 8192 + 341)); at (96000, M::channelPressureChange (3, 0)); at (144000, M::controllerEvent (2, 74, 127));
        }
        else if (song.sample == 0) midi.addEvent (M::noteOn (1, int (args.num ("--note", 60)), 1.0f), 0);
        audio.clear(); two[0]->processBlock (audio, midi); // `midi` is now what it sent
        if (! mpe) { audio.clear(); two[1]->processBlock (audio, midi); }
        for (int i = 0; i < block && song.sample + i < end; ++i) for (int c = 0; c < 2; ++c) out.writeFloat (audio.getSample (c, i));
    }
    for (auto& p : two) if (p) { p->releaseResources(); p.reset(); }
    return 0;
}
