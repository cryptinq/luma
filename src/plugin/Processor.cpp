#include "plugin/Processor.h"
#include "state/State.h"
#include "ui/Editor.h"

namespace houle
{
Parameter::Parameter (Engine& e, int i)
    : AudioProcessorParameterWithID ({ registry()[size_t (i)].id, 1 }, registry()[size_t (i)].name,
                                     juce::AudioProcessorParameterWithIDAttributes().withAutomatable (registry()[size_t (i)].automatable)),
      info (registry()[size_t (i)]), index (i), engine (e) {}

// Releases what the audio thread has finished with, even when nothing else happens.
struct Processor::Housekeeper final : juce::Timer
{
    explicit Housekeeper (Processor& p) : owner (p) { startTimer (500); }
    void timerCallback() override { const juce::ScopedLock l (owner.lock); owner.engine.collect(); }
    Processor& owner;
};

Processor::Processor() : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true))
{
    for (int i = 0; i < P::Count; ++i)
    {
        auto p = std::make_unique<Parameter> (engine, i);
        params.push_back (p.get());
        addParameter (p.release());
    }
    events.resize (8192);
    housekeeper = std::make_unique<Housekeeper> (*this);
}
Processor::~Processor() = default;

bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void Processor::prepareToPlay (double rate, int) { engine.setOffline (isNonRealtime()); engine.prepare (rate); }
void Processor::setNonRealtime (bool b) noexcept { AudioProcessor::setNonRealtime (b); engine.setOffline (b); }
double Processor::getTailLengthSeconds() const { return 32; }

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    int count = 0;
    keyboard.processNextMidiBuffer (midi, 0, n, true);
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

void Processor::getStateInformation (juce::MemoryBlock& out) { state::write (sound(), editorWidth.load(), out); }
void Processor::setStateInformation (const void* data, int size)
{
    Sound s;
    int width = 0;
    if (! state::read (data, size, s, width)) return;
    setSound (s);
    editorWidth = width;
}

// --- The sound being edited
Patch Processor::patch() const { const juce::ScopedLock l (lock); return current; }

Sound Processor::sound() const
{
    const juce::ScopedLock l (lock);
    Sound s { std::vector<float> (size_t (P::Count)), current };
    for (int i = 0; i < P::Count; ++i) s.values[size_t (i)] = engine.getParam (i);
    return s;
}

void Processor::setSound (const Sound& s)
{
    {
        const juce::ScopedLock l (lock);
        current = s.patch;
        engine.setPatch (current);
        ++changes;
    }
    for (int i = 0; i < P::Count && i < int (s.values.size()); ++i)
        if (parameter (i).getValue() != s.values[size_t (i)]) parameter (i).setValueNotifyingHost (s.values[size_t (i)]);
}

void Processor::beginEdit() { if (depth++ == 0) before = sound(); }

void Processor::endEdit()
{
    jassert (depth > 0);
    if (--depth > 0) return;
    const auto now = sound();
    const auto same = [] (const Sound& a, const Sound& b)
    {
        return a.values == b.values && a.patch.routes == b.patch.routes && a.patch.lfos == b.patch.lfos && a.patch.velocity == b.patch.velocity
            && a.patch.note == b.patch.note && a.patch.macroNames == b.patch.macroNames && a.patch.tables == b.patch.tables && a.patch.name == b.patch.name;
    };
    if (same (before, now)) return;
    undoList.push_back (std::move (before));
    if (undoList.size() > 500) undoList.erase (undoList.begin());
    redoList.clear();
}

void Processor::edit (const std::function<void (Patch&)>& change)
{
    beginEdit();
    {
        const juce::ScopedLock l (lock);
        change (current);
        engine.setPatch (current);
        ++changes;
    }
    endEdit();
}

void Processor::setParam (int index, float norm)
{
    beginEdit();
    auto& p = parameter (index);
    p.beginChangeGesture(); p.setValueNotifyingHost (p.info.snap (norm)); p.endChangeGesture();
    endEdit();
}

bool Processor::undo()
{
    if (undoList.empty()) return false;
    redoList.push_back (sound());
    const auto s = std::move (undoList.back());
    undoList.pop_back();
    setSound (s);
    return true;
}
bool Processor::redo()
{
    if (redoList.empty()) return false;
    undoList.push_back (sound());
    const auto s = std::move (redoList.back());
    redoList.pop_back();
    setSound (s);
    return true;
}

int Processor::addRoute (int source, int dest, float amount)
{
    const auto now = patch();
    int line = -1;
    for (int i = 0; i < int (now.routes.size()); ++i)
    {
        const auto& r = now.routes[size_t (i)];
        if (r.source == source && r.dest == dest && r.aux == Source::None) return i; // it is already there
        if (! r.used() && line < 0) line = i;
    }
    if (line < 0) return -1;
    beginEdit();
    edit ([&] (Patch& p)
    {
        Route r;
        r.source = source; r.dest = dest;
        // These sources rest in the middle of their range.
        r.bipolar = source == Source::PitchBend || source == Source::MpeX || sourceInfo (source).audio;
        p.routes[size_t (line)] = r;
    });
    setParam (P::matrix (line), registry()[size_t (P::matrix (line))].toNorm (amount));
    endEdit();
    return line;
}

void Processor::removeRoute (int line)
{
    beginEdit();
    edit ([&] (Patch& p) { p.routes[size_t (line)] = Route(); });
    setParam (P::matrix (line), registry()[size_t (P::matrix (line))].defaultNorm());
    endEdit();
}

void Processor::initialise()
{
    beginEdit();
    Sound s;
    for (auto& p : registry()) s.values.push_back (p.defaultNorm());
    setSound (s);
    endEdit();
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new houle::Processor(); }
