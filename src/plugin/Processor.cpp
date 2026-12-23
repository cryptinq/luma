#include "plugin/Processor.h"
#include "state/Factory.h"
#include "state/State.h"
#include "ui/Editor.h"
#include <map>

namespace houle
{
Parameter::Parameter (Processor& p, Engine& e, int i)
    : AudioProcessorParameterWithID ({ registry()[size_t (i)].id, 1 }, registry()[size_t (i)].name,
                                     juce::AudioProcessorParameterWithIDAttributes().withAutomatable (registry()[size_t (i)].automatable)),
      index (i), owner (p), engine (e) {}
juce::String Parameter::getName (int most) const
{
    const auto& own = registry()[size_t (index)];
    if (const int slot = fxSlotOf (index), type = slot < 0 ? -1 : engine.effects().typeOf (slot); type >= 0)
        if (const auto* m = fxMeaning (index, type))
            return ("FX " + juce::String (slot + 1) + " " + fxTypes()[size_t (type)].name + " " + (m == &own ? "On" : m->name.c_str())).substring (0, most);
    return juce::String (own.name).substring (0, most);
}
bool Parameter::used() const { const int slot = fxSlotOf (index); return slot < 0 || fxMeaning (index, engine.effects().typeOf (slot)) != nullptr; }

// The type of the filter this parameter is the contextual control of, or -1.
static int filterOfVar (const Engine& e, int index)
{
    if (P::isFx (index))
    {
        const int slot = (index - P::fxBase) / P::FxSlotParams;
        return e.effects().typeOf (slot) == FxKind::Filter && index == P::fx (slot, P::FxFirst + int (FxP::FxFltVar)) ? int (e.info (P::fx (slot, P::FxFirst)).toReal (e.getParam (P::fx (slot, P::FxFirst)))) : -1;
    }
    if (index < P::filterBase || index >= P::FilterSeries || (index - P::filterBase) % P::FltParams != P::FltVar) return -1;
    const int type = index - P::FltVar + P::FltType;
    return int (registry()[size_t (type)].toReal (e.getParam (type)));
}
juce::String Parameter::getText (float v, int) const
{
    std::string s;
    if (const int t = filterOfVar (engine, index); t >= 0 && filterVarText (t, v, s)) return s;
    return juce::String::fromUTF8 (info().text (v).c_str());
}
bool Parameter::parse (const juce::String& t, float& norm) const
{
    const auto s = t.trim().toLowerCase().replaceCharacter (',', '.').toStdString();
    if (const int f = filterOfVar (engine, index); f >= 0 && filterVarParse (f, s, norm)) return true;
    return info().parse (t.toStdString(), norm, double (engine.bpm()));
}
void Parameter::change (float v) { owner.touch (index); setValueNotifyingHost (v); }

// Releases what the audio thread has finished with, and tells the host about the parameters moved
// by MIDI controllers.
struct Processor::Housekeeper final : juce::Timer
{
    explicit Housekeeper (Processor& p) : owner (p) { startTimer (33); }
    void timerCallback() override
    {
        if (++count % 15 == 0) { const juce::ScopedLock l (owner.lock); owner.engine.collect(); }
        if (const int on = owner.engine.announcedMpe(); on >= 0) owner.parameter (P::Mpe).setValueNotifyingHost (float (on)); // seen, kept, and it can be changed
        if (const int cc = owner.learned.exchange (-1); cc >= 0)
            if (const int param = owner.learningParam.exchange (-1); param >= 0) owner.assign (cc, param);
        for (size_t c = 0; c < 128; ++c)
            if (owner.turned[c].exchange (false))
                if (const int i = owner.controllers[c]; i >= 0) owner.parameter (i).sendValueChangedMessageToListeners (owner.parameter (i).getValue());
        owner.mirroring = true;
        for (size_t k = 0; k < 128; ++k)
            if (const bool down = owner.keyDown[k].load (std::memory_order_relaxed); down != owner.keyShown[k])
            {
                owner.keyShown[k] = down;
                down ? owner.keyboard.noteOn (1, int (k), 0.8f) : owner.keyboard.noteOff (1, int (k), 0);
            }
        owner.mirroring = false;
    }
    Processor& owner;
    int count = 0;
};

Processor::Processor() : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true))
{
    for (int i = 0; i < P::Count; ++i)
    {
        auto p = std::make_unique<Parameter> (*this, engine, i);
        params.push_back (p.get());
        addParameter (p.release());
    }
    for (auto& c : controllers) c = -1;
    events.resize (8192); phrases();
    engine.setRetuner (&mts);
    keyboard.addListener (this);
    housekeeper = std::make_unique<Housekeeper> (*this);
}
Processor::~Processor() { keyboard.removeListener (this); }

