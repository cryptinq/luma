#include "state/SampleFile.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace houle::state
{
static std::shared_ptr<const Sample> decode (std::unique_ptr<juce::InputStream> in, const juce::String& name, double longest, juce::int64 most, double rate, juce::String& error, sfz::Loop* said = nullptr)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (std::move (in)));
    if (! r || r->lengthInSamples <= 0 || ! (r->sampleRate >= 100 && r->sampleRate <= 1e6) || r->numChannels == 0) { error = "This file cannot be read as audio."; return {}; }
    if (r->lengthInSamples > most || double (r->lengthInSamples) > longest * r->sampleRate) { error = "This file is too long (" + juce::String (int (std::min (longest, double (most) / r->sampleRate))) + " s at most at this rate)."; return {}; }
    const int n = int (r->lengthInSamples);
    if (const auto& m = r->metadataValues; said)
    {
        if (m.getValue ("NumSampleLoops", "0").getIntValue() > 0) { said->start = m.getValue ("Loop0Start", "-1").getDoubleValue(); said->end = m.getValue ("Loop0End", "-1").getDoubleValue(); }
        if (const int key = m.getValue ("MidiUnityNote", "-1").getIntValue(); key > 0 && key < 128) { said->root = key; said->tune = -100.0 * double (m.getValue ("MidiPitchFraction", "0").getLargeIntValue()) / 4294967296.0; }
    }
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    if (! r->read (&b, 0, n, 0, true, true)) { error = "This file is damaged."; return {}; }
    std::vector<float> side[2];
    for (int c = 0; c < 2; ++c)
    {
        const float* x = b.getReadPointer (c); // a mono file fills both sides
        for (int i = 0; i < n; ++i) side[c].push_back (std::isfinite (x[i]) ? float (std::round (juce::jlimit (-1.0, 1.0 - 1.0 / 8388608, double (x[i])) * 8388608) / 8388608) : 0.0f);
    }
    return Sample::create (name.toStdString(), rate > 0 ? rate : r->sampleRate, std::move (side[0]), std::move (side[1]));
}

std::shared_ptr<const Sample> loadSample (const juce::File& f, juce::String& error, double longest, sfz::Loop* said)
{
    auto in = f.createInputStream();
    if (! in) { error = "This file cannot be opened."; return {}; }
    return decode (std::move (in), f.getFileNameWithoutExtension(), longest, mostSamples, 0, error, said);
}
std::shared_ptr<const Sample> decodeSample (const void* data, size_t size, const juce::String& name)
{
    if (size < 8) return {};
    juce::MemoryInputStream head (data, 8, false);
    const double rate = head.readDouble();
    if (! (rate >= 100 && rate <= 1e6)) return {};
    // The length written in a damaged file may be anything. Even silence takes a byte for a thousand samples.
    juce::String error;
    return decode (std::make_unique<juce::MemoryInputStream> (static_cast<const char*> (data) + 8, size - 8, false), name, 1e9, std::min (mostSamples, juce::int64 (size) * 1000), rate, error);
}

bool encodeSample (const Sample& s, juce::MemoryBlock& out)
{
    out.reset();
    juce::FlacAudioFormat flac;
    auto memory = std::make_unique<juce::MemoryOutputStream> (out, false);
    memory->writeDouble (s.rate());
    std::unique_ptr<juce::OutputStream> stream = std::move (memory);
    const auto options = juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24);
    auto w = flac.createWriterFor (stream, options);
    if (! w) return false;
    // Whole numbers, so that no conversion rounds on the way.
    std::vector<int> whole[2];
    for (int c = 0; c < 2; ++c) for (int i = 0; i < s.length(); ++i) whole[c].push_back (std::min (8388607, int (std::lround (s.channel (c)[i] * 8388608.0f))) * 256);
    const int* sides[2] { whole[0].data(), whole[1].data() };
    return w->write (sides, s.length());
}

juce::Result writeWav (const juce::File& f, const std::vector<float>& l, const std::vector<float>& r, double rate)
{
    const auto no = juce::Result::fail ("\"" + f.getFullPathName() + "\" cannot be written");
    if (! f.getParentDirectory().createDirectory() || ! f.deleteFile()) return no;
    std::unique_ptr<juce::OutputStream> stream (f.createOutputStream());
    if (! stream) return no;
    juce::WavAudioFormat wav;
    const auto options = juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    auto w = wav.createWriterFor (stream, options);
    const float* both[] = { l.data(), r.data() };
    return w && w->writeFromFloatArrays (both, 2, int (std::min (l.size(), r.size()))) ? juce::Result::ok() : no;
}
}
