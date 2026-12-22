#include "plugin/Processor.h"
#include "state/State.h"
#include "ui/Editor.h"

namespace houle
{
Parameter::Parameter (Engine& e, int i)
    : AudioProcessorParameterWithID ({ registry()[size_t (i)].id, 1 }, registry()[size_t (i)].name,
                                     juce::AudioProcessorParameterWithIDAttributes().withAutomatable (registry()[size_t (i)].automatable)),
      info (registry()[size_t (i)]), engine (e), index (i) {}

Processor::Processor() : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true))
{
    for (int i = 0; i < P::Count; ++i)
    {
        auto p = std::make_unique<Parameter> (engine, i);
        params.push_back (p.get());
        addParameter (p.release());
    }
    events.resize (8192);
}
Processor::~Processor() = default;

bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void Processor::prepareToPlay (double rate, int) { engine.prepare (rate); }

double Processor::getTailLengthSeconds() const { return 32; }

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    int count = 0;
    for (const auto m : midi)
        if (m.numBytes >= 2 && m.numBytes <= 3 && count < int (events.size()))
            events[size_t (count++)] = { m.samplePosition, m.data[0], m.data[1], m.numBytes > 2 ? m.data[2] : uint8_t (0) };
    midi.clear();

    Transport t;
    if (auto* head = getPlayHead())
        if (const auto p = head->getPosition())
        {
            t.playing = p->getIsPlaying();
            t.looping = p->getIsLooping();
            if (const auto b = p->getBpm(); b && *b > 0) t.bpm = *b;
            if (const auto q = p->getPpqPosition()) t.ppq = *q;
            if (const auto s = p->getTimeInSeconds()) t.seconds = *s;
            if (const auto s = p->getTimeSignature()) { t.numerator = s->numerator; t.denominator = s->denominator; }
            if (const auto l = p->getLoopPoints()) { t.loopStart = l->ppqStart; t.loopEnd = l->ppqEnd; }
        }
    if (buffer.getNumChannels() < 2 || n == 0) return;
    engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), n, events.data(), count, t);
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

void Processor::getStateInformation (juce::MemoryBlock& out) { state::save (*this, out); }
void Processor::setStateInformation (const void* data, int size) { state::load (*this, data, size); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new houle::Processor(); }
