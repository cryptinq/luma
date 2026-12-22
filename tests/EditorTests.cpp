#include "Helpers.h"
#include "plugin/Processor.h"
#include "ui/Editor.h"
using namespace houle;

TEST_CASE ("Editor: opens at its normal size, then remembers the one that was chosen", "[quick]")
{
    Processor p;
    { std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); CHECK (e->getWidth() == Content::width); e->setSize (1500, 950); }
    { std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); CHECK (e->getWidth() == 1500); }
    juce::MemoryBlock state;
    p.getStateInformation (state);
    Processor other;
    other.setStateInformation (state.getData(), int (state.getSize()));
    std::unique_ptr<juce::AudioProcessorEditor> e (other.createEditor());
    CHECK (e->getWidth() == 1500);
}
