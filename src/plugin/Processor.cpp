#include "plugin/Processor.h"
#include "state/State.h"
#include "ui/Editor.h"

namespace houle
{
Parameter::Parameter (Engine& e, int i)
    : AudioProcessorParameterWithID ({ registry()[size_t (i)].id, 1 }, registry()[size_t (i)].name,
                                     juce::AudioProcessorParameterWithIDAttributes().withAutomatable (registry()[size_t (i)].automatable)),
      info (registry()[size_t (i)]), index (i), engine (e) {}

// Releases what the audio thread has finished with, and tells the host about the parameters moved
// by MIDI controllers.
struct Processor::Housekeeper final : juce::Timer
{
    explicit Housekeeper (Processor& p) : owner (p) { startTimer (33); }
    void timerCallback() override
    {
        if (++count % 15 == 0) { const juce::ScopedLock l (owner.lock); owner.engine.collect(); }
        if (const int cc = owner.learned.exchange (-1); cc >= 0)
            if (const int param = owner.learningParam.exchange (-1); param >= 0) owner.assign (cc, param);
        for (size_t c = 0; c < 128; ++c)
            if (owner.turned[c].exchange (false))
                if (const int i = owner.controllers[c]; i >= 0) owner.parameter (i).sendValueChangedMessageToListeners (owner.parameter (i).getValue());
    }
    Processor& owner;
    int count = 0;
};

Processor::Processor() : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true))
{
    for (int i = 0; i < P::Count; ++i)
    {
        auto p = std::make_unique<Parameter> (engine, i);
        params.push_back (p.get());
        addParameter (p.release());
    }
    for (auto& c : controllers) c = -1;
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
        {
            if ((m.data[0] & 0xF0) == 0xB0 && m.numBytes == 3)
            {
                const size_t cc = m.data[1] & 127;
                if (learningParam.load (std::memory_order_relaxed) >= 0) learned = int (cc);
                if (const int i = controllers[cc].load (std::memory_order_relaxed); i >= 0)
                {
                    engine.setParam (i, params[size_t (i)]->info.snap (float (m.data[2] & 127) / 127));
                    turned[cc].store (true, std::memory_order_relaxed);
                }
            }
            events[size_t (count++)] = { m.samplePosition, m.data[0], m.data[1], m.numBytes > 2 ? m.data[2] : uint8_t (0) };
        }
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

void Processor::getStateInformation (juce::MemoryBlock& out) 
{
    state::Extras x;
    x.editorWidth = editorWidth;
    for (size_t i = 0; i < 128; ++i) x.controllers[i] = controllers[i];
    state::write (sound(), x, out);
}
void Processor::setStateInformation (const void* data, int size)
{
    Sound s;
    state::Extras x;
    if (! state::read (data, size, s, x)) return;
    setSound (s);
    editorWidth = x.editorWidth;
    for (size_t i = 0; i < 128; ++i) controllers[i] = x.controllers[i];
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

void Processor::rearrange (const std::vector<int>& order)
{
    std::vector<int> place (order.size()); // old line -> new line
    for (size_t i = 0; i < order.size(); ++i) place[size_t (order[i])] = int (i);
    beginEdit();
    std::vector<float> amounts;
    for (int i = 0; i < P::numRoutes; ++i) amounts.push_back (parameter (P::matrix (i)).getValue());
    edit ([&] (Patch& p)
    {
        auto old = p.routes;
        for (size_t i = 0; i < order.size(); ++i)
        {
            auto& r = p.routes[i];
            r = old[size_t (order[i])];
            // A line that drives the amount of another one follows it.
            if (r.used() && P::isMatrix (r.dest)) r.dest = P::matrix (place[size_t (r.dest - P::matrix (0))]);
        }
    });
    for (int i = 0; i < P::numRoutes; ++i)
        if (const float a = amounts[size_t (order[size_t (i)])]; a != parameter (P::matrix (i)).getValue()) setParam (P::matrix (i), a);
    endEdit();
}

void Processor::moveRoute (int from, int to)
{
    std::vector<int> order;
    for (int i = 0; i < P::numRoutes; ++i) if (i != from) order.push_back (i);
    order.insert (order.begin() + juce::jlimit (0, P::numRoutes - 1, to), from);
    rearrange (order);
}

void Processor::sortRoutes (RouteOrder by)
{
    const auto now = patch();
    std::vector<int> order;
    for (int i = 0; i < P::numRoutes; ++i) order.push_back (i);
    const auto key = [&] (int i)
    {
        const auto& r = now.routes[size_t (i)];
        if (! r.used()) return 1e9f;
        if (by == RouteOrder::Source) return float (r.source);
        if (by == RouteOrder::Dest) return float (r.dest);
        return -std::fabs (registry()[size_t (P::matrix (i))].toReal (parameter (P::matrix (i)).getValue()));
    };
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return key (a) < key (b); });
    rearrange (order);
}

void Processor::bakeMacro (int m)
{
    const auto now = patch();
    const float value = parameter (P::macro (m)).getValue();
    beginEdit();
    for (int i = 0; i < P::numRoutes; ++i)
    {
        const auto& r = now.routes[size_t (i)];
        if (! r.used() || r.source != Source::Macro1 + m) continue;
        const float shaped = r.curve.at (value) - (r.bipolar ? 0.5f : 0.0f);
        const float amount = registry()[size_t (P::matrix (i))].toReal (parameter (P::matrix (i)).getValue()) * shaped;
        if (r.aux != Source::None && r.on)
        {
            // It still depends on its auxiliary source: that one becomes the source.
            edit ([&] (Patch& p)
            {
                auto& q = p.routes[size_t (i)];
                q.source = r.aux; q.curve = r.auxCurve; q.aux = Source::None; q.auxCurve = Route::straight(); q.bipolar = q.invert = false;
                if (r.invert) for (auto& t : q.curve.points) t.y = 1 - t.y;
            });
            setParam (P::matrix (i), registry()[size_t (P::matrix (i))].toNorm (amount));
            continue;
        }
        if (r.on) setParam (r.dest, parameter (r.dest).getValue() + amount);
        removeRoute (i);
    }
    endEdit();
}

void Processor::assign (int cc, int param)
{
    // One controller per parameter.
    if (param >= 0) for (auto& c : controllers) if (c == param) c = -1;
    controllers[size_t (cc & 127)] = param;
}
int Processor::controllerOf (int param) const
{
    for (int i = 0; i < 128; ++i) if (controllers[size_t (i)] == param) return i;
    return -1;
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