void Processor::handleNoteOn (juce::MidiKeyboardState*, int c, int k, float v) { pushKey ({ 0, uint8_t (0x90 | (c - 1)), uint8_t (k), uint8_t (juce::jlimit (1, 127, juce::roundToInt (v * 127))) }); }
void Processor::handleNoteOff (juce::MidiKeyboardState*, int c, int k, float) { pushKey ({ 0, uint8_t (0x80 | (c - 1)), uint8_t (k), 64 }); }
void Processor::pushKey (MidiEvent e)
{
    if (mirroring) return; // it is only being shown
    const auto w = keyFifo.write (1);
    if (w.blockSize1 > 0) keyEvents[size_t (w.startIndex1)] = e;
}

bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void Processor::prepareToPlay (double rate, int) { engine.setOffline (isNonRealtime()); engine.prepare (rate); if (takes.started()) takes.start (rate); outgoing.clear(); outgoing.ensureSize (32768); outgoingOurs = true; }
void Processor::setNonRealtime (bool b) noexcept { AudioProcessor::setNonRealtime (b); engine.setOffline (b); }
double Processor::getTailLengthSeconds() const
{
    // The longest release, then the longest reverberation. A delay that repeats for ever has no end to tell.
    double s = 32;
    for (int i = 0; i < kFxSlots; ++i) if (engine.effects().typeOf (i) == FxKind::Reverb) { const int d = P::fx (i, P::FxFirst + int (FxP::ReverbDecay)); s = std::max (s, 32.0 + double (engine.info (d).toReal (engine.getParam (d)))); }
    return s;
}
std::shared_ptr<const Effect> Processor::effect (int slot) const { const juce::ScopedLock l (lock); return engine.effects().effect (slot); }

// The names and the ranges that a host shows follow the modules.
void Processor::tellHost (const FxPatch& old, const FxPatch& now)
{
    const auto type = [] (const FxPatch& p, size_t i) { return i < p.slots.size() ? p.slots[i].type : -1; }; // a step of undo keeps fewer
    for (size_t i = 0; i < size_t (kFxSlots); ++i)
        if (type (old, i) != type (now, i)) { updateHostDisplay (ChangeDetails().withParameterInfoChanged (true)); return; }
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    int count = 0;
    {
        const auto r = keyFifo.read (keyFifo.getNumReady());
        for (int i = 0; i < r.blockSize1; ++i) events[size_t (count++)] = keyEvents[size_t (r.startIndex1 + i)];
        for (int i = 0; i < r.blockSize2; ++i) events[size_t (count++)] = keyEvents[size_t (r.startIndex2 + i)];
    }
    for (const auto m : midi)
        if (m.numBytes >= 2 && m.numBytes <= 3 && count < int (events.size()))
        {
            const int kind = m.data[0] & 0xF0;
            if ((kind == 0x90 || kind == 0x80) && m.numBytes == 3) keyDown[m.data[1] & 127].store (kind == 0x90 && m.data[2] > 0, std::memory_order_relaxed);
            if (kind == 0xB0 && m.numBytes == 3)
            {
                if (m.data[1] == 120 || m.data[1] == 123) for (auto& k : keyDown) k.store (false, std::memory_order_relaxed);
                const size_t cc = m.data[1] & 127;
                if (learningParam.load (std::memory_order_relaxed) >= 0) learned = int (cc);
                if (const int i = controllers[cc].load (std::memory_order_relaxed); i >= 0)
                {
                    engine.setParam (i, params[size_t (i)]->info().snap (float (m.data[2] & 127) / 127));
                    turned[cc].store (true, std::memory_order_relaxed);
                }
            }
            events[size_t (count++)] = { m.samplePosition, m.data[0], m.data[1], m.numBytes > 2 ? m.data[2] : uint8_t (0) };
        }
        else if (m.numBytes > 4 && m.data[0] == 0xF0) mts.message (m.data, m.numBytes);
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
            if (const auto b = p->getPpqPositionOfLastBarStart()) t.bar = *b;
            if (const auto l = p->getLoopPoints()) { t.loopStart = l->ppqStart; t.loopEnd = l->ppqEnd; }
        }
    if (buffer.getNumChannels() < 2 || n == 0) return;
    count = preview.add (events.data(), count, int (events.size()), n, getSampleRate(), t.bpm);
    engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), n, events.data(), count, t);
    takes.add (buffer.getReadPointer (0), buffer.getReadPointer (1), n);
    if (engine.numMidiOut() > 0)
    {
        // The buffer of the host might have to grow: the first time, it gets a large one, which it keeps.
        if (std::exchange (outgoingOurs, false)) midi.swapWith (outgoing);
        for (int i = 0; i < engine.numMidiOut(); ++i) { const auto& e = engine.midiOut()[i]; const uint8_t b[] = { e.status, e.d1, e.d2 }; midi.addEvent (b, 3, juce::jlimit (0, n - 1, e.offset)); }
    }
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
}

