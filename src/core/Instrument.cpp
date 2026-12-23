#include "core/Instrument.h"
#include "core/Number.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace luma
{
// From 1 to 0, most of the way at once; exactly 0 at the end.
static float fall (double x) noexcept { constexpr float last = 0.006737947f; /* exp (-5) */ return x >= 1 ? 0.0f : x <= 0 ? 1.0f : (same::exp (float (-5 * x)) - last) / (1 - last); }
float ZoneEnvelope::held (double t) const noexcept
{
    t -= double (delay);
    if (t < 0) return 0;
    if (t < double (attack)) return float (t / double (attack));
    t -= double (attack) + double (hold);
    if (t <= 0) return 1;
    return decay > 0 ? sustain + (1 - sustain) * fall (t / double (decay)) : sustain;
}
float ZoneEnvelope::at (double t, double released) const noexcept
{
    if (released < 0 || t < released) return held (t);
    return held (released) * fall ((t - released) / std::max (0.001, double (release)));
}

int Instrument::find (int key, int velocity, float random, uint32_t turn, const Zone* (&found)[layers]) const noexcept
{
    int n = 0;
    for (auto& z : zones)
        if (z.sample && key >= z.lowKey && key <= z.highKey && velocity >= z.lowVelocity && velocity <= z.highVelocity
            && random >= z.lowRandom && (random < z.highRandom || z.highRandom >= 1) && int (turn % uint32_t (std::max (1, z.sequence))) == z.position - 1)
        {
            found[n++] = &z;
            if (n == layers) break;
        }
    return n;
}
bool Instrument::tooMany() const
{
    std::vector<uint8_t> at (128 * 128, 0);
    for (auto& z : zones)
        if (z.sample && z.position == 1 && z.lowRandom <= 0) // one of those that take turns
            for (int k = std::max (0, z.lowKey); k <= std::min (127, z.highKey); ++k)
                for (int v = std::max (1, z.lowVelocity); v <= std::min (127, z.highVelocity); ++v)
                    if (++at[size_t (k * 128 + v)] > layers) return true;
    return false;
}
double Instrument::memory() const
{
    std::set<const Sample*> once; double sum = 0;
    for (auto& z : zones) if (z.sample && once.insert (z.sample.get()).second) sum += double (z.sample->length()) * 16;
    return sum;
}

namespace sfz
{
static std::string lower (std::string s) { for (auto& c : s) c = char (std::tolower (static_cast<unsigned char> (c))); return s; }
static std::string trim (const std::string& s) { const auto a = s.find_first_not_of (" \t\r"), b = s.find_last_not_of (" \t\r"); return a == std::string::npos ? std::string() : s.substr (a, b - a + 1); }
static bool wordy (char c) { return std::isalnum (static_cast<unsigned char> (c)) || c == '_' || c == '$'; }

int note (const std::string& text, int otherwise)
{
    const auto t = lower (trim (text));
    if (t.empty()) return otherwise;
    char* end = nullptr;
    const long n = std::strtol (t.c_str(), &end, 10);
    if (*end == 0) return n >= -1 && n <= 127 ? int (n) : otherwise;
    static constexpr int semis[] = { 9, 11, 0, 2, 4, 5, 7 };
    if (t[0] < 'a' || t[0] > 'g') return otherwise;
    size_t i = 1; int k = semis[t[0] - 'a'];
    if (i < t.size() && (t[i] == '#' || t[i] == 'b')) k += t[i++] == '#' ? 1 : -1;
    const long octave = std::strtol (t.c_str() + i, &end, 10);
    if (i == t.size() || *end != 0 || octave < -1 || octave > 9) return otherwise;
    k += 12 * (int (octave) + 1); // C4 is 60 in this format
    return k >= 0 && k <= 127 ? k : otherwise;
}

namespace
{
const std::set<std::string>& known()
{
    static const std::set<std::string> k { "sample", "default_path", "note_offset", "octave_offset", "key", "lokey", "hikey", "lovel", "hivel", "pitch_keycenter", "pitch_keytrack", "tune", "pitch", "transpose",
        "volume", "group_volume", "amplitude", "pan", "amp_veltrack", "loop_mode", "loopmode", "loop_start", "loopstart", "loop_end", "loopend", "offset", "end", "seq_length", "seq_position", "lorand", "hirand",
        "trigger", "ampeg_delay", "ampeg_attack", "ampeg_hold", "ampeg_decay", "ampeg_sustain", "ampeg_release", "group_label", "region_label", "master_label", "global_label", "sw_label" };
    return k;
}
struct Reader
{
    Text out;
    const std::function<bool (const std::string&, std::string&)>& include;
    std::map<std::string, std::string> defines;
    std::set<std::string> ignored;
    Region control, global, master, group, region;
    Region* now = nullptr;
    size_t read = 0;

    void close()
    {
        if (now != &region) return;
        Region r = control;
        for (auto* from : { &global, &master, &group, &region }) 
        {
            if (from->count ("key")) for (auto* x : { "lokey", "hikey", "pitch_keycenter" }) r.erase (x);
            for (auto& [k, v] : *from) r[k] = v;
        }
        // `key` stands for three others, unless these are said at the same place or below.
        if (const auto trigger = r.find ("trigger"); trigger != r.end() && trigger->second != "attack") ignored.insert ("trigger=" + trigger->second);
        else if (r.count ("sample") && r["sample"][0] != '*') { if (out.regions.size() < 8192) out.regions.push_back (std::move (r)); }
        else if (r.count ("sample")) ignored.insert ("sample=" + r["sample"]);
        region.clear();
    }
    std::string expand (std::string s) const
    {
        for (int guard = 0; guard < 16 && s.find ('$') != std::string::npos; ++guard)
        {
            bool any = false;
            for (auto d = defines.rbegin(); d != defines.rend(); ++d) // the longer names first
                if (const auto at = s.find (d->first); at != std::string::npos) { s.replace (at, d->first.size(), d->second); any = true; break; }
            if (! any) break;
        }
        return s;
    }
    void header (const std::string& name)
    {
        close();
        if (name == "region") now = &region;
        else if (name == "group") { group.clear(); now = &group; }
        else if (name == "master") { group.clear(); master.clear(); now = &master; }
        else if (name == "global") { group.clear(); master.clear(); global.clear(); now = &global; }
        else if (name == "control") now = &control;
        else { now = nullptr; ignored.insert ("<" + name + ">"); }
    }
    void line (std::string s)
    {
        s = expand (std::move (s));
        size_t i = 0;
        while (i < s.size())
        {
            if (std::isspace (static_cast<unsigned char> (s[i]))) { ++i; continue; }
            if (s[i] == '<')
            {
                const auto end = s.find ('>', i);
                if (end == std::string::npos) return;
                header (lower (s.substr (i + 1, end - i - 1)));
                i = end + 1; continue;
            }
            const auto eq = s.find ('=', i);
            if (eq == std::string::npos) return;
            const auto name = lower (trim (s.substr (i, eq - i)));
            // The value goes on until the next opcode: names of files have spaces.
            size_t stop = s.size();
            for (size_t k = eq + 1; k < s.size(); ++k)
            {
                if (s[k] == '<') { stop = k; break; }
                if (s[k] != '=') continue;
                size_t w = k; while (w > eq + 1 && wordy (s[w - 1])) --w;
                if (w > eq + 1 && w < k && std::isspace (static_cast<unsigned char> (s[w - 1]))) { stop = w; break; }
            }
            if (now) (*now)[name] = trim (s.substr (eq + 1, stop - eq - 1));
            if (! known().count (name)) ignored.insert (name);
            i = stop;
        }
    }
    void text (const std::string& all, int depth)
    {
        if ((read += all.size()) > 32u << 20) { out.error = "it is too long"; return; }
        bool comment = false;
        for (size_t at = 0; at < all.size() && out.error.empty();)
        {
            auto end = all.find ('\n', at); if (end == std::string::npos) end = all.size();
            std::string s = all.substr (at, end - at);
            at = end + 1;
            for (size_t from = 0;;) // what is between /* and */, on several lines or not
            {
                if (comment) { const auto e = s.find ("*/", from); if (e == std::string::npos) { s.resize (from); break; } s.erase (from, e + 2 - from); comment = false; }
                const auto b = s.find ("/*", from); if (b == std::string::npos) break;
                comment = true; from = b; 
            }
            if (const auto c = s.find ("//"); c != std::string::npos) s.resize (c);
            s = trim (s);
            if (s.rfind ("#define", 0) == 0)
            {
                const auto rest = trim (s.substr (7)); const auto space = rest.find_first_of (" \t");
                if (rest.size() > 1 && rest[0] == '$' && space != std::string::npos) defines[rest.substr (0, space)] = trim (rest.substr (space));
            }
            else if (s.rfind ("#include", 0) == 0)
            {
                const auto a = s.find ('"'), b = s.rfind ('"');
                std::string more;
                if (depth > 8) out.error = "its files include one another without end";
                else if (a == std::string::npos || b <= a) out.error = "an #include names no file";
                else if (const auto file = expand (s.substr (a + 1, b - a - 1)); ! include || ! include (file, more)) out.error = "it needs " + file + ", which cannot be read";
                else text (more, depth + 1);
            }
            else line (std::move (s));
        }
    }
};
double number (const Region& r, std::initializer_list<const char*> names, double otherwise, double lo, double hi)
{
    for (auto* n : names)
        if (const auto i = r.find (n); i != r.end())
        {
            char* end = nullptr;
            const double v = readNumber (i->second.c_str(), &end);
            if (end != i->second.c_str() && std::isfinite (v)) return clamp (v, lo, hi);
        }
    return otherwise;
}
const std::string& word (const Region& r, std::initializer_list<const char*> names) { static const std::string none; for (auto* n : names) if (const auto i = r.find (n); i != r.end()) return i->second; return none; }
}

Text parse (const std::string& all, const std::function<bool (const std::string&, std::string&)>& include)
{
    Reader r { {}, include, {}, {}, {}, {}, {}, {}, {} };
    r.text (all, 0);
    r.close();
    r.out.ignored.assign (r.ignored.begin(), r.ignored.end());
    if (r.out.error.empty() && r.out.regions.empty()) r.out.error = "it has no region with a sample";
    return std::move (r.out);
}

std::string samplePath (const Region& r)
{
    auto s = word (r, { "default_path" }) + word (r, { "sample" });
    std::replace (s.begin(), s.end(), '\\', '/');
    return s;
}

Zone zone (const Region& r, std::shared_ptr<const Sample> sample, const Loop& in)
{
    Zone z;
    const double length = sample ? std::max (1, sample->length()) : 1;
    z.sample = std::move (sample);
    const int shift = int (number (r, { "note_offset" }, 0, -127, 127) + 12 * number (r, { "octave_offset" }, 0, -10, 10));
    const auto key = [&] (std::initializer_list<const char*> n, int otherwise) { const auto& w = word (r, n); const int k = note (w, -2); return k == -2 ? otherwise : k < 0 ? -1 : clamp (k + shift, 0, 127); };
    const int one = key ({ "key" }, -2);
    z.lowKey = key ({ "lokey" }, one >= 0 ? one : 0); z.highKey = key ({ "hikey" }, one >= 0 ? one : 127);
    if (z.highKey < 0) z.lowKey = 128; // no key plays it
    z.lowVelocity = int (number (r, { "lovel" }, 0, 0, 127)); z.highVelocity = int (number (r, { "hivel" }, 127, 0, 127));
    const bool asFile = lower (word (r, { "pitch_keycenter" })) == "sample";
    z.root = float (asFile && in.root >= 0 ? in.root : key ({ "pitch_keycenter" }, one >= 0 ? one : 60));
    z.tune = float (number (r, { "tune", "pitch" }, asFile ? in.tune : 0, -9600, 9600) / 100 + number (r, { "transpose" }, 0, -127, 127));
    z.track = float (number (r, { "pitch_keytrack" }, 100, -1200, 1200) / 100);
    z.gain = float (same::pow (10.0, (number (r, { "volume" }, 0, -144, 48) + number (r, { "group_volume" }, 0, -144, 48)) / 20) * number (r, { "amplitude" }, 100, 0, 400) / 100);
    z.pan = float (number (r, { "pan" }, 0, -100, 100) / 100);
    z.velocity = float (number (r, { "amp_veltrack" }, 100, -100, 100) / 100);
    z.start = float (number (r, { "offset" }, 0, 0, length) / length);
    const double end = number (r, { "end" }, -2, -2, 1e12);
    z.end = end == -1 ? 0.0f : end < 0 ? 1.0f : float (std::min (1.0, (end + 1) / length));
    if (end == -1) z.sample = nullptr; // this is how a region is switched off
    const auto mode = lower (word (r, { "loop_mode", "loopmode" }));
    const bool inFile = in.start >= 0 && in.end > in.start;
    z.loop = mode == "loop_continuous" ? Zone::Loop : mode == "loop_sustain" ? Zone::Sustain : mode == "one_shot" ? Zone::OneShot : mode.empty() && inFile ? Zone::Loop : Zone::NoLoop;
    z.loopStart = float (number (r, { "loop_start", "loopstart" }, inFile ? in.start : 0, 0, length) / length);
    z.loopEnd = float (std::min (1.0, (number (r, { "loop_end", "loopend" }, inFile ? in.end : length - 1, 0, 1e12) + 1) / length));
    z.lowRandom = float (number (r, { "lorand" }, 0, 0, 1)); z.highRandom = float (number (r, { "hirand" }, 1, 0, 1));
    z.sequence = int (number (r, { "seq_length" }, 1, 1, 100)); z.position = int (number (r, { "seq_position" }, 1, 1, 100));
    const auto seconds = [&] (const char* n, double otherwise) { return float (number (r, { n }, otherwise, 0, 100)); };
    z.env = { seconds ("ampeg_delay", 0), seconds ("ampeg_attack", 0), seconds ("ampeg_hold", 0), seconds ("ampeg_decay", 0), float (number (r, { "ampeg_sustain" }, 100, 0, 100) / 100), seconds ("ampeg_release", 0.001) };
    return z;
}

std::string write (const Zone& z, const std::string& sample)
{
    const double length = z.sample ? z.sample->length() : 1;
    std::string s = "<region>";
    const auto add = [&] (const char* name, double v, double usual) { if (v != usual) s += std::string (" ") + name + "=" + writeNumber ("%.9g", v); };
    add ("lokey", z.lowKey, 0); add ("hikey", z.highKey, 127); add ("lovel", z.lowVelocity, 0); add ("hivel", z.highVelocity, 127);
    add ("pitch_keycenter", double (z.root), 60); add ("tune", double (z.tune) * 100, 0); add ("pitch_keytrack", double (z.track) * 100, 100);
    add ("volume", 20 * same::log10 (std::max (1e-7, double (z.gain))), 0); add ("pan", double (z.pan) * 100, 0); add ("amp_veltrack", double (z.velocity) * 100, 100);
    add ("offset", std::round (double (z.start) * length), 0); if (z.end < 1) add ("end", std::round (double (z.end) * length) - 1, -2);
    if (z.loops()) { s += z.loop == Zone::Loop ? " loop_mode=loop_continuous" : " loop_mode=loop_sustain"; add ("loop_start", std::round (double (z.loopStart) * length), -1); add ("loop_end", std::round (double (z.loopEnd) * length) - 1, -2); }
    else s += z.loop == Zone::OneShot ? " loop_mode=one_shot" : " loop_mode=no_loop";
    add ("lorand", double (z.lowRandom), 0); add ("hirand", double (z.highRandom), 1); add ("seq_length", z.sequence, 1); add ("seq_position", z.position, 1);
    add ("ampeg_delay", double (z.env.delay), 0); add ("ampeg_attack", double (z.env.attack), 0); add ("ampeg_hold", double (z.env.hold), 0); add ("ampeg_decay", double (z.env.decay), 0);
    add ("ampeg_sustain", double (z.env.sustain) * 100, 100); add ("ampeg_release", double (z.env.release), 0.001);
    return s + " sample=" + sample + "\n";
}
}
}
