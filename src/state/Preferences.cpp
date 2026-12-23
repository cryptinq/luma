#include "state/Preferences.h"

namespace houle::state
{
juce::File preferencesFile()
{
    if (const auto d = juce::SystemStats::getEnvironmentVariable ("HOULE_USER_DIR", {}); d.isNotEmpty()) return juce::File (d).getChildFile ("Preferences.json");
#if JUCE_MAC
    const auto folder = juce::File ("~/Library/Application Support").getChildFile (HOULE_NAME);
#elif JUCE_LINUX || JUCE_BSD
    const auto config = juce::SystemStats::getEnvironmentVariable ("XDG_CONFIG_HOME", {});
    const auto folder = (config.isNotEmpty() ? juce::File (config) : juce::File ("~/.config")).getChildFile (juce::String (HOULE_NAME).toLowerCase());
#else
    const auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile (HOULE_NAME);
#endif
    return folder.getChildFile ("Preferences.json");
}

static juce::CriticalSection guard;
static Preferences known;
static juce::File from;
static juce::Time written;
static juce::int64 bytes = -1;

Preferences preferences()
{
    const auto f = preferencesFile();
    const auto t = f.getLastModificationTime();
    const auto size = f.getSize();
    const juce::ScopedLock l (guard);
    if (f == from && t == written && size == bytes) return known;
    from = f; written = t; bytes = size;
    known = {};
    if (size <= 0 || size > 65536) return known;
    const auto v = juce::JSON::parse (f.loadFileAsString()); // void when damaged: the usual values
    known.width = juce::jlimit (0, 4800, int (v.getProperty ("windowWidth", 0)));
    known.relief = bool (v.getProperty ("tablesIn3D", true));
    known.tips = bool (v.getProperty ("tooltips", true));
    known.wheel = bool (v.getProperty ("wheel", true));
    known.wheelInverted = bool (v.getProperty ("wheelInverted", false));
    known.calm = bool (v.getProperty ("fewerAnimations", false));
    known.content = v.getProperty ("contentFolder", {}).toString();
    if (known.content.isNotEmpty() && ! juce::File::isAbsolutePath (known.content)) known.content = {};
    return known;
}
bool setPreferences (const Preferences& p)
{
    auto* o = new juce::DynamicObject();
    const juce::var v (o);
    o->setProperty ("windowWidth", p.width); o->setProperty ("tablesIn3D", p.relief); o->setProperty ("tooltips", p.tips);
    o->setProperty ("wheel", p.wheel); o->setProperty ("wheelInverted", p.wheelInverted); o->setProperty ("fewerAnimations", p.calm); o->setProperty ("contentFolder", p.content);
    const auto f = preferencesFile();
    const bool ok = f.getParentDirectory().createDirectory().wasOk() && f.replaceWithText (juce::JSON::toString (v) + "\n");
    const juce::ScopedLock l (guard);
    known = p; from = f; written = f.getLastModificationTime(); bytes = f.getSize();
    return ok;
}
}
