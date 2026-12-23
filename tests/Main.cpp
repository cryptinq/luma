#include "UserFolder.h"
#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    // No test may read or write the folder of the person who runs it.
    const auto home = juce::File::createTempFile ("houle-tests");
    int failed = 0;
    {
        const UserFolder user (home);
        failed = Catch::Session().run (argc, argv);
    }
    home.deleteRecursively();
    return failed;
}
