#include "state/Library.h"
#include "core/Stop.h"
#include "plugin/Processor.h"
#include "state/Factory.h"
#include "state/State.h"

namespace houle::state
{
static juce::String text (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
static void finish (Entry& e, const juce::StringArray& liked)
{
    e.favourite = liked.contains (e.id);
    juce::StringArray all { e.name, e.folder, text (e.about.category), text (e.about.author), text (e.about.notes) };
    for (auto& t : e.about.tags) all.add (text (t));
    e.searched = all.joinIntoString ("\n").toLowerCase();
}

std::vector<Entry> scan()
{
    std::vector<Entry> v;
    const auto liked = favourites();
    for (size_t i = 0; i < factory::presets().size(); ++i)
    {
        const auto& p = factory::presets()[i];
        Entry e;
        e.factory = int (i); e.name = text (p.name); e.id = "factory/" + e.name; e.folder = HOULE_NAME;
        e.about.category = p.category; e.about.notes = p.note; e.about.tags = p.tags; e.about.author = HOULE_NAME;
        finish (e, liked);
        v.push_back (std::move (e));
    }
    const auto root = presetFolder();
    auto files = root.findChildFiles (juce::File::findFiles, true, "*." HOULE_PRESET_EXTENSION);
    files.sort();
    for (auto& f : files)
    {
        if (stopAsked()) break;
        Entry e;
        PresetHead h;
        if (! readHead (f, h)) h.name = f.getFileNameWithoutExtension(); // still listed: loading it says what is wrong
        e.file = f; e.name = f.getFileNameWithoutExtension(); e.about = h.about;
        e.id = f.getRelativePathFrom (root).replaceCharacter ('\\', '/');
        e.folder = e.id.contains ("/") ? e.id.upToLastOccurrenceOf ("/", false, false) : juce::String();
        finish (e, liked);
        v.push_back (std::move (e));
    }
    return v;
}
juce::Result load (const Entry& e, Sound& s, juce::StringArray& missing)
{
    missing.clear();
    if (e.factory < 0)
    {
        Sound x;
        if (const auto r = loadPreset (e.file, x, missing); r.failed()) return r;
        if (x.patch.about.category == moduleMark) return isModule (e.name);
        s = std::move (x);
        return juce::Result::ok();
    }
    s = factory::preset (size_t (e.factory));
    return juce::Result::ok();
}

bool matches (const Entry& e, const juce::String& search)
{
    for (auto& w : juce::StringArray::fromTokens (search, " ", "\""))
    {
        const auto word = w.removeCharacters ("\"").trim();
        if (word.isEmpty()) continue;
        const auto asks = [&] (const char* what) { return word.startsWith (what) && word.length() > int (std::strlen (what)); };
        const auto rest = word.fromFirstOccurrenceOf (":", false, false);
        if (asks ("tag:")) { if (std::none_of (e.about.tags.begin(), e.about.tags.end(), [&] (auto& t) { return text (t).toLowerCase().contains (rest); })) return false; }
        else if (asks ("author:")) { if (! text (e.about.author).toLowerCase().contains (rest)) return false; }
        else if (asks ("in:")) { if (! (text (e.about.category) + "\n" + e.folder).toLowerCase().contains (rest)) return false; }
        else if (! e.searched.contains (word)) return false;
    }
    return true;
}

static juce::File favouritesFile() { return userFolder().getChildFile ("Favourites.txt"); }
juce::StringArray favourites() { auto l = juce::StringArray::fromLines (favouritesFile().loadFileAsString()); l.trim(); l.removeEmptyStrings(); return l; }
bool setFavourite (const juce::String& id, bool on)
{
    auto l = favourites(); // read again: another instance may have changed it
    if (on) l.addIfNotAlreadyThere (id); else l.removeString (id);
    return userFolder().createDirectory().wasOk() && favouritesFile().replaceWithText (l.joinIntoString ("\n") + "\n");
}

// --- Packs
static const char* const contents = "wav;aif;aiff;flac;ogg;mp3;png;sfz";
// Where a file of a pack goes; nothing when it has no place in Houle's folder.
static juce::File placeOf (const juce::String& entry, const juce::String& pack)
{
    auto parts = juce::StringArray::fromTokens (entry.replaceCharacter ('\\', '/'), "/", "");
    parts.removeEmptyStrings();
    if (parts.isEmpty() || entry.startsWithChar ('/') || entry.containsChar (':')) return {};
    for (auto& p : parts) if (p == ".." || p == "." || p.startsWithChar ('.') || p == "__MACOSX") return {};
    for (auto& p : parts) p = juce::File::createLegalFileName (p).trimCharactersAtEnd (". ");
    if (parts.size() > 2 && parts[0].equalsIgnoreCase (HOULE_NAME)) parts.remove (0); // our whole folder, zipped by hand
    const juce::String name = parts[parts.size() - 1];
    const bool preset = name.endsWithIgnoreCase ("." HOULE_PRESET_EXTENSION);
    if (! preset && ! juce::File::createFileWithoutCheckingPath ("/" + name).hasFileExtension (contents)) return {};
    // One of ours says where things go. In any other, presets and sounds go under the name of the pack.
    const bool ours = parts.size() > 1 && (preset ? parts[0] == "Presets" || parts[0] == "Modules" : parts[0] == "Wavetables" || parts[0] == "Noises" || parts[0] == "Impulses" || parts[0] == "Samples" || parts[0] == "Multisamples");
    if (! ours) { parts.insert (0, pack); parts.insert (0, preset ? "Presets" : "Wavetables"); }
    auto f = userFolder();
    for (auto& p : parts) f = f.getChildFile (p);
    return f.isAChildOf (userFolder()) ? f : juce::File();
}
// False when it is damaged, when the disk is full, or when nobody waits any more.
static bool copy (juce::InputStream& in, juce::OutputStream& out, juce::int64 size)
{
    constexpr juce::int64 grain = 1 << 20;
    for (; size > 0 && ! stopAsked(); size -= grain) if (const auto n = std::min (size, grain); out.writeFromInputStream (in, n) != n) return false;
    return ! stopAsked();
}
Imported importPack (const juce::File& file)
{
    Imported r;
    juce::ZipFile zip (file);
    if (zip.getNumEntries() == 0) { r.error = file.existsAsFile() ? file.getFileName() + " is damaged, or is not a zip file." : file.getFileName() + " cannot be opened."; return r; }
    if (zip.getNumEntries() > 20000) { r.error = file.getFileName() + " holds too many files."; return r; }
    juce::int64 total = 0;
    int useful = 0;
    const auto pack = juce::File::createLegalFileName (file.getFileNameWithoutExtension());
    for (int i = 0; i < zip.getNumEntries(); ++i) if (const auto* e = zip.getEntry (i); placeOf (e->filename, pack) != juce::File()) { total += std::max<juce::int64> (0, e->uncompressedSize); ++useful; }
    if (useful == 0) { r.error = file.getFileName() + " holds no preset of " HOULE_NAME "."; return r; }
    constexpr juce::int64 most = juce::int64 (4) << 30;
    if (total > most) { r.error = file.getFileName() + " is too large (4 GB at most)."; return r; }
    for (int i = 0; i < zip.getNumEntries() && ! stopAsked(); ++i)
    {
        const auto* e = zip.getEntry (i);
        const auto to = placeOf (e->filename, pack);
        if (to == juce::File() || e->isSymbolicLink) continue;
        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        juce::TemporaryFile temp (to);
        if (! in || ! to.getParentDirectory().createDirectory()) { r.error = "The files could not be written to " + to.getParentDirectory().getFullPathName() + "."; return r; }
        {
            juce::FileOutputStream out (temp.getFile());
            // The size announced is the most that is read: a bomb stops there.
            if (! out.openedOk() || ! copy (*in, out, e->uncompressedSize) || (out.flush(), out.getStatus().failed())) { r.error = juce::String (e->filename) + " is damaged, or the disk is full. " + juce::String (r.added) + " files were imported before it."; return r; }
        }
        if (to.exists()) { r.kept += ! to.hasIdenticalContentTo (temp.getFile()); continue; }
        if (temp.overwriteTargetFileWithTemporary()) ++r.added;
        else { r.error = to.getFullPathName() + " could not be written."; return r; }
    }
    return r;
}

juce::Result exportPack (const juce::File& file, const std::vector<Entry>& entries, const juce::String& name)
{
    juce::ZipFile::Builder zip;
    juce::StringArray names;
    for (auto& e : entries)
    {
        if (e.factory >= 0) continue; // everybody has them
        if (stopAsked()) return juce::Result::fail ({});
        Sound s;
        juce::StringArray missing;
        if (const auto r = load (e, s, missing); r.failed()) return r;
        if (! missing.isEmpty()) return juce::Result::fail ("\"" + e.name + "\" needs " + missing.joinIntoString (", ") + ", which cannot be found.");
        // Whatever it names goes inside it: a pack is complete on any computer.
        juce::MemoryBlock b;
        Extras x; x.complete = true;
        write (s, x, b);
        if (b.getSize() > size_t (1) << 30) return juce::Result::fail ("\"" + e.name + "\" would take more than 1 GB with its recordings inside: it cannot go into a pack.");
        const auto path = "Presets/" + juce::File::createLegalFileName (name) + "/" + (e.id.contains ("/") && e.folder != name ? e.id.fromFirstOccurrenceOf ("/", false, false) : e.file.getFileName());
        auto unique = path;
        for (int k = 2; names.contains (unique, true); ++k) unique = path.dropLastCharacters (int (std::strlen ("." HOULE_PRESET_EXTENSION))) + " " + juce::String (k) + "." HOULE_PRESET_EXTENSION;
        names.add (unique);
        zip.addEntry (new juce::MemoryInputStream (b, true), 6, unique, juce::Time::getCurrentTime());
    }
    if (names.isEmpty()) return juce::Result::fail ("There is no preset of yours to export here.");
    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk() || ! zip.writeToStream (out, nullptr) || (out.flush(), out.getStatus().failed())) return juce::Result::fail (file.getFullPathName() + " could not be written.");
    }
    return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail (file.getFullPathName() + " could not be written.");
}
}
