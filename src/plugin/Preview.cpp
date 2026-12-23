#include "plugin/Preview.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace houle
{
const std::vector<Phrase>& phrases()
{
    static const std::vector<Phrase> all = []
    {
        std::vector<Phrase> v;
        v.push_back ({ "One note", 4, { { 0, 3.5, 48, 100 } } });
        v.push_back ({ "Slow chords", 16, {} });
        const int chords[4][4] = { { 48, 55, 60, 63 }, { 44, 51, 60, 63 }, { 51, 55, 58, 65 }, { 46, 53, 58, 62 } };
        for (int c = 0; c < 4; ++c) for (int k : chords[c]) v.back().notes.push_back ({ c * 4.0, 3.8, k, 88 });
        v.push_back ({ "Stabs", 8, {} });
        for (double t : { 0.0, 0.75, 1.5, 3.0, 4.0, 4.75, 5.5, 6.5 }) for (int k : { 48, 55, 58, 63 }) v.back().notes.push_back ({ t, 0.3, t < 4 ? k : k - 4, t == 0 || t == 4 ? 112 : 84 });
        v.push_back ({ "Bass line", 8, { { 0, 0.7, 36, 112 }, { 0.75, 0.2, 36, 74 }, { 1.5, 0.45, 48, 100 }, { 2, 0.7, 39, 104 }, { 3, 0.45, 41, 92 }, { 3.5, 0.45, 43, 98 },
                                         { 4, 1.2, 36, 114 }, { 5.5, 0.45, 34, 90 }, { 6, 0.9, 32, 106 }, { 7, 0.45, 34, 94 }, { 7.5, 0.6, 46, 110 } } });
        v.push_back ({ "Melody", 16, { { 0, 1.4, 60, 100 }, { 1.5, 0.45, 62, 84 }, { 2, 1.9, 63, 106 }, { 4, 0.9, 67, 112 }, { 5, 0.9, 65, 96 }, { 6, 1.9, 62, 90 }, { 8, 1.4, 63, 104 }, { 9.5, 0.45, 65, 86 },
                                       { 10, 0.95, 67, 110 }, { 11, 0.95, 70, 116 }, { 12, 3.6, 72, 108 } } });
        v.push_back ({ "Arpeggio", 8, {} });
        const int run[] = { 48, 55, 60, 63, 67, 63, 60, 55 };
        for (int i = 0; i < 32; ++i) v.back().notes.push_back ({ i * 0.25, 0.2, run[i % 8] - (i >= 16 ? 4 : 0), i % 4 ? 82 : 110 });
        v.push_back ({ "Hits", 4, { { 0, 0.4, 36, 120 }, { 0.75, 0.2, 48, 80 }, { 1, 0.4, 48, 116 }, { 1.75, 0.2, 60, 72 }, { 2, 0.4, 36, 118 }, { 2.5, 0.3, 43, 96 }, { 3, 0.4, 48, 116 }, { 3.5, 0.2, 60, 88 } } });
        return v;
    }();
    return all;
}
int phraseFor (const std::string& c)
{
    const char* want = c == "Bass" ? "Bass line" : c == "Lead" ? "Melody" : c == "Pad" || c == "Texture" ? "Slow chords" : c == "Pluck" ? "Arpeggio" : c == "Percussion" ? "Hits" : c == "Sequence" ? "One note" : "Stabs";
    for (size_t i = 0; i < phrases().size(); ++i) if (std::string (phrases()[i].name) == want) return int (i);
    return 0;
}

void Preview::put (MidiEvent* e, int& count, int room, MidiEvent x) noexcept
{
    if (count >= room) return;
    int i = count++;
    for (; i > 0 && e[i - 1].offset > x.offset; --i) e[i] = e[i - 1];
    e[i] = x;
}
int Preview::add (MidiEvent* e, int count, int room, int n, double rate, double bpm) noexcept
{
    const auto end = [&] (Held& h, int at) { put (e, count, room, { at, 0x80, uint8_t (h.key), 64 }); h.key = -1; };
    if (const auto s = starts.load (std::memory_order_acquire); s != seen)
    {
        seen = s;
        for (auto& h : held) if (h.key >= 0) end (h, 0);
        clip = wanted.load (std::memory_order_relaxed); beat = 0; next = 0;
    }
    if (clip < 0 || clip >= int (phrases().size()) || ! (rate > 0 && bpm > 1 && bpm < 10000)) return count;
    const auto& c = phrases()[size_t (clip)];
    const double each = bpm / (60 * rate), length = n * each, hair = each * 1e-3; // in quarter notes; what falls on the edge is for the next block
    for (auto& h : held) if (h.key >= 0) { if (h.left < length) end (h, std::min (n - 1, int (h.left / each + 1e-3))); else h.left -= length; }
    for (double from = 0; from < length;)
    {
        if (next < c.notes.size() && c.notes[next].at < beat + length - from - hair)
        {
            const auto& x = c.notes[next++];
            const double at = from + std::max (0.0, x.at - beat);
            const int where = std::min (n - 1, int (at / each + 1e-3));
            for (auto& h : held)
                if (h.key < 0)
                {
                    put (e, count, room, { where, 0x90, uint8_t (x.key), uint8_t (x.velocity) });
                    h = { x.key, at + x.length - length };
                    if (h.left < 0) end (h, std::min (n - 1, std::max (where, int ((at + x.length) / each + 1e-3)))); // shorter than the block
                    break;
                }
            continue;
        }
        if (beat + length - from < c.beats + hair) { beat += length - from; break; }
        from += c.beats - beat; beat = 0; next = 0;
    }
    return count;
}
}
