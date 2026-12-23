#include "AudioThread.h"
#include "UserFolder.h"
#include <catch2/catch_session.hpp>
#include <cstdio>
#include <juce_events/juce_events.h>
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    // No test may read or write the folder of the person who runs it.
    const auto home = juce::File::createTempFile ("luma-tests");
    int failed = 0;
    {
        const UserFolder user (home);
        failed = Catch::Session().run (argc, argv);
    }
    home.deleteRecursively();
    // Whichever test met it first: the others cannot see it any more.
    if (const int late = AudioThreadScope::madeLate(); late > 0)
    {
        std::printf ("FAILED: %d static(s) made on first use by the audio thread\n", late);
        if (failed == 0) failed = 1;
    }
    return failed;
}