juce::AudioProcessorEditor* Processor::createEditor() { takes.start (getSampleRate() > 0 ? getSampleRate() : 48000); return new Editor (*this); }

void Processor::getStateInformation (juce::MemoryBlock& out) 
{
    state::Extras x;
    x.editorWidth = editorWidth;
    for (size_t i = 0; i < 128; ++i) x.controllers[i] = controllers[i];
    for (int i = 0; i < module::NumLocks; ++i) if (locks[size_t (i)]) x.locks.add (module::lockName (i));
    state::write (sound(), x, out);
}
void Processor::setStateInformation (const void* data, int size)
{
    Sound s;
    state::Extras x;
    if (! state::read (data, size, s, x)) return;
    setSound (s);
    editorWidth = x.editorWidth;
    for (int i = 0; i < module::NumLocks; ++i) locks[size_t (i)] = x.locks.contains (module::lockName (i));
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

namespace { struct SoundHeld { explicit SoundHeld (Engine& x) : e (x) { e.hold (true); } ~SoundHeld() { e.hold (false); } Engine& e; }; }

void Processor::setSound (const Sound& s)
{
    ++sounds;
    const SoundHeld out (engine);
    const EffectsHeld held (*this);
    FxPatch old;
    {
        const juce::ScopedLock l (lock);
        old = current.fx;
        current = s.patch;
        engine.setPatch (current);
        ++changes;
    }
    for (int i = 0; i < P::Count && i < int (s.values.size()); ++i)
        if (parameter (i).getValue() != s.values[size_t (i)]) parameter (i).setValueNotifyingHost (s.values[size_t (i)]);
    { const juce::ScopedLock l (lock); engine.complete(); } // an export may start at once
    forget = true;
    tellHost (old, s.patch.fx);
}

void Processor::loadPreset (Sound s)
{
    const auto now = sound();
    module::keepLocked (now, locked(), s);
    // What suits the computer, the song or the player, and not the sound.
    s.patch.tuning = now.patch.tuning;
    for (int i : { int (P::Quality), int (P::OfflineQuality), int (P::A4), int (P::MtsEsp), int (P::MtsNoteOn), int (P::Mpe), int (P::MpeBend) }) s.values[size_t (i)] = now.values[size_t (i)];
    load (s);
}

void Processor::load (const Sound& s)
{
    ++sounds;
    const SoundHeld out (engine);
    const EffectsHeld held (*this);
    beginEdit();
    whole = true;
    edit ([&] (Patch& p) { p = s.patch; });
    for (int i = 0; i < P::Count && i < int (s.values.size()); ++i)
        if (parameter (i).getValue() != s.values[size_t (i)]) parameter (i).change (s.values[size_t (i)]);
    endEdit();
}

void Processor::forgetIfAsked() { if (forget.exchange (false)) { undoList.clear(); redoList.clear(); } }

void Processor::touch (int param)
{
    jassert (depth > 0);
    for (auto& t : touched) if (t.param == param) return;
    touched.push_back ({ param, parameter (param).getValue(), 0 });
}

void Processor::beginEdit()
{
    if (depth++ > 0) return;
    forgetIfAsked();
    before = patch();
    touched.clear();
    whole = false;
}

void Processor::endEdit()
{
    jassert (depth > 0);
    if (--depth > 0) return;
    Step s;
    for (auto& t : touched) if (const float now = parameter (t.param).getValue(); now != t.from) s.values.push_back ({ t.param, t.from, now });
    const auto now = patch();
    if (! (before == now)) { const auto last = undoList.empty() ? nullptr : undoList.back().to; s.follows = last && *last == before; s.from = s.follows ? last : std::make_shared<const Patch> (std::move (before)); // most steps start where the one before ended
        s.to = std::make_shared<Patch> (now); }
    if (s.values.empty() && ! s.from) return;
    s.whole = whole;
    undoList.push_back (std::move (s));
    // No limit to the steps. The older ones keep their tables without what is needed to play them.
    if (const size_t n = undoList.size(); n > 4) pack (undoList[n - 5], n > 5 ? &undoList[n - 6] : nullptr);
    redoList.clear();
}

void Processor::edit (const std::function<void (Patch&)>& change)
{
    beginEdit();
    FxPatch old, now;
    {
        const juce::ScopedLock l (lock);
        old = current.fx;
        change (current);
        now = current.fx;
        engine.setPatch (current);
        ++changes;
    }
    tellHost (old, now);
    endEdit();
}

void Processor::setParam (int index, float norm)
{
    beginEdit();
    auto& p = parameter (index);
    p.beginChangeGesture(); p.change (p.info().snap (norm)); p.endChangeGesture();
    endEdit();
}

// The curves that are as Houle gives them, and the lines of the matrix that do nothing, are most of a patch.
// A step that waits keeps them empty.
template <class F> static void usualCurves (Patch& p, F&& each)
{
    static const Patch usual;
    for (auto& r : p.routes) { each (r.curve, Route::straight()); each (r.auxCurve, Route::straight()); }
    for (size_t i = 0; i < p.lfos.size(); ++i) each (p.lfos[i], usual.lfos[i]);
    for (auto& r : p.remaps) each (r, Route::straight());
    for (auto& x : p.fx.slots) for (auto& c : x.curves) each (c, FxPatch::Slot::line());
}
static void lighten (Patch& p)
{
    while (! p.fx.slots.empty() && p.fx.slots.back() == FxPatch::Slot()) p.fx.slots.pop_back();
    p.fx.slots.shrink_to_fit();
    while (! p.routes.empty() && p.routes.back() == Route()) p.routes.pop_back();
    p.routes.shrink_to_fit();
    usualCurves (p, [] (Shape& c, const Shape& usual) { if (c == usual) std::vector<ShapePoint>().swap (c.points); });
    static const Path usual;
    for (auto& x : p.paths) if (x == usual) decltype (x.points)().swap (x.points);
}
static void computed (Patch& p, std::shared_ptr<const Sample> (*f) (const std::shared_ptr<const Sample>&))
{
    p.noise = f (p.noise);
    for (auto& r : p.recordings) r.sample = f (r.sample);
    for (auto& s : p.fx.slots) s.impulse = f (s.impulse);
}
static void complete (Patch& p)
{
    p.routes.resize (size_t (P::numRoutes)); p.fx.slots.resize (size_t (kFxSlots));
    usualCurves (p, [] (Shape& c, const Shape& usual) { if (c.points.empty()) c = usual; });
    for (auto& x : p.paths) if (x.points.empty()) x = Path();
}

void Processor::pack (Step& s, const Step* previous)
{
    s.values.shrink_to_fit();
    for (auto* side : { &s.from, &s.to })
        if (*side)
        {
            if (side == &s.from && s.follows && previous && previous->to) { s.from = previous->to; continue; } // the same patch, packed already
            auto p = std::make_shared<Patch> (**side);
            for (auto& t : p->tables) if (t && t->playable() && t != Wavetable::basicShapes() && ! t->onlyNamed()) t = factory::keeps (t) ? Wavetable::named (t->name()) : t->packed();
            lighten (*p);
            computed (*p, Sample::light);
            *side = std::move (p);
        }
}

void Processor::go (const Step& s, bool back)
{
    std::unique_ptr<SoundHeld> out;
    if (s.whole) { out = std::make_unique<SoundHeld> (engine); ++sounds; }
    const EffectsHeld held (*this);
    if (s.from)
    {
        const juce::ScopedLock l (lock);
        const auto before = current.tables;
        current = back ? *s.from : *s.to;
        complete (current);
        computed (current, Sample::whole);
        for (size_t i = 0; i < current.tables.size(); ++i) 
        {
            auto& t = current.tables[i];
            if (t && t->onlyNamed()) t = factory::table (t->name());
            else if (t && before[i] && before[i]->sameAs (*t)) t = before[i];
            else if (t && ! t->playable()) t = Wavetable::unpacked (t, before[i].get());
        }
        engine.setPatch (current);
        ++changes;
    }
    for (auto& v : s.values) parameter (v.param).setValueNotifyingHost (back ? v.from : v.to);
    if (s.from) tellHost (s.from->fx, s.to->fx);
}

bool Processor::undo()
{
    forgetIfAsked();
    if (undoList.empty() || depth > 0) return false;
    go (undoList.back(), true);
    redoList.push_back (std::move (undoList.back()));
    undoList.pop_back();
    return true;
}
bool Processor::redo()
{
    forgetIfAsked();
    if (redoList.empty() || depth > 0) return false;
    go (redoList.back(), false);
    undoList.push_back (std::move (redoList.back()));
    redoList.pop_back();
    return true;
}

int Processor::addRoute (int source, int dest, float amount)
{
    const auto now = patch();
    for (int i = 0; i < int (now.routes.size()); ++i)
        if (const auto& r = now.routes[size_t (i)]; r.source == source && r.dest == dest && r.aux == Source::None) return i; // it is already there
    Route r;
    r.source = source; r.dest = dest;
    // These sources rest in the middle of their range.
    r.bipolar = source == Source::PitchBend || source == Source::MpeX || sourceInfo (source).audio;
    return addRoute (r, registry()[size_t (P::matrix (0))].toNorm (amount));
}
int Processor::addRoute (const Route& r, float norm)
{
    const auto now = patch();
    // A free line whose amount something still drives comes last, and without what drives it.
    int line = -1;
    for (bool driven : { false, true })
        for (int i = 0; i < P::numRoutes && line < 0; ++i)
            if (! now.routes[size_t (i)].used() && (driven || std::none_of (now.routes.begin(), now.routes.end(), [&] (const Route& o) { return o.used() && o.dest == P::matrix (i); }))) line = i;
    if (line < 0) return -1;
    beginEdit();
    removeRoute (line);
    edit ([&] (Patch& p) { p.routes[size_t (line)] = r; });
    setParam (P::matrix (line), norm);
    endEdit();
    return line;
}

void Processor::removeRoute (int line)
{
    beginEdit();
    edit ([&] (Patch& p) { p.routes[size_t (line)] = Route(); });
    setParam (P::matrix (line), registry()[size_t (P::matrix (line))].defaultNorm());
    // What drove its amount goes with it: it would drive that of the next one to come here.
    for (int i = 0; i < P::numRoutes; ++i) if (const auto r = patch().routes[size_t (i)]; r.used() && r.dest == P::matrix (line)) removeRoute (i);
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
    const float value = parameter (P::macro (m)).getValue();
    beginEdit();
    const int source = Source::Macro1 + m;
    const auto& amounts = registry()[size_t (P::matrix (0))]; // all the lines have the same range
    std::vector<int> left;
    for (int i = 0; i < P::numRoutes; ++i) if (const auto r = patch().routes[size_t (i)]; r.used() && (r.source == source || r.aux == source)) left.push_back (i);
    std::map<int, float> sums; // what goes to each parameter: added up first, as the engine does, then bounded and rounded once
    const auto write = [&] (bool all)
    {
        const auto r = patch().routes;
        for (auto s = sums.begin(); s != sums.end();)
            if (all || (P::isMatrix (s->first) && std::none_of (left.begin(), left.end(), [&] (int i) { return r[size_t (i)].dest == s->first; }))) // an amount is read when its turn comes
            {
                setParam (s->first, parameter (s->first).getValue() + s->second);
                s = sums.erase (s);
            }
            else ++s;
    };
    while (! left.empty())
    {
        write (false);
        const auto now = patch();
        // Those that drive the amount of another one first, even through a line in between.
        const auto drives = [&] (int j, int i)
        {
            for (int steps = 0; steps < P::numRoutes; ++steps)
            {
                const auto& d = now.routes[size_t (j)];
                if (! d.used() || ! P::isMatrix (d.dest)) return false;
                j = d.dest - P::matrix (0);
                if (j == i) return true;
            }
            return false;
        };
        auto next = std::find_if (left.begin(), left.end(), [&] (int i) { return std::none_of (left.begin(), left.end(), [&] (int j) { return j != i && drives (j, i); }); });
        if (next == left.end()) next = left.begin();
        const int i = *next;
        left.erase (next);
        const auto r = now.routes[size_t (i)];
        const auto real = [&] (int line) { return amounts.toReal (parameter (P::matrix (line)).getValue()); };
        const float set = real (i);
        // What drives its amount may push it to its limit of 100 %. Then only the macro is replaced, by a curve that stays at its value.
        float most = std::fabs (set);
        int other = Source::None;
        for (int j = 0; j < P::numRoutes; ++j)
            if (const auto& d = now.routes[size_t (j)]; j != i && d.used() && d.dest == P::matrix (i))
            {
                const bool driven = std::any_of (now.routes.begin(), now.routes.end(), [&] (const Route& o) { return o.used() && o.dest == P::matrix (j); });
                most += 2 * (driven ? 1.0f : std::fabs (real (j))); // an amount goes from -1 to 1, a value from 0 to 1
                if (d.source != source) other = d.source;
            }
        if (most > 1 && other != Source::None && r.on)
        {
            edit ([&] (Patch& p)
            {
                auto& q = p.routes[size_t (i)];
                const auto still = [&] (Shape& s) { const float y = s.at (value); s = Route::straight(); for (auto& t : s.points) t.y = y; };
                if (r.source == source) { q.source = other; still (q.curve); }
                if (r.aux == source) { q.aux = other; still (q.auxCurve); }
            });
            continue;
        }
        float share = 1; // of its amount that is left once the macro is counted
        const bool alone = r.aux == Source::None || r.aux == source;
        if (r.aux == source) { const float a = r.auxCurve.at (value); share *= r.invert ? 1 - a : a; }
        if (r.source == source) share *= r.curve.at (value) - (r.bipolar ? 0.5f : 0.0f);
        const float amount = set * share;
        // What drives its amount goes on: on the destination itself when the line goes.
        const bool goes = r.source == source && alone;
        for (int j = 0; j < P::numRoutes; ++j)
            if (const auto& d = now.routes[size_t (j)]; j != i && d.used() && d.dest == P::matrix (i) && (r.on || ! goes))
            {
                if (goes) edit ([&] (Patch& p) { p.routes[size_t (j)].dest = r.dest; });
                setParam (P::matrix (j), amounts.toNorm (juce::jlimit (-1.0f, 1.0f, real (j) * share * (goes ? 2.0f : 1.0f)))); // an amount goes from -1 to 1, a value from 0 to 1
            }
        if (goes)
        {
            if (r.on) sums[r.dest] += amount;
            removeRoute (i);
            continue;
        }
        // It still depends on its other source, which becomes the only one.
        edit ([&] (Patch& p)
        {
            auto& q = p.routes[size_t (i)];
            if (r.source == source)
            {
                q.source = r.aux; q.curve = r.auxCurve; q.bipolar = false;
                if (r.invert) for (auto& t : q.curve.points) t.y = 1 - t.y;
            }
            q.aux = Source::None; q.auxCurve = Route::straight(); q.invert = false;
        });
        setParam (P::matrix (i), amounts.toNorm (amount));
    }
    // A line that is gone has no amount any more.
    const auto after = patch().routes;
    for (int i = 0; i < P::numRoutes; ++i) if (! after[size_t (i)].used()) sums.erase (P::matrix (i));
    write (true);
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
    Sound s;
    for (auto& p : registry()) s.values.push_back (p.defaultNorm());
    loadPreset (s); // a preset like the others: what is locked stays
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new houle::Processor(); }
