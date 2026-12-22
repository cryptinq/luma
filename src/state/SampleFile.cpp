#include "state/SampleFile.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace houle::state
{
static std::shared_ptr<const Sample> decode (std::unique_ptr<juce::InputStream> in, const juce::String& name, double longest, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (std::move (in)));
    if (! r || r->lengthInSamples <= 0 || ! (r->sampleRate > 0) || r->numChannels == 0) { error = "This file cannot be read as audio."; return {}; }
    if (double (r->lengthInSamples) > longest * r->sampleRate) { error = "This file is too long (" + juce::String (int (longest)) + " s at most)."; return {}; }
    const int n = int (r->lengthInSamples);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    if (! r->read (&b, 0, n, 0, true, true)) { error = "This file is damaged."; return {}; }
    std::vector<float> side[2];
    for (int c = 0; c < 2; ++c)
    {
        const float* x = b.getReadPointer (c); // a mono file fills both sides
        for (int i = 0; i < n; ++i) side[c].push_back (std::isfinite (x[i]) ? float (std::round (juce::jlimit (-1.0, 1.0 - 1.0 / 8388608, double (x[i])) * 8388608) / 8388608) : 0.0f);
    }
    return Sample::create (name.toStdString(), r->sampleRate, std::move (side[0]), std::move (side[1]));
}

std::shared_ptr<const Sample> loadSample (const juce::File& f, juce::String& error, double longest)
{
    auto in = f.createInputStream();
    if (! in) { error = "This file cannot be opened."; return {}; }
    return decode (std::move (in), f.getFileNameWithoutExtension(), longest, error);
}
std::shared_ptr<const Sample> decodeSample (const void* data, size_t size, const juce::String& name)
{
    juce::String error;
    return decode (std::make_unique<juce::MemoryInputStream> (data, size, false), name, 3600, error);
}

bool encodeSample (const Sample& s, juce::MemoryBlock& out)
{
    out.reset();
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (out, false);
    const auto options = juce::AudioFormatWriterOptions().withSampleRate (s.rate()).withNumChannels (2).withBitsPerSample (24);
    auto w = flac.createWriterFor (stream, options);
    if (! w) return false;
    // Whole numbers, so that no conversion rounds on the way.
    std::vector<int> whole[2];
    for (int c = 0; c < 2; ++c) for (int i = 0; i < s.length(); ++i) whole[c].push_back (int (std::lround (s.channel (c)[i] * 8388608.0f)) * 256);
    const int* sides[2] { whole[0].data(), whole[1].data() };
    return w->write (sides, s.length());
}
}
