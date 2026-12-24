#include "AudioThread.h"
#include "UserFolder.h"
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <cstdio>
#include <juce_events/juce_events.h>

// Whatever a test plays, even when it looks at something else: says which one.
struct WatchedPlay : Catch::EventListenerBase
{
    using EventListenerBase::EventListenerBase;
    int before = 0;
    void testCaseStarting (const Catch::TestCaseInfo&) override { before = AudioThreadScope::violations(); }
    void testCaseEnded (const Catch::TestCaseStats& s) override
    {
        if (const int n = AudioThreadScope::violations() - before; n > 0) std::printf ("FAILED: %d allocation(s), release(s) or lock(s) on the audio thread in \"%s\"\n", n, s.testInfo->name.c_str());
    }
};
CATCH_REGISTER_LISTENER (WatchedPlay)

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
    if (AudioThreadScope::violations() > 0 && failed == 0) failed = 1;
    return failed;
}
