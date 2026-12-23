#include "core/Score.h"

namespace houle
{
static float within (float v, float lo, float hi, float otherwise) noexcept { return std::isfinite (v) ? clamp (v, lo, hi) : otherwise; }

float Lane::at (float t) const noexcept
{
    if (points.empty()) return 0;
    const auto after = std::upper_bound (points.begin(), points.end(), t, [] (float x, const Point& p) { return x < p.time; });
    if (after == points.begin()) return points.front().value;
    const auto& a = *(after - 1);
    if (after == points.end() || a.step || after->time <= a.time) return a.value;
    return lerp (a.value, after->value, (t - a.time) / (after->time - a.time));
}

void Clip::tidy()
{
    length = within (length, kMinClipLoop, kMaxClipLength, 4);
    loopEnd = within (loopEnd, kMinClipLoop, length, length);
    loopStart = within (loopStart, 0, loopEnd - kMinClipLoop, 0);
    start = within (start, 0, loopEnd - kMinClipLoop, 0);
    if (notes.size() > size_t (kMaxNotes)) notes.resize (size_t (kMaxNotes));
    if (lanes.size() > size_t (kMaxLanes)) lanes.resize (size_t (kMaxLanes));
    for (auto& n : notes)
    {
        n.start = within (n.start, 0, kMaxClipLength, 0);
        n.length = within (n.length, 1.0f / 256, kMaxClipLength, 0.25f);
        n.velocity = within (n.velocity, 1.0f / 127, 1, 0.8f);
        n.key = clamp (n.key, 0, 127);
    }
    std::stable_sort (notes.begin(), notes.end(), [] (auto& a, auto& b) { return a.start != b.start ? a.start < b.start : a.key < b.key; });
    for (auto& l : lanes)
    {
        if (l.points.size() > size_t (kMaxLanePoints)) l.points.resize (size_t (kMaxLanePoints));
        for (auto& p : l.points) { p.time = within (p.time, 0, kMaxClipLength, 0); p.value = within (p.value, 0, 1, 0); }
        std::stable_sort (l.points.begin(), l.points.end(), [] (auto& a, auto& b) { return a.time < b.time; });
    }
}

void ArpPattern::tidy()
{
    if (steps.empty()) steps.resize (1);
    if (steps.size() > size_t (kMaxArpSteps)) steps.resize (size_t (kMaxArpSteps));
    for (auto& s : steps)
    {
        s.note = clamp (s.note, -1, 16); s.octave = clamp (s.octave, -4, 4);
        s.velocity = within (s.velocity, 0, 1, 1); s.length = within (s.length, 0.01f, 1, 1); s.chance = within (s.chance, 0, 1, 1);
        s.slide = within (s.slide, 0, 1, 0); s.expression = within (s.expression, 0, 1, 0);
    }
}

const std::shared_ptr<const Clip>& Score::blankClip() { static const std::shared_ptr<const Clip> c = std::make_shared<Clip>(); return c; }
const std::shared_ptr<const ArpPattern>& Score::plainPattern()
{
    static const std::shared_ptr<const ArpPattern> p = []
    {
        auto x = std::make_shared<ArpPattern>();
        for (size_t i = 0; i < x->steps.size(); ++i) x->steps[i].note = int (i % 4) + 1;
        return x;
    }();
    return p;
}
Score::Score() { clips.fill (blankClip()); patterns.fill (plainPattern()); }

const std::vector<Scale>& scales()
{
    const auto of = [] (std::initializer_list<int> l) { int m = 0; for (int i : l) m |= 1 << i; return uint16_t (m); };
    static const std::vector<Scale> all {
        { "Chromatic", 0xFFF },
        { "Major", of ({ 0, 2, 4, 5, 7, 9, 11 }) },
        { "Minor", of ({ 0, 2, 3, 5, 7, 8, 10 }) },
        { "Harmonic Minor", of ({ 0, 2, 3, 5, 7, 8, 11 }) },
        { "Melodic Minor", of ({ 0, 2, 3, 5, 7, 9, 11 }) },
        { "Dorian", of ({ 0, 2, 3, 5, 7, 9, 10 }) },
        { "Phrygian", of ({ 0, 1, 3, 5, 7, 8, 10 }) },
        { "Lydian", of ({ 0, 2, 4, 6, 7, 9, 11 }) },
        { "Mixolydian", of ({ 0, 2, 4, 5, 7, 9, 10 }) },
        { "Locrian", of ({ 0, 1, 3, 5, 6, 8, 10 }) },
        { "Major Pentatonic", of ({ 0, 2, 4, 7, 9 }) },
        { "Minor Pentatonic", of ({ 0, 3, 5, 7, 10 }) },
        { "Blues", of ({ 0, 3, 5, 6, 7, 10 }) },
        { "Whole Tone", of ({ 0, 2, 4, 6, 8, 10 }) },
        { "Diminished", of ({ 0, 2, 3, 5, 6, 8, 9, 11 }) },
        { "Phrygian Dominant", of ({ 0, 1, 4, 5, 7, 8, 10 }) },
        { "Double Harmonic", of ({ 0, 1, 4, 5, 7, 8, 11 }) },
    };
    return all;
}
bool inScale (int key, int root, uint16_t notes) noexcept { return (notes >> (((key - root) % 12 + 12) % 12) & 1) != 0; }
int toScale (int key, int root, uint16_t notes) noexcept
{
    for (int d = 0; d < 12; ++d)
    {
        if (key - d >= 0 && inScale (key - d, root, notes)) return key - d;
        if (key + d <= 127 && inScale (key + d, root, notes)) return key + d;
    }
    return key;
}
}
