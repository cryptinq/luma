#include "Helpers.h"
#include "Sounds.h"
#include "plugin/Processor.h"
#include "state/Factory.h"
#include <juce_audio_formats/juce_audio_formats.h>
using namespace luma;

// Short renders kept in the repository: a change of the sound that nobody asked for does not go unseen.
// tests/references/*.flac: both sides in one, at a quarter of the level. Those named 0.5 were made by version 0.5.
// After a change of the sound that is wanted: LUMA_WRITE_REFERENCES=1 luma-tests "reference_renders".
namespace
{
struct Song final : juce::AudioPlayHead
{
    juce::int64 sample = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; const double t = double (sample) / 48000;
        p.setIsPlaying (true); p.setBpm (120.0); p.setTimeInSamples (sample); p.setTimeInSeconds (t); p.setPpqPosition (t * 2); p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return p;
    }
};

std::vector<float> play (Processor& p, const std::vector<int>& keys)
{
    constexpr int block = 128, total = 72000;
    Song song; p.setPlayHead (&song); p.setNonRealtime (true); p.setRateAndBufferSizeDetails (48000, block); p.prepareToPlay (48000, block);
    std::vector<float> out;
    juce::AudioBuffer<float> b (2, block);
    for (int at = 0; at < total; at += block)
    {
        const int n = std::min (block, total - at); song.sample = at;
        juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), 2, n); view.clear(); juce::MidiBuffer m;
        for (int k : keys) { if (at == 0) m.addEvent (juce::MidiMessage::noteOn (1, k, uint8_t (100)), 0); if (at <= 48000 && 48000 < at + n) m.addEvent (juce::MidiMessage::noteOff (1, k), 48000 - at); }
        { const AudioThreadScope watch; p.processBlock (view, m); }
        for (int i = 0; i < n; ++i) out.push_back (0.25f * view.getSample (0, i) + 0.175f * view.getSample (1, i));
    }
    p.setPlayHead (nullptr);
    return out;
}

juce::File folder (const char* name) { return juce::File (juce::String::fromUTF8 (LUMA_SOURCE_DIR)).getChildFile ("tests").getChildFile (name); }

// RMS of the difference, against that of the reference.
double gap (const juce::File& f, const std::vector<float>& x)
{
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatReader> r (flac.createReaderFor (f.createInputStream().release(), true));
    if (! r || r->lengthInSamples != juce::int64 (x.size())) return 0;
    juce::AudioBuffer<float> b (1, int (x.size())); r->read (&b, 0, int (x.size()), 0, true, false);
    double d = 0, s = 0;
    for (size_t i = 0; i < x.size(); ++i) { const double y = double (b.getSample (0, int (i))); d += (double (x[i]) - y) * (double (x[i]) - y); s += y * y; }
    return s > 1e-6 ? 10 * std::log10 (d / s + 1e-30) : 0;
}
void keep (const juce::File& f, const std::vector<float>& x)
{
    REQUIRE (f.getParentDirectory().createDirectory()); f.deleteFile();
    std::unique_ptr<juce::OutputStream> o (f.createOutputStream()); juce::FlacAudioFormat flac;
    auto w = flac.createWriterFor (o, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (24)); REQUIRE (w != nullptr);
    const float* one[] = { x.data() }; REQUIRE (w->writeFromFloatArrays (one, 1, int (x.size())));
}
}

TEST_CASE ("reference_renders", "[quick]")
{
    const bool write = std::getenv ("LUMA_WRITE_REFERENCES") != nullptr;
    double worst = -300;
    const auto look = [&] (const juce::String& name, Processor& p, const std::vector<int>& keys)
    {
        const auto x = play (p, keys); const auto f = folder ("references").getChildFile (name + ".flac");
        if (write) keep (f, x);
        const double d = gap (f, x); CAPTURE (name, d); CHECK (d <= -80); worst = std::max (worst, d);
    };
    for (const char* s : { "init", "gate", "arp", "clip", "samples" }) { Processor p; REQUIRE (makeSound (p, s)); look (s, p, { 57 }); }
    // One of each kind of synthesis and of each family of filters.
    for (const char* s : { "Acid Tide", "Slate Roof", "Hydrophone", "Ghost Fleet", "Sixteen Lamps", "One Finger Band", "Velvet Hammer", "Pixel Gull" })
    {
        size_t i = 0; while (i < factory::presets().size() && factory::presets()[i].name != s) ++i;
        CAPTURE (s); REQUIRE (i < factory::presets().size());
        Processor p; p.setSound (factory::preset (i)); look (juce::String (s).toLowerCase().replaceCharacter (' ', '-'), p, { 45, 52, 60 });
        if (juce::String (s) == "Acid Tide") // and a filter that moves by 1 % is seen
        {
            auto& c = p.parameter (P::filter (0, P::FltCutoff)); c.setValueNotifyingHost (c.info().toNorm (c.info().toReal (c.getValue()) * 1.01f));
            CHECK (gap (folder ("references").getChildFile ("acid-tide.flac"), play (p, { 45, 52, 60 })) > -80);
        }
    }
    measure ("reference_renders", worst, "<=", -80, "dB");
}

TEST_CASE ("old_projects", "[quick]")
{
    double worst = -300; int files = 0;
    for (const auto& f : folder ("fixtures/0.5").findChildFiles (juce::File::findFiles, false, "*.luma"))
    {
        ++files; CAPTURE (f.getFileName().toStdString());
        juce::MemoryBlock data; REQUIRE (f.loadFileAsData (data));
        Processor p; p.setStateInformation (data.getData(), int (data.getSize()));
        // What the file says, setting by setting.
        const char* raw = static_cast<const char*> (data.getData()); const char* from = nullptr; int size = 0;
        for (size_t at = 8; at + 8 <= data.getSize();) { const int n = int (juce::ByteOrder::littleEndianInt (raw + at + 4)); if (std::memcmp (raw + at, "JSON", 4) == 0) { from = raw + at + 8; size = n; } at += 8 + size_t (n); }
        REQUIRE (from != nullptr);
        const auto json = juce::JSON::parse (juce::String::fromUTF8 (from, size)); const auto* params = json["params"].getDynamicObject(); REQUIRE (params != nullptr);
        int read = 0;
        for (auto& [id, v] : params->getProperties())
        {
            const int i = findParam (id.toString().toStdString()); CAPTURE (id.toString().toStdString()); CHECK (i >= 0); if (i < 0) continue;
            const float now = p.parameter (i).getValue(); ++read;
            if (v.isArray()) CHECK (now == float (double (v[0]))); // the exact value, then as a number
            else { float n = -1; CHECK ((v.isString() ? p.engine.info (i).parse (v.toString().toStdString(), n) : (n = p.engine.info (i).toNorm (float (double (v))), true))); CHECK (std::fabs (n - now) < 1e-6f); }
        }
        CHECK (read > 400);
        const auto sound = folder ("references").getChildFile ("0.5-" + f.getFileNameWithoutExtension() + ".flac");
        if (! sound.existsAsFile()) { CHECK (f.getFileNameWithoutExtension() == "night-watch"); continue; } // docs/DECISIONS.md
        const double d = gap (sound, play (p, { 57 })); CAPTURE (d); CHECK (d <= -80); worst = std::max (worst, d);
    }
    CHECK (files == 7);
    measure ("old_projects", worst, "<=", -80, "dB");
}
