#include "state/InstrumentFile.h"
#include "state/SampleFile.h"
#include <map>
#include <set>

namespace houle::state
{
static juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
static juce::String placeOf (const juce::File&);
static bool stopped() { return juce::Thread::currentThreadShouldExit(); }

// A path written on another system: case may differ, and separators do.
static juce::File follow (const juce::File& from, const juce::String& path)
{
    if (path.isEmpty()) return {};
    auto f = from;
    for (auto& part : juce::StringArray::fromTokens (path.replaceCharacter ('\\', '/'), "/", ""))
    {
        if (part.isEmpty() || part == ".") continue;
        if (part == "..") { f = f.getParentDirectory(); continue; }
        auto next = f.getChildFile (part);
        if (! next.exists())
            for (const auto& e : juce::RangedDirectoryIterator (f, false, "*", juce::File::findFilesAndDirectories))
                if (e.getFile().getFileName().equalsIgnoreCase (part)) { next = e.getFile(); break; }
        f = next;
    }
    return f.existsAsFile() ? f : juce::File();
}

LoadedInstrument loadInstrument (const juce::File& file, const juce::File& also, const std::function<void (float)>& progress)
{
    LoadedInstrument out;
    if (! file.existsAsFile()) { out.error = file.getFileName() + " cannot be found."; return out; }
    if (file.getSize() > (8 << 20)) { out.error = file.getFileName() + " is too large for an SFZ file."; return out; }
    const auto folder = file.getParentDirectory();
    const auto text = sfz::parse (file.loadFileAsString().toStdString(), [&] (const std::string& name, std::string& more)
    {
        const auto f = follow (folder, utf8 (name));
        if (f == juce::File() || f.getSize() > (8 << 20)) return false;
        more = f.loadFileAsString().toStdString();
        return true;
    });
    if (! text.error.empty()) { out.error = file.getFileName() + ": " + utf8 (text.error) + "."; return out; }
    for (auto& i : text.ignored) out.ignored.add (utf8 (i));

    std::multimap<juce::String, juce::File> elsewhere;  // by name, in the other folder
    if (also.isDirectory())
        for (const auto& e : juce::RangedDirectoryIterator (also, true, "*", juce::File::findFiles))
        {
            elsewhere.emplace (e.getFile().getFileName().toLowerCase(), e.getFile());
            if (stopped() || elsewhere.size() >= 200000) break; // a whole disk: enough
        }
    if (stopped()) return out;
    // Several may have the same name: the one whose folders are named alike, from the last one up.
    bool used = false;
    const auto lookFor = [&] (const juce::String& path) -> juce::File
    {
        auto wanted = juce::StringArray::fromTokens (path.toLowerCase(), "/", ""); wanted.removeEmptyStrings();
        juce::File best; int most = -1;
        const auto [a, b] = elsewhere.equal_range (wanted[wanted.size() - 1]);
        for (auto i = a; i != b; ++i)
        {
            int same = 0;
            for (auto f = i->second; same < wanted.size() && f.getFileName().toLowerCase() == wanted[wanted.size() - 1 - same]; f = f.getParentDirectory()) ++same;
            if (same > most || (same == most && i->second.getFullPathName() < best.getFullPathName())) { most = same; best = i->second; }
        }
        used |= most > 0;
        return best;
    };

    auto made = std::make_shared<Instrument>();
    made->name = file.getFileNameWithoutExtension().toStdString(); made->file = placeOfInstrument (file).toStdString();
    struct Known { std::shared_ptr<const Sample> sample; sfz::Loop loop; };
    std::map<std::string, Known> known;
    double bytes = 0;
    size_t done = 0;
    for (auto& r : text.regions)
    {
        if (stopped()) return {};
        const auto path = sfz::samplePath (r);
        auto it = known.find (path);
        if (it == known.end())
        {
            Known k;
            auto f = follow (folder, utf8 (path));
            if (f == juce::File() && ! elsewhere.empty()) f = lookFor (utf8 (path));
            juce::String error;
            if (f != juce::File()) k.sample = loadSample (f, error, longestSample, &k.loop);
            if (k.sample && (bytes += double (k.sample->length()) * 16) > largestInstrument) { out.error = file.getFileName() + " is too large: its recordings would take more than " + juce::String (largestInstrument / 1e9, 0) + " GB of memory."; return out; }
            if (! k.sample) out.missing.add (utf8 (path) + (f == juce::File() ? "" : " (damaged)"));
            it = known.emplace (path, std::move (k)).first;
        }
        if (it->second.sample) if (auto z = sfz::zone (r, it->second.sample, it->second.loop); z.sample) made->zones.push_back (std::move (z));
        if (progress) progress (float (++done) / float (text.regions.size()));
    }
    if (made->zones.empty())
    {
        out.error = out.missing.isEmpty() ? file.getFileName() + " has nothing to play." : "The recordings of " + file.getFileName() + " are not where it says (" + out.missing[0] + ").";
        return out;
    }
    made->missing = out.missing.size();
    if (used) made->folder = placeOf (also).toStdString();
    if (made->tooMany()) out.ignored.add ("more than " + juce::String (Instrument::layers) + " recordings at once");
    for (auto& i : out.ignored) made->ignored.push_back (i.toStdString());
    out.instrument = std::move (made);
    return out;
}
juce::File findFolder (const juce::String& place)
{
    if (place.isEmpty() || place.startsWith ("//") || place.startsWith ("\\\\")) return {};
    const auto f = juce::File::isAbsolutePath (place) ? juce::File (place) : userFolder().getChildFile (place);
    return f.isDirectory() ? f : juce::File();
}

juce::String placeOfInstrument (const juce::File& f) { return placeOf (f); }
static juce::String placeOf (const juce::File& f)
{
    return (f.isAChildOf (userFolder()) ? f.getRelativePathFrom (userFolder()) : f.getFullPathName()).replaceCharacter ('\\', '/');
}
juce::File findInstrument (const juce::String& place)
{
    if (! place.endsWithIgnoreCase (".sfz") || place.startsWith ("//") || place.startsWith ("\\\\")) return {}; // a sound sends nobody to a server
    if (juce::File::isAbsolutePath (place)) { if (const juce::File f (place); f.existsAsFile()) return f; }
    else if (const auto f = userFolder().getChildFile (place); f.isAChildOf (userFolder()) && f.existsAsFile()) return f;
    // It has moved, perhaps with the project, to another computer.
    const auto name = place.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    for (const auto& e : juce::RangedDirectoryIterator (userFolder(), true, "*.sfz;*.SFZ", juce::File::findFiles)) if (e.getFile().getFileName().equalsIgnoreCase (name)) return e.getFile();
    return {};
}

// Name, file, each recording once in FLAC, then the zones as an SFZ text whose samples are numbers.
bool encodeInstrument (const Instrument& x, juce::MemoryBlock& out)
{
    juce::MemoryOutputStream w (out, false);
    w.writeString (utf8 (x.name)); w.writeString (utf8 (x.file));
    std::vector<const Sample*> once;
    std::string zones;
    for (auto& z : x.zones)
    {
        if (! z.sample) continue;
        auto at = std::find (once.begin(), once.end(), z.sample.get());
        if (at == once.end()) { once.push_back (z.sample.get()); at = once.end() - 1; }
        zones += sfz::write (z, std::to_string (at - once.begin()));
    }
    w.writeInt (int (once.size()));
    for (auto* s : once)
    {
        juce::MemoryBlock flac;
        if (! encodeSample (*s, flac)) return false;
        w.writeString (utf8 (s->name())); w.writeInt (int (flac.getSize())); w.write (flac.getData(), flac.getSize());
    }
    w.writeString (utf8 (zones));
    juce::StringArray ignored; for (auto& i : x.ignored) ignored.add (utf8 (i));
    w.writeString (ignored.joinIntoString ("\n"));
    return true;
}
std::shared_ptr<const Instrument> decodeInstrument (const void* data, size_t size)
{
    juce::MemoryInputStream r (data, size, false);
    auto x = std::make_shared<Instrument>();
    x->name = r.readString().toStdString(); x->file = r.readString().toStdString();
    const int count = r.readInt();
    if (count < 0 || count > 8192) return {};
    std::vector<std::shared_ptr<const Sample>> all;
    for (int i = 0; i < count; ++i)
    {
        const auto name = r.readString();
        const int n = r.readInt();
        if (n <= 0 || n > r.getNumBytesRemaining()) return {};
        auto s = decodeSample (static_cast<const char*> (data) + r.getPosition(), size_t (n), name);
        if (! s) return {};
        all.push_back (std::move (s));
        r.skipNextBytes (n);
    }
    for (auto& region : sfz::parse (r.readString().toStdString()).regions)
        if (const int i = utf8 (sfz::samplePath (region)).getIntValue(); i >= 0 && i < count)
            if (auto z = sfz::zone (region, all[size_t (i)], {}); z.sample) x->zones.push_back (std::move (z));
    for (auto& i : juce::StringArray::fromLines (r.readString())) if (i.isNotEmpty() && x->ignored.size() < 1000) x->ignored.push_back (i.toStdString());
    return x;
}
}
