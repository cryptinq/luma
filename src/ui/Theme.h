#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace houle::theme
{
const juce::Colour background { 0xff10201b }, panel { 0xff18302a }, well { 0xff0b1713 }, line { 0xff2c4a41 },
                   text { 0xffeef3e6 }, dim { 0xffa9bdb0 }, wave { 0xffcfe8b5 }, action { 0xffff7a3d };

constexpr float faded = 0.78f; // of the text of what is off: still 4.5:1 on every ground

juce::Font label (float height, bool bold = false);
juce::Font value (float height);

struct Look final : juce::LookAndFeel_V4
{
    Look();                              // also for what JUCE draws outside of our components
    ~Look() override { setDefaultLookAndFeel (nullptr); }
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
};
}
