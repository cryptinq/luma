#include "state/ClipFile.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace houle::state
{
bool isMidi (const juce::File& f) { return f.hasFileExtension ("mid;midi"); }

juce::Result readMidi (const juce::File& f, Clip& out)
{
    const auto name = "\"" + f.getFileName() + "\"";
    if (f.getSize() > 16 * 1024 * 1024) return juce::Result::fail (name + " is too large for a clip");
    juce::FileInputStream s (f);
    juce::MidiFile m;
    if (! s.openedOk()) return juce::Result::fail (name + " cannot be read");
    if (! m.readFrom (s)) return juce::Result::fail (name + " is not a MIDI file");
    if (m.getTimeFormat() <= 0) return juce::Result::fail (name + " counts in seconds, not in beats: export it again with a tempo");
    const double each = 1.0 / m.getTimeFormat();
    Clip c;
    c.name = f.getFileNameWithoutExtension().substring (0, 40).toStdString();
    double end = 0;
    bool cut = false;
    for (int t = 0; t < m.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence q (*m.getTrack (t));
        q.updateMatchedPairs();
        for (auto* e : q)
        {
            if (! e->message.isNoteOn()) continue;
            const double at = e->message.getTimeStamp() * each, off = e->noteOffObject ? e->noteOffObject->message.getTimeStamp() * each : at + 0.25;
            if (at >= double (kMaxClipLength) || c.notes.size() >= size_t (kMaxNotes)) { cut = true; continue; }
            c.notes.push_back ({ float (at), float (off - at), e->message.getFloatVelocity(), e->message.getNoteNumber() });
            end = std::max (end, off);
        }
    }
    if (c.notes.empty()) return juce::Result::fail (name + " holds no note");
    c.length = c.loopEnd = float (std::max (4.0, std::ceil (end / 4 - 1e-3) * 4));
    c.tidy();
    out = std::move (c);
    return cut ? juce::Result::fail (name + " is longer than a clip can be: its end was left out") : juce::Result::ok();
}

juce::Result writeMidi (const juce::File& f, const Clip& c)
{
    juce::MidiMessageSequence q;
    constexpr int each = 960;
    q.addEvent (juce::MidiMessage::textMetaEvent (3, juce::String::fromUTF8 (c.name.c_str())), 0);
    for (auto& n : c.notes)
    {
        if (n.start >= c.length) continue;
        q.addEvent (juce::MidiMessage::noteOn (1, n.key, juce::uint8 (juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127)))), std::round (double (n.start) * each));
        q.addEvent (juce::MidiMessage::noteOff (1, n.key), std::round (double (std::min (n.start + n.length, c.length)) * each));
    }
    q.addEvent (juce::MidiMessage::endOfTrack(), std::round (double (c.length) * each));
    juce::MidiFile m;
    m.setTicksPerQuarterNote (each);
    m.addTrack (q);
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    juce::FileOutputStream s (f);
    return s.openedOk() && m.writeTo (s, 1) ? juce::Result::ok() : juce::Result::fail ("\"" + f.getFullPathName() + "\" cannot be written");
}

Clip clipOfSlices (const Recordings& r, int firstKey, double bpm)
{
    Clip c;
    if (! r.sample || r.slices.empty()) return c;
    const double whole = r.sample->length() / r.sample->rate() * bpm / 60;
    c.name = r.sample->name().substr (0, 40);
    for (size_t i = 0; i < r.slices.size() && firstKey + int (i) < 128; ++i)
    {
        const double at = double (r.slices[i]), next = i + 1 < r.slices.size() ? double (r.slices[i + 1]) : 1.0;
        c.notes.push_back ({ float (at * whole), float ((next - at) * whole), 0.8f, firstKey + int (i) });
    }
    c.length = c.loopEnd = float (std::max (1.0, std::ceil (whole - 0.05)));
    c.tidy();
    return c;
}
}
