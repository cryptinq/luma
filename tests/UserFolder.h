#pragma once
#include <juce_core/juce_core.h>

// Luma's folder is this one, for one test: what the user has is neither read nor touched.
struct UserFolder
{
    explicit UserFolder (const juce::File& f) : old (juce::SystemStats::getEnvironmentVariable ("LUMA_USER_DIR", {})) { set (f.getFullPathName()); }
    ~UserFolder() { set (old); }
    static void set (const juce::String& s)
    {
#if JUCE_WINDOWS
        _putenv_s ("LUMA_USER_DIR", s.toRawUTF8());
#else
        if (s.isEmpty()) unsetenv ("LUMA_USER_DIR"); else setenv ("LUMA_USER_DIR", s.toRawUTF8(), 1);
#endif
    }
    juce::String old;
};
