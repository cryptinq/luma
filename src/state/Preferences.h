#pragma once
#include <juce_core/juce_core.h>

namespace houle::state
{
// What belongs to the person and not to a project: the same for every instance, in every host.
struct Preferences
{
    int width = 0;                       // of a new window, 0: the usual size
    bool relief = true;                  // tables in 3D
    bool tips = true;
    bool wheel = true;                   // the wheel of the mouse turns the controls
    bool wheelInverted = false;
    bool calm = false;                   // fewer animations
    juce::String content;                // folder of the user's sounds, empty: the usual one
    bool operator== (const Preferences&) const = default;
};
juce::File preferencesFile();            // or in $HOULE_USER_DIR
// Read again when another program has written the file. Any thread.
Preferences preferences();
bool setPreferences (const Preferences&);
}
