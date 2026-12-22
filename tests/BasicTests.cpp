#include "Helpers.h"
#include "plugin/Processor.h"
using namespace houle;

TEST_CASE ("Parameters: identifiers are unique and text goes both ways", "[quick]")
{
    std::vector<std::string> ids;
    for (auto& p : registry())
    {
        ids.push_back (p.id);
        CAPTURE (p.id);
        CHECK (p.max > p.min);
        CHECK ((p.def >= p.min && p.def <= p.max));
        CHECK (std::fabs (p.toReal (p.defaultNorm()) - p.def) <= 1e-3f * std::max (1.0f, std::fabs (p.def)));
        for (float n : { 0.0f, 0.3f, 0.7f, 1.0f })
        {
            float back = -1;
            REQUIRE (p.parse (p.text (n), back));
            CHECK (p.text (back) == p.text (n));
        }
    }
    std::sort (ids.begin(), ids.end());
    CHECK (std::adjacent_find (ids.begin(), ids.end()) == ids.end());
}

TEST_CASE ("State: a damaged file is refused and changes nothing", "[quick]")
{
    Processor p;
    p.parameter (P::MasterVolume).setValueNotifyingHost (0.33f);
    juce::MemoryBlock good;
    p.getStateInformation (good);
    p.parameter (P::MasterVolume).setValueNotifyingHost (0.5f);
    for (size_t n = 0; n < good.getSize(); n += 7) p.setStateInformation (good.getData(), int (n));
    p.setStateInformation ("garbage", 7);
    CHECK (p.parameter (P::MasterVolume).getValue() == 0.5f);
    p.setStateInformation (good.getData(), int (good.getSize()));
    CHECK (p.parameter (P::MasterVolume).getValue() == 0.33f);
}

TEST_CASE ("Engine: a note is in tune and ends in silence", "[quick]")
{
    Engine e;
    const auto out = render (e, 48000, 3, 128, { { 0, 2, 69 } });
    const auto m = analysis::spectrum (out.l.data() + 9600, 65536);
    CHECK (std::fabs (1200 * std::log2 (analysis::peakFrequency (m, 48000) / 440)) < 0.5);
    CHECK (analysis::level (out.l.data() + 48000 * 5 / 2, 24000).peak == 0);
}
