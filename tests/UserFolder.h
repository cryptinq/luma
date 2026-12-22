#pragma once
#include <juce_core/juce_core.h>

// Houle's folder is this one, for one test: what the user has is neither read nor touched.
struct UserFolder
{
    explicit UserFolder (const juce::File& f) : old (juce::SystemStats::getEnvironmentVariable ("HOULE_USER_DIR", {})) { set (f.getFullPathName()); }
    ~UserFolder() { set (old); }
    static void set (const juce::String& s)
    {
#if JUCE_WINDOWS
        _putenv_s ("HOULE_USER_DIR", s.toRawUTF8());
#else
        if (s.isEmpty()) unsetenv ("HOULE_USER_DIR"); else setenv ("HOULE_USER_DIR", s.toRawUTF8(), 1);
#endif
    }
    juce::String old;
};
