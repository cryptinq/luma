#pragma once
#include <juce_core/juce_core.h>
#include <vector>

// "--name value" and "--name=value".
struct Args
{
    std::vector<std::pair<juce::String, juce::String>> list;
    Args (int argc, char** argv)
    {
        for (int i = 1; i < argc; ++i)
        {
            const auto a = juce::String::fromUTF8 (argv[i]);
            if (! a.startsWith ("--")) { list.push_back ({ {}, a }); continue; }
            const auto next = i + 1 < argc ? juce::String::fromUTF8 (argv[i + 1]) : juce::String ("--");
            // The first = splits only when what precedes it is the option itself.
            if (a.contains ("=")) list.push_back ({ a.upToFirstOccurrenceOf ("=", false, false), a.fromFirstOccurrenceOf ("=", false, false) });
            else if (next.startsWith ("--")) list.push_back ({ a, {} });
            else { list.push_back ({ a, next }); ++i; }
        }
    }
    bool has (const char* n) const { for (auto& a : list) if (a.first == n) return true; return false; }
    juce::String get (const char* n, juce::String d = {}) const { for (auto& a : list) if (a.first == n) return a.second; return d; }
    double num (const char* n, double d) const { return has (n) ? get (n).getDoubleValue() : d; }
    juce::File file (const char* n) const { return juce::File::getCurrentWorkingDirectory().getChildFile (get (n)); }
};
