#include "engine/Player.h"
#include <utility>

namespace luma
{
using namespace P;

static constexpr double never = 1e15;

static constexpr double divisions[] = { 128, 64, 32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125, 0.0625, 0.03125, 0.015625 };
static constexpr double launches[] = { 0, 0.25, 0.5, 1, 2 };               // then bars
static constexpr double everys[] = { 0, 1, 2 };
static constexpr double slices[] = { 0.25, 0.5, 1, 2 };
static constexpr double rates[] = { 0.125, 0.25, 0.5, 2.0 / 3, 0.75, 1, 4.0 / 3, 1.5, 2, 4, 8 };
static constexpr double swingUnits[] = { 0.5, 0.25, 0.125 };
template <size_t N> static double orBars (const double (&t)[N], int i, double bar) noexcept { return i < int (N) ? t[i] : bar * double (1 << (i - int (N))); }

// The same draw for the same step, wherever the playback started.
static float draw (int64_t step, uint32_t what) noexcept
{
    Random r; r.seed (uint64_t (step) * 0x100000001B3ull + what);
    return r.uni();
}
static int64_t floorDiv (int64_t a, int64_t b) noexcept { const auto q = a / b; return q * b > a ? q - 1 : q; }
static int64_t floorMod (int64_t a, int64_t b) noexcept { return a - floorDiv (a, b) * b; }

// Element i of a shuffle of n, without the last of a shuffle beginning the next one.
static int shuffled (int64_t round, int i, int n, uint32_t what) noexcept
{
    if (n < 2) return 0;
    const auto make = [&] (int64_t r, std::array<uint8_t, 64>& t)
    {
        for (int k = 0; k < n; ++k) t[size_t (k)] = uint8_t (k);
        for (int k = n - 1; k > 0; --k) std::swap (t[size_t (k)], t[size_t (std::min (k, int (draw (r * 64 + k, what) * float (k + 1))))]);
    };
    n = std::min (n, 64);
    if (n == 2) return i; // there is only one way not to repeat
    std::array<uint8_t, 64> before, t;
    make (round - 1, before); make (round, t);
    if (t[0] == before[size_t (n - 1)]) std::swap (t[0], t[1]); // the last one never moves: n > 2
    return t[size_t (i)];
}

void Player::use (const float* params, const Score* s) noexcept
{
    static const Score nothing;
    if (s == nullptr) s = &nothing;
    v = params;
    if (score == s) return;
    score = s;
    if (clipOn) locate (clipDone());
}

void Player::reset() noexcept
{
    restart();
    numHeld = 0; paths = {}; pedalDown = false; wasLatched = false;
    clipOn = false; next.slot = -1;
    place (0); playing = false; orders = 0; barOff = 0; pickUp = false;
    asked.store (0);
    shownSlot.store (-1); shownArpStep.store (-1);
}

void Player::restart() noexcept
{
    // The notes that sounded are gone, those of the keys held come back through the arpeggiator only.
    // What a clip held in the arpeggiator is let go first: nobody else would.
    for (int i = 0; i < numSounding; ++i) if (const auto n = sounding[size_t (i)]; n.by == ByClip && n.went == Arpeggio) letGo (0, n.key);
    numSounding = 0; clear();
    for (auto& x : paths) if (x.went == Voices) x.went = Nowhere;
    sendOffs();
    started = false; lastKey = -1; expressions = {}; pickUp = true;
    slotNext = -1; slot = slotParam = v != nullptr ? clamp (whole (ArpSlot), 0, numArps - 1) : 0; // that of the new sound, at once
    shownArpSlot.store (slot, std::memory_order_relaxed);
    if (clipOn) stopClip();
}

int Player::samplesTo (double x, bool swung) const noexcept
{
    const double s = ((swung ? swing.played (x) : x) - now) / perSample - 2e-3;
    return s <= 0 ? 0 : s > 1e9 ? 1000000000 : int (std::ceil (s));
}

double Player::nextLine (int launch) const noexcept
{
    // A line that has just gone by, less than a sample ago, is this one.
    const double unit = orBars (launches, launch, barLength()), off = launch < int (std::size (launches)) ? 0 : barOff;
    return unit <= 0 ? written() : std::ceil ((swing.written (now - perSample + 2 * close()) - off) / unit) * unit + off;
}
double Player::onLine (double x, int launch) const noexcept
{
    const double unit = orBars (launches, launch, barLength()), off = launch < int (std::size (launches)) ? 0 : barOff;
    return unit <= 0 ? x : std::floor ((x - off) / unit + 0.5) * unit + off;
}

void Player::jump (double to) noexcept
{
    endAll (ByClip); endAll (ByArp);
    const double before = written(), arpBefore = arpNow();
    place (to);
    const double moved = written() - before, arpMoved = arpNow() - arpBefore;
    // What had its own beginning keeps the same distance to the grid it was launched on.
    if (songMode()) { lastStep = at (done); origin = never; started = false; }
    else if (! started) restartArp();
    else
    {
        const double d = stepLength(), from = onLine (origin + arpMoved, whole (ArpLaunch)) - origin;
        origin += from; lastStep += from;
        lastStep += std::floor ((at (done) - lastStep) / d) * d; // its steps are where they would be, none of them is made up for
    }
    if (next.slot >= 0) next.at = nextLine (whole (P::clip (next.slot, ClipLaunch)));
    if (slotNext >= 0) slotAt = nextLine (whole (ArpLaunch));
    if (clipOn)
    {
        if (! clipWithSong) anchor = onLine (anchor + moved, anchorAt == 0 ? whole (P::clip (clipSlot, ClipLaunch)) : 0);
        const double e = clipNow();
        if (e < 0 && ! clipWithSong) { anchor = written(); anchorAt = 0; }
        locate (clipDone());
    }
}

void Player::begin (const Transport& t, bool mayLaunch) noexcept
{
    bpm = t.bpm; perSample = t.bpm / (60 * rate);
    numerator = clamp (t.numerator, 1, 64); denominator = clamp (t.denominator, 1, 64);
    barOff = t.playing && std::isfinite (t.bar) ? t.bar - std::floor (t.bar / barLength()) * barLength() : 0;
    if (barLength() - barOff < 1e-6) barOff = 0;
    if (t.playing)
    {
        if (! playing || std::fabs (t.ppq - now) > std::max (0.02, 1.5 * perSample)) jump (std::isfinite (t.ppq) ? t.ppq : 0);
        else now = t.ppq;
    }
    else if (playing) { next.slot = -1; if (clipOn) stopClip(); } // the song is over, so is what it had launched, or was about to
    playing = t.playing;

    if (const int a = mayLaunch ? asked.exchange (0, std::memory_order_relaxed) : 0; a > 0)
    {
        if (a == 1) { next.slot = -1; if (clipOn) stopClip(); }
        else launch (a - 2, 0, 1, -1);
    }
}

void Player::settle() noexcept
{
    const Swing s (swingUnits[clamp (whole (SwingUnit), 0, 2)], double (p (SwingAmount)));
    if (s.pair != swing.pair || s.middle != swing.middle)
    {
        const double w = clipOn ? clipNow() : 0;
        swing = s;
        if (clipOn && ! clipWithSong) { anchor = written(); anchorAt = w; }
    }
    if (const int m = whole (MidiOut); m != awayMode) { sendOffs(); awayMode = m; }

    const bool on = p (ArpOn) > 0.5f;
    if (on != arpWasOn)
    {
        arpWasOn = on;
        if (! on)
        {
            // Nobody will play these keys any more.
            endAll (ByArp); numHeld = 0; started = false; pedalDown = false;
            for (auto& x : paths) if (x.went == Arpeggio) x.went = Nowhere;
            for (int i = 0; i < numSounding; ++i) if (sounding[size_t (i)].went == Arpeggio) sounding[size_t (i)].went = Nowhere;
            expressions[0] = 0; shownArpStep.store (-1, std::memory_order_relaxed);
        }
    }
    const bool l = latched();
    if (wasLatched && ! l) dropLatched();
    wasLatched = l;

    if (const int s2 = clamp (whole (ArpSlot), 0, numArps - 1); s2 != slotParam)
    {
        slotParam = s2; slotNext = s2;
        slotAt = numHeld > 0 ? nextLine (whole (ArpLaunch)) : written();
    }
    if (arpSwung() != wasSwung)
    {
        wasSwung = arpSwung();
        regrid();
    }
    if (const int r = whole (arp (slot, ArpRestart)); r != wasRestart)
    {
        wasRestart = r;
        if (! started && numHeld > 0 && ! songMode()) restartArp(); // its first step was still waiting for one of the song
    }
    if (clipOn)
        if (const double r = rates[clamp (whole (P::clip (clipSlot, ClipRate)), 0, int (std::size (rates)) - 1)]; r != clipRate)
        {
            const double e = clipNow(), w = written(), ratio = clipRate / r;
            for (int i = 0; i < numSounding; ++i) if (auto& n = sounding[size_t (i)]; n.by == ByClip) n.end = w + (n.end - w) * ratio;
            clipRate = r;
            if (clipWithSong) { endAll (ByClip); locate (clipDone()); }
            else { anchor = w; anchorAt = e; }
        }
    if (const int mode = recording.load (std::memory_order_relaxed); clipOn && mode != readAs) // it has another end
    {
        if (mode == Extend) // from where it is in the clip, however long it has been looping, and wherever the song is
        {
            const double here = partFrom + clipNow() - partStart;
            endAll (ByClip); clipWithSong = false; anchor = written(); anchorAt = std::max (0.0, here - double (clip().start));
        }
        else if (readAs == Extend && p (P::clip (clipSlot, ClipFromStart)) < 0.5f) { endAll (ByClip); clipWithSong = true; anchor = anchorAt = 0; }
        locate (clipDone());
    }
}

int Player::until (int most) noexcept
{
    if (std::exchange (pickUp, false) && numHeld > 0) restartArp();
    int n = most;
    for (int i = 0; i < numSounding; ++i) n = std::min (n, samplesTo (sounding[size_t (i)].end, sounding[size_t (i)].by == ByClip || wasSwung));
    if (next.slot >= 0) n = std::min (n, samplesTo (next.at));
    if (slotNext >= 0) n = std::min (n, samplesTo (slotAt));
    if (clipOn)
    {
        const auto& notes = clip().notes;
        double e = partStart + partLength;
        if (noteIndex < int (notes.size())) if (const double at = partStart + double (notes[size_t (noteIndex)].start) - partFrom; at < e) e = at;
        n = std::min (n, samplesTo (clipWhen (e)));
    }
    if (numHeld > 0) { int64_t k; n = std::min (n, samplesTo (nextStep (k), wasSwung)); }
    return n;
}

void Player::play() noexcept
{
    for (int i = 0; i < numSounding;) if (due (sounding[size_t (i)].end, sounding[size_t (i)].by == ByClip || wasSwung)) ending (i); else ++i;
    if (slotNext >= 0 && due (slotAt))
    {
        slot = slotNext; slotNext = -1;
        shownArpSlot.store (slot, std::memory_order_relaxed);
        if (arpSwung() != wasSwung || songMode()) { wasSwung = arpSwung(); regrid(); }
        wasRestart = whole (arp (slot, ArpRestart));
        if (p (ArpLaunchRestart) > 0.5f || (! started && numHeld > 0 && ! songMode())) restartArp();
    }
    if (next.slot >= 0 && due (next.at)) { const auto l = next; next.slot = -1; startClip (l); }
    for (int turns = 0; clipOn && turns < 64; ++turns)
    {
        const auto& c = clip();
        const double end = partStart + partLength;
        bool found = false;
        while (noteIndex < int (c.notes.size()))
        {
            const auto& n = c.notes[size_t (noteIndex)];
            const double e = partStart + double (n.start) - partFrom;
            if (e >= end) break;
            if (! due (clipWhen (e))) { found = true; break; }
            ++noteIndex;
            const float vel = n.velocity * (p (P::clip (clipSlot, ClipVelocity)) > 0.5f ? clipVelocity : 1);
            const int key = clamp (n.key + whole (P::clip (clipSlot, ClipShift)) + clipShift, 0, 127);
            const double stop = clipWhen (std::min (e + double (n.length), end)), start = clipWhen (e);
            const int k = outKey (key);
            for (int i = 0; i < numSounding;) if (auto& o = sounding[size_t (i)]; o.by == ByClip && o.key == k) ending (i); else ++i;
            if (awayMode == OutClips) send (true, 0, key, vel);
            const bool taken = arpTakes (k, vel);
            if (taken) hold (0, k, vel); else emit (true, 0, k, vel);
            add ({ stop, start, 0, uint8_t (k), uint8_t (taken ? Arpeggio : Voices), ByClip });
            if (awayMode == OutClips) sounding[size_t (numSounding - 1)].channel = uint8_t (key); // what the output must release
            flash.store (true, std::memory_order_relaxed);
        }
        if (found || ! due (clipWhen (end))) break;
        if (! nextPart()) { stopClip(); break; }
    }
    if (numHeld > 0)
        for (int turns = 0; turns < 8; ++turns)
        {
            int64_t k;
            double when = nextStep (k);
            if (! due (when, wasSwung)) break;
            const double d = stepLength();
            const bool song = songMode(), counted = song && arpSwung(); // counted: from the beginning of the song
            // The rate went up, or the song elsewhere: what is late is played once, never in a row.
            if (when < at (done) - 4 * perSample) { if (counted && started) { lastStep = at (done) - 2 * close(); continue; } when = arpNow(); }
            const double grid = song && (counted || ! started) ? double (k) * d : when;
            if (! started) { started = true; first = k; }
            step (k, when, grid + d - when);
            lastStep = counted ? std::max (grid, when) : grid; index = k + 1;
        }
    done = now + close();
}

// --- What goes out --------------------------------------------------------------------------------
void Player::emit (bool on, int channel, int key, float velocity, float slide, int from, bool arp) noexcept
{
    if (numOut < int (out.size())) out[size_t (numOut++)] = { on, uint8_t (channel), uint8_t (key), velocity, slide, uint8_t (from), arp };
    if (awayMode == OutAll) send (on, channel, key, velocity);
}
void Player::send (bool on, int channel, int key, float velocity) noexcept
{
    auto& word = awayDown[size_t (channel * 2 + key / 64)];
    const uint64_t bit = 1ull << (key % 64);
    if (! on && (word & bit) == 0) return;
    if (numAway >= int (away.size())) return;
    if (on) word |= bit; else word &= ~bit;
    away[size_t (numAway++)] = { on, uint8_t (channel), uint8_t (key), velocity };
}
void Player::sendOffs() noexcept
{
    for (int c = 0; c < 16; ++c)
        for (int k = 0; k < 128; ++k) if (awayDown[size_t (c * 2 + k / 64)] >> (k % 64) & 1) send (false, c, k, 0.5f);
}
int Player::outKey (int key) const noexcept { return p (ScaleOut) > 0.5f ? toScale (key, whole (ScaleRoot), scales()[size_t (whole (ScaleKind))].notes) : key; }
bool Player::arpTakes (int key, float velocity) const noexcept
{
    const int vel = clamp (int (std::lround (velocity * 127)), 1, 127);
    return p (ArpOn) > 0.5f && key >= whole (ArpKeyLow) && key <= whole (ArpKeyHigh) && vel >= whole (ArpVelLow) && vel <= whole (ArpVelHigh);
}
void Player::add (const Sounding& s) noexcept
{
    if (numSounding == int (sounding.size())) { int soonest = 0; for (int i = 1; i < numSounding; ++i) if (sounding[size_t (i)].end < sounding[size_t (soonest)].end) soonest = i; ending (soonest); }
    sounding[size_t (numSounding++)] = s;
}
void Player::ending (int i) noexcept
{
    const auto s = sounding[size_t (i)];
    std::copy (sounding.begin() + i + 1, sounding.begin() + numSounding, sounding.begin() + i); // the order they came in is kept
    --numSounding;
    if (s.by == ByClip)
    {
        if (awayMode == OutClips) send (false, 0, s.channel, 0.5f);
        if (s.went == Arpeggio) letGo (0, s.key); else if (s.went == Voices) emit (false, 0, s.key, 0.5f);
    }
    else emit (false, s.channel, s.key, 0.5f, 0, 0, true);
}
void Player::endAll (int by) noexcept { for (int i = numSounding; --i >= 0;) if (i < numSounding && sounding[size_t (i)].by == by) ending (i); }

// --- The keyboard ----------------------------------------------------------------------------------
void Player::press (int channel, int key, float velocity) noexcept
{
    auto& path = paths[size_t (channel * 128 + key)];
    if (path.went != Nowhere) release (channel, key, 0.5f); // no note off came
    if (! playing && numHeld == 0 && ! clipOn && numSounding == 0 && next.slot < 0) { place (0); lastStep = -1; } // nothing to be in time with

    const auto octave = [&] (int param) { const int o = whole (param); return o > 0 && key / 12 == o - 1 ? key % 12 : -1; };
    if (const int c = octave (ClipOctave); c >= 0)
    {
        path.went = Trigger; path.slot = uint8_t (c);
        if (clipOn && clipSlot == c && p (P::clip (c, ClipGate)) < 0.5f) stopClip(); // a second time: stop
        else launch (c, 0, velocity, channel * 128 + key);
        return;
    }
    if (const int a = octave (ArpOctave); a >= 0)
    {
        path.went = Nowhere;
        slotNext = a; slotAt = numHeld > 0 ? nextLine (whole (ArpLaunch)) : written();
        return;
    }
    const int mode = recording.load (std::memory_order_relaxed);
    int k = clamp (key + whole (Transpose), 0, 127);
    if (const int c = clamp (whole (ClipSlot), 0, numClips - 1); mode == NotRecording && p (P::clip (c, ClipFollow)) > 0.5f)
    {
        path.went = Followed; path.slot = uint8_t (c);
        launch (c, k - 60, velocity, channel * 128 + key);
        return;
    }
    if (p (ScaleIn) > 0.5f) k = toScale (k, whole (ScaleRoot), scales()[size_t (whole (ScaleKind))].notes);
    path.key = uint8_t (k);
    if (mode != NotRecording && clipOn)
        if (const auto in = takenIn.load (std::memory_order_relaxed); in - takenOut.load (std::memory_order_acquire) < taken.size())
        {
            taken[in % taken.size()] = { partFrom + clipNow() - partStart, asWritten (k), uint8_t (clamp (int (std::lround (velocity * 127)), 1, 127)), true, uint8_t (clipSlot) };
            takenIn.store (in + 1, std::memory_order_release);
        }
    if (arpTakes (k, velocity)) { path.went = Arpeggio; hold (channel, k, velocity); }
    else { path.went = Voices; emit (true, channel, k, velocity); }
}

void Player::release (int channel, int key, float velocity) noexcept
{
    auto& path = paths[size_t (channel * 128 + key)];
    const auto was = path;
    path.went = Nowhere;
    const int id = channel * 128 + key;
    switch (was.went)
    {
        case Nowhere: return;
        case Trigger: case Followed:
        {
            const int c = was.slot; // the one it launched, whatever is shown since
            if (p (P::clip (c, ClipGate)) < 0.5f) return;
            if (next.slot >= 0 && next.key == id) next.slot = -1;
            if (clipOn && clipKey == id) stopClip();
            return;
        }
        case Arpeggio: letGo (channel, was.key); break;
        default: emit (false, channel, was.key, velocity); break;
    }
    if (recording.load (std::memory_order_relaxed) != NotRecording && clipOn)
        if (const auto in = takenIn.load (std::memory_order_relaxed); in - takenOut.load (std::memory_order_acquire) < taken.size())
        {
            taken[in % taken.size()] = { partFrom + clipNow() - partStart, asWritten (was.key), 0, false, uint8_t (clipSlot) };
            takenIn.store (in + 1, std::memory_order_release);
        }
}

int Player::take (Taken* to, int most) noexcept
{
    const auto from = takenOut.load (std::memory_order_relaxed), in = takenIn.load (std::memory_order_acquire);
    int n = 0;
    for (; n < most && from + uint32_t (n) != in; ++n) to[n] = taken[(from + uint32_t (n)) % taken.size()];
    takenOut.store (from + uint32_t (n), std::memory_order_release);
    return n;
}

void Player::pedal (bool down) noexcept
{
    pedalDown = down && p (ArpOn) > 0.5f;
    settle();
}

void Player::silence() noexcept
{
    numHeld = 0; started = false; pedalDown = false;
    for (int i = 0; i < numSounding; ++i) if (sounding[size_t (i)].by == ByClip && sounding[size_t (i)].went == Arpeggio) sounding[size_t (i)].went = Nowhere;
    endAll (ByArp); endAll (ByClip);
    next.slot = -1;
    if (clipOn) stopClip();
    paths = {};
    sendOffs();
}

// --- The arpeggiator -------------------------------------------------------------------------------
void Player::hold (int channel, int key, float velocity) noexcept
{
    bool anyDown = false;
    for (int i = 0; i < numHeld; ++i) anyDown |= held[size_t (i)].downs > 0;
    if (! anyDown && numHeld > 0) { numHeld = 0; started = false; } // only latched ones: a new chord takes their place
    const bool newChord = numHeld == 0;
    for (int i = 0; i < numHeld; ++i)
        if (auto& h = held[size_t (i)]; h.key == key && h.channel == channel) { ++h.downs; h.velocity = velocity; if (whole (arp (slot, ArpRestart)) == RestartNote) restartArp(); return; }
    if (numHeld == int (held.size())) return;
    held[size_t (numHeld++)] = { uint8_t (channel), uint8_t (key), velocity, ++orders, 1 };
    sortHeld();
    if (newChord || whole (arp (slot, ArpRestart)) == RestartNote) restartArp();
}

void Player::regrid() noexcept
{
    index = 0; started = false; lastStep = at (done);
    origin = songMode() ? never : arpNow();
}

// The next step is the first one.
void Player::restartArp() noexcept
{
    started = false; index = 0;
    const double unit = orBars (launches, whole (ArpLaunch), barLength());
    origin = unit <= 0 || ! wasSwung ? arpNow() : nextLine (whole (ArpLaunch));
    if (whole (arp (slot, ArpRestart)) == RestartSong)
    {
        // Steps are those of the song. A chord that comes a little late for one of them still plays it.
        const double d = stepLength(), w = arpNow(), late = w - std::floor (w / d + 1e-9) * d;
        const bool again = lastStep > w - late - close() && lastStep <= w + close(); // that one has been played
        lastStep = w - 2 * close();
        if (! again && late > close() && late < std::min (d * 0.25, 0.04 * bpm / 60)) origin = w; else origin = never;
    }
}

void Player::letGo (int channel, int key) noexcept
{
    for (int i = 0; i < numHeld; ++i)
        if (auto& h = held[size_t (i)]; h.key == key && h.channel == channel)
        {
            if (--h.downs > 0) return;
            h.downs = 0;
            if (latched()) return;
            std::copy (held.begin() + i + 1, held.begin() + numHeld, held.begin() + i);
            --numHeld;
            sortHeld();
            if (numHeld == 0) { started = false; expressions[0] = 0; shownArpStep.store (-1, std::memory_order_relaxed); }
            return;
        }
}

void Player::dropLatched() noexcept
{
    int n = 0;
    for (int i = 0; i < numHeld; ++i) if (held[size_t (i)].downs > 0) held[size_t (n++)] = held[size_t (i)];
    numHeld = n;
    sortHeld();
    if (n == 0) { started = false; expressions[0] = 0; shownArpStep.store (-1, std::memory_order_relaxed); }
}

void Player::sortHeld() noexcept
{
    for (int i = 0; i < numHeld; ++i) sorted[size_t (i)] = played[size_t (i)] = uint8_t (i);
    const auto h = [&] (uint8_t i) -> const Held& { return held[i]; };
    std::sort (sorted.begin(), sorted.begin() + numHeld, [&] (uint8_t a, uint8_t b) { return h (a).key != h (b).key ? h (a).key < h (b).key : h (a).channel < h (b).channel; });
    std::sort (played.begin(), played.begin() + numHeld, [&] (uint8_t a, uint8_t b) { return h (a).order < h (b).order; });
}

double Player::stepLength() const noexcept
{
    const float* a = v + arp (slot, 0);
    if (a[ArpSync] < 0.5f) return bpm / 60 / double (a[ArpRate]);
    double d = divisions[clamp (int (std::lround (a[ArpDivision])), 0, int (std::size (divisions)) - 1)];
    if (a[ArpTriplet] > 0.5f) d *= 2.0 / 3;
    if (a[ArpDotted] > 0.5f) d *= 1.5;
    return d;
}

double Player::nextStep (int64_t& k) const noexcept
{
    const double d = stepLength();
    if (whole (arp (slot, ArpRestart)) == RestartSong)
    {
        if (started && ! arpSwung()) { k = index; return lastStep + d; } // in hertz: the rate may move, the steps follow each other
        if (! started && origin < lastStep + 8 * close()) { k = int64_t (std::floor (origin / d + 1e-9)); return origin; } // late for this one
        k = int64_t (std::floor ((lastStep + close()) / d + std::min (1e-9, 0.25 * close() / d))) + 1; // less than a sample, however long the step
        return double (k) * d;
    }
    k = index;
    return started ? lastStep + d : origin;
}

void Player::step (int64_t number, double at, double length) noexcept
{
    const float* a = v + arp (slot, 0);
    const double d = stepLength();
    const auto setting = [&] (int i) { return int (std::lround (a[i])); };
    int64_t k = number;
    if (const double every = orBars (everys, setting (ArpEvery), barLength()); every > 0) k = floorMod (songMode() && setting (ArpEvery) >= int (std::size (everys)) ? k - std::llround (barOff / d) : k, std::max<int64_t> (1, std::llround (every / d)));
    const int64_t since = std::min (number - first, k < 0 ? number - first : std::max<int64_t> (k, 0) + (setting (ArpEvery) > 0 ? 0 : int64_t (1) << 40));

    const int shape = setting (ArpShape), n = numHeld;
    const auto& pattern = *score->patterns[size_t (slot)];
    int cycle = n;
    if (shape == ShapeUpDown) cycle = n == 1 ? 1 : 2 * n - 2;
    else if (shape == ShapeUpDownTwice) cycle = 2 * n;
    else if (shape == ShapeChord) cycle = 1;
    else if (shape == ShapePattern) cycle = int (pattern.steps.size());

    const int64_t j = k + setting (ArpOffset), pass = floorDiv (j, cycle);
    const int i = int (j - pass * cycle);
    const int range = std::max (1, setting (ArpRange)), upDown = setting (ArpRangeShape);
    const int passes = upDown == 2 ? std::max (1, 2 * range - 2) : range;
    const int64_t round = floorDiv (pass, passes);
    // Turns are counted from the first step that was heard.
    if (const int most = setting (ArpRepeats); most > 0 && floorDiv (since, int64_t (cycle) * passes) >= most) { shownArpStep.store (-1, std::memory_order_relaxed); return; }
    int level = int (pass - round * passes);
    if (upDown == 1) level = range - 1 - level;
    else if (upDown == 2 && level >= range) level = 2 * range - 2 - level;
    else if (upDown == 3) level = std::min (range - 1, int (draw (pass, 5) * float (range)));
    const int shift = level * setting (ArpShift);

    ArpStep plain;
    const ArpStep& s = shape == ShapePattern ? pattern.steps[size_t (i)] : plain;
    shownArpStep.store (shape == ShapePattern ? i : -1, std::memory_order_relaxed);
    expressions[0] = shape == ShapePattern ? s.expression : 0;

    const double gate = double (a[ArpGate]) * double (s.length);
    double end = at + length * gate;
    const bool tiedNext = shape == ShapePattern && pattern.steps[size_t (i + 1 == cycle ? 0 : i + 1)].tie;
    if (tiedNext) end = std::max (end, at + length + 3 * perSample); // the next step falls on a whole sample: it must still find the note
    if (s.tie)
    {
        bool any = false;
        for (int q = 0; q < numSounding; ++q) if (auto& o = sounding[size_t (q)]; o.by == ByArp && o.end >= at) { o.end = end; any = true; }
        if (any) return;
    }
    if (s.note == ArpStep::Rest || draw (number, 1) >= a[ArpChance] * s.chance) return;

    float level01 = 1; // of the velocity towards its target
    const double seconds = double (since) * d * 60 / bpm;
    if (a[ArpVelTime] > 0.0005f) level01 = float (same::exp (-4 * seconds / double (a[ArpVelTime])));

    const auto sound = [&] (int which, int more)
    {
        const auto& h = held[size_t (which)];
        int key = h.key + shift + more;
        while (key > 127) key -= 12;
        while (key < 0) key += 12;
        key = outKey (key);
        const float vel = clamp ((a[ArpVelTarget] + (h.velocity - a[ArpVelTarget]) * level01) * s.velocity, 1.0f / 127, 1.0f);
        for (int q = 0; q < numSounding; ++q)
            if (const auto& o = sounding[size_t (q)]; o.by == ByArp && o.key == key && o.channel == h.channel)
            {
                if (o.start == at) return; // twice the same key once in the scale
                ending (q);
                break;
            }
        emit (true, h.channel, key, vel, s.slide > 0 && lastKey >= 0 && lastKey != key ? float (double (s.slide) * d * 60 / bpm) : 0, std::max (0, lastKey), true);
        add ({ end, at, h.channel, uint8_t (key), Voices, ByArp });
        lastKey = key;
    };
    const auto at01 = [&] (int x) { return int (sorted[size_t (x)]); };
    switch (shape)
    {
        case ShapeUp: sound (at01 (i), 0); break;
        case ShapeDown: sound (at01 (n - 1 - i), 0); break;
        case ShapeUpDown: sound (at01 (i < n ? i : 2 * n - 2 - i), 0); break;
        case ShapeUpDownTwice: sound (at01 (i < n ? i : 2 * n - 1 - i), 0); break;
        case ShapeConverge: sound (at01 (i % 2 == 0 ? i / 2 : n - 1 - i / 2), 0); break;
        case ShapeDiverge: { const int c = n - 1 - i; sound (at01 (c % 2 == 0 ? c / 2 : n - 1 - c / 2), 0); break; }
        case ShapeRandom: sound (at01 (std::min (n - 1, int (draw (number, 2) * float (n)))), 0); break;
        case ShapeShuffle: sound (at01 (shuffled (pass, i, n, 3)), 0); break;
        case ShapeChord: for (int q = 0; q < n; ++q) sound (at01 (q), 0); break;
        case ShapePlayed: sound (int (played[size_t (i)]), 0); break;
        default:
            if (s.note == ArpStep::All) for (int q = 0; q < n; ++q) sound (at01 (q), s.octave * 12);
            else sound (at01 ((s.note - 1) % n), 12 * (s.octave + (s.note - 1) / n));
            break;
    }
}

// --- The clips -------------------------------------------------------------------------------------
void Player::launch (int which, int shift, float velocity, int key) noexcept
{
    which = clamp (which, 0, numClips - 1);
    if (! playing && ! clipOn && numHeld == 0 && numSounding == 0) place (0);
    next = { which, shift, key, velocity, nextLine (whole (P::clip (which, ClipLaunch))) };
}

void Player::startClip (const Launch& l) noexcept
{
    endAll (ByClip);
    clipSlot = l.slot; clipShift = l.shift; clipVelocity = l.velocity; clipKey = l.key;
    clipOn = true;
    clipRate = rates[clamp (whole (P::clip (clipSlot, ClipRate)), 0, int (std::size (rates)) - 1)];
    clipWithSong = p (P::clip (clipSlot, ClipFromStart)) < 0.5f && recording.load (std::memory_order_relaxed) != Extend;
    anchor = clipWithSong ? 0 : l.at; anchorAt = 0;
    locate ((clipWithSong ? l.at : 0) * clipRate - 2 * close() * clipRate);
    shownSlot.store (clipSlot, std::memory_order_relaxed);
}

void Player::stopClip() noexcept
{
    endAll (ByClip);
    clipOn = false;
    for (int i = 0; i < kNumExpressions; ++i) expressions[size_t (i + 1)] = 0;
    shownSlot.store (-1, std::memory_order_relaxed);
}

int Player::slice (int64_t number, int count) const noexcept
{
    if (count <= 64) { const auto r = floorDiv (number, count); return shuffled (r, int (number - r * count), count, uint32_t (100 + clipSlot)); }
    return std::min (count - 1, int (draw (number, uint32_t (100 + clipSlot)) * float (count)));
}

void Player::readPart (int64_t number, double start) noexcept
{
    const auto& c = clip();
    const int mode = whole (P::clip (clipSlot, ClipMode));
    part = number; partStart = start; readAs = recording.load (std::memory_order_relaxed);
    const double from = double (c.start), loop = double (c.loopStart), end = double (c.loopEnd);
    if (readAs == Extend) { partFrom = from; partLength = 1e9; }
    else if (mode == ClipShuffles)
    {
        const double unit = std::min (orBars (slices, whole (P::clip (clipSlot, ClipSlice)), barLength()), end - from);
        partFrom = from + unit * slice (number, std::max (1, int ((end - from) / unit + 1e-6)));
        partLength = unit;
    }
    else if (mode == ClipOnce) { partFrom = from; partLength = std::max (double (kMinClipLoop), double (c.length) - from); }
    else if (number == 0) { partFrom = from; partLength = end - from; }
    else { partFrom = loop; partLength = end - loop; }
    noteIndex = 0;
}

bool Player::nextPart() noexcept
{
    if (whole (P::clip (clipSlot, ClipMode)) == ClipOnce) return false;
    readPart (part + 1, partStart + partLength);
    const auto& notes = clip().notes;
    noteIndex = int (std::lower_bound (notes.begin(), notes.end(), partFrom, [] (const ClipNote& n, double t) { return double (n.start) < t; }) - notes.begin());
    return true;
}

// The clip is there, wherever it comes from.
void Player::locate (double e) noexcept
{
    readPart (0, 0);
    if (clipWithSong && whole (P::clip (clipSlot, ClipMode)) == ClipLoops && recording.load (std::memory_order_relaxed) != Extend)
    {
        const double length = double (clip().loopEnd - clip().loopStart); // as if it had always been looping
        const auto number = int64_t (std::floor ((e + 1e-9) / length));
        readPart (std::max<int64_t> (1, std::abs (number) + 1), double (number) * length);
    }
    else if (e >= partLength)
    {
        const double head = partLength;
        readPart (1, head);
        if (whole (P::clip (clipSlot, ClipMode)) != ClipOnce)
        {
            const auto more = int64_t (std::floor ((e - head + 1e-9) / partLength));
            readPart (1 + more, head + double (more) * partLength);
        }
        else partStart = 0;
    }
    else if (e < 0 && clipWithSong)
    {
        const auto number = int64_t (std::floor ((e + 1e-9) / partLength));
        readPart (number, double (number) * partLength);
    }
    const double at = partFrom + e - partStart;
    const auto& notes = clip().notes;
    noteIndex = int (std::lower_bound (notes.begin(), notes.end(), at, [] (const ClipNote& n, double t) { return double (n.start) < t; }) - notes.begin());
}

int Player::drives (std::array<Drive, kMaxLanes>& to) noexcept
{
    if (! clipOn) return 0;
    const double at = partFrom + clipNow() - partStart;
    shownAt.store (float (at), std::memory_order_relaxed);
    int n = 0;
    for (auto& l : clip().lanes)
    {
        if (l.points.empty()) continue;
        const float x = l.at (float (at));
        if (l.target < 0) { if (-l.target <= kNumExpressions) expressions[size_t (-l.target)] = x; }
        else if (l.target < P::Count && n < int (to.size())) to[size_t (n++)] = { l.target, x };
    }
    return n;
}
}
