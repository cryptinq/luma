#include "state/TableFile.h"
#include "core/Stop.h"
#include "plugin/Processor.h"
#include "state/State.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_graphics/juce_graphics.h>

namespace houle::state
{
const char* const soundFiles = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
const char* const tableFiles = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.png";
bool isTableFile (const juce::String& path) { return juce::File (path).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;png"); }
juce::File tableFolder() { return userFolder().getChildFile ("Wavetables"); }

namespace
{
struct Audio { std::vector<float> x; double rate = 44100; int size = 0, length = 0; juce::String error; }; // size: of the "clm " block

// Of the "clm " block: near the start, or after the samples. Chunks are followed without reading them.
int sizeInWav (juce::InputStream& in)
{
    std::vector<unsigned char> head (12);
    if (in.read (head.data(), 12) != 12) return 0;
    while (! in.isExhausted())
    {
        unsigned char h[8];
        if (in.read (h, 8) != 8) return 0;
        const auto n = juce::int64 (juce::ByteOrder::littleEndianInt (h + 4));
        if (std::memcmp (h, "clm ", 4) == 0)
        {
            head.insert (head.end(), h, h + 8);
            head.resize (20 + size_t (std::min<juce::int64> (n, 256)));
            head.resize (20 + size_t (std::max (0, in.read (head.data() + 20, int (head.size() - 20)))));
            return table::frameSizeIn (head.data(), head.size());
        }
        if (! in.setPosition (in.getPosition() + n + n % 2)) return 0;
    }
    return 0;
}
Audio readAudio (const juce::File& f, bool decode = true)
{
    Audio a;
    auto in = f.createInputStream();
    if (! in) { a.error = "This file cannot be opened."; return a; }
    if (f.hasFileExtension ("wav"))
    {
        a.size = sizeInWav (*in);
        in->setPosition (0);
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (std::move (in)));
    if (! r || r->lengthInSamples <= 0 || ! (r->sampleRate >= 100 && r->sampleRate <= 1e6) || r->numChannels == 0) { a.error = "This file cannot be read as audio."; return a; }
    const auto longest = juce::int64 (r->sampleRate * 120);
    if (r->lengthInSamples > longest) { a.error = "This file is too long (2 minutes at most)."; return a; }
    const int n = a.length = int (r->lengthInSamples);
    a.rate = r->sampleRate;
    if (! decode) return a;
    juce::AudioBuffer<float> b (1, n);
    if (! r->read (&b, 0, n, 0, true, false)) { a.error = "This file is damaged."; return a; } // the left side
    a.x.assign (b.getReadPointer (0), b.getReadPointer (0) + n);
    // Some programs write numbers up to 32768: a table is not 90 dB louder for that.
    float peak = 0;
    for (auto& v : a.x) { if (! std::isfinite (v)) v = 0; peak = std::max (peak, std::fabs (v)); }
    if (peak > kLoudest) for (auto& v : a.x) v /= peak;
    return a;
}
LoadedTable made (const juce::File& f, const table::Imported& i)
{
    if (! i.error.empty()) return { {}, juce::String (i.error) + ".", i.period };
    return { Wavetable::create (f.getFileNameWithoutExtension().toStdString(), i.frames), {}, i.period };
}
LoadedTable readPicture (const juce::File& f)
{
    int w = 0, h = 0;
    juce::String error;
    const auto light = readLight (f, kFrameSize, kMaxFrames, w, h, error);
    if (light.empty()) return { {}, error, 0 };
    return { Wavetable::create (f.getFileNameWithoutExtension().toStdString(), table::fromPicture (light, w, h)), {}, 0 };
}
int plainSize (const Audio& a) { return a.size > 0 ? a.size : a.length % kFrameSize == 0 && a.length <= kFrameSize * kMaxFrames ? kFrameSize : 0; }
}

std::vector<float> readLight (const juce::File& f, int widest, int highest, int& w, int& h, juce::String& error)
{
    // A small file can announce a huge picture: its size is read first.
    juce::FileInputStream head (f);
    unsigned char start[24];
    error = "This picture cannot be read.";
    if (! head.openedOk() || head.read (start, 24) != 24 || std::memcmp (start, "\x89PNG", 4) != 0) return {};
    if (juce::int64 (juce::ByteOrder::bigEndianInt (start + 16)) * juce::int64 (juce::ByteOrder::bigEndianInt (start + 20)) > 50000000) { error = "This picture is too large (50 million pixels at most)."; return {}; }
    const auto p = juce::ImageFileFormat::loadFrom (f);
    if (! p.isValid()) return {};
    error = {};
    // Large ones are read at the places that count.
    w = std::min (p.getWidth(), widest); h = std::min (p.getHeight(), highest);
    std::vector<float> light;
    const juce::Image::BitmapData d (p, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto c = d.getPixelColour (int (juce::int64 (x) * p.getWidth() / w), h > 1 ? int (juce::int64 (y) * (p.getHeight() - 1) / (h - 1)) : 0);
            light.push_back ((0.2126f * c.getFloatRed() + 0.7152f * c.getFloatGreen() + 0.0722f * c.getFloatBlue()) * c.getFloatAlpha());
        }
    return light;
}

int plainImages (const juce::File& f)
{
    if (f.hasFileExtension ("png")) return kMaxFrames;
    const auto a = readAudio (f, false);
    const int size = a.error.isEmpty() ? plainSize (a) : 0;
    return size > 0 ? std::max (1, a.length / size) : 0;
}
juce::File withWav (const juce::File& f) { return f.hasFileExtension ("wav") ? f : f.getSiblingFile (f.getFileName() + ".wav"); }
LoadedTable loadTable (const juce::File& f)
{
    if (f.hasFileExtension ("png")) return readPicture (f);
    const auto a = readAudio (f);
    if (a.error.isNotEmpty()) return { {}, a.error, 0 };
    if (const int size = plainSize (a)) return made (f, table::fromAudio (a.x, a.rate, table::Import::Fixed, size));
    return made (f, table::fromAudio (a.x, a.rate, table::Import::Average));
}
LoadedTable importTable (const juce::File& f, table::Import how, const juce::String& size)
{
    if (f.hasFileExtension ("png")) return readPicture (f);
    const auto a = readAudio (f);
    if (a.error.isNotEmpty()) return { {}, a.error, 0 };
    return made (f, table::fromAudio (a.x, a.rate, how, size.isEmpty() ? double (kFrameSize) : table::sizeFromText (size.toStdString(), a.rate)));
}
LoadedTable importCycles (const juce::Array<juce::File>& files)
{
    std::vector<std::vector<float>> all;
    for (auto& f : files)
    {
        if (f.hasFileExtension ("png")) return { {}, "Pictures are imported one at a time.", 0 };
        auto a = readAudio (f);
        if (a.error.isNotEmpty()) return { {}, f.getFileName() + ": " + a.error, 0 };
        all.push_back (std::move (a.x));
        if (stopAsked()) return { {}, "Stopped.", 0 };
    }
    return made (files.isEmpty() ? juce::File() : files[0], table::fromCycles (all));
}
bool saveTable (const juce::File& f, const table::Frames& frames)
{
    // Through a temporary file: a full disk does not destroy what was there.
    const auto w = table::toWav (frames);
    return f.getParentDirectory().createDirectory().wasOk() && f.replaceWithData (w.data(), w.size());
}

std::shared_ptr<const Wavetable> capture (const Sound& sound, int osc)
{
    // At this rate a turn of note 24 is 2048 samples long.
    constexpr int note = 24, block = 512;
    const double rate = kFrameSize * 440 * std::exp2 ((note - 69) / 12.0);
    const auto engine = std::make_unique<Engine>(); // too large for the stack of a thread
    auto& e = *engine;
    Patch patch = sound.patch;
    auto values = sound.values;
    const auto& all = registry();
    const auto put = [&] (int p, float real) { values[size_t (p)] = all[size_t (p)].toNorm (real); };
    const auto usual = [&] (int p) { values[size_t (p)] = all[size_t (p)].defaultNorm(); };
    put (P::MainTuning, 0);
    if (osc >= 0)
    {
        // Alone, straight to the output, without modulation. The others only speak to its warps.
        patch.routes = {}; patch.fx = {};
        for (int k = 0; k < P::numEnvs * P::EnvParams; ++k) usual (P::env (0, 0) + k);
        put (P::env (0, P::EnvAttack), 0); put (P::env (0, P::EnvSustain), 1);
        for (int o = 0; o < P::numOscs; ++o) if (o != osc) put (P::osc (o, P::OscLevel), 0);
        for (int p : { P::OscOctave, P::OscSemi, P::OscFine, P::OscCoarse, P::OscTuning, P::OscPhase, P::OscPhaseMemory, P::OscUnison, P::OscPosSpread, P::OscPan, P::OscKeyTrack }) usual (P::osc (osc, p));
        for (int p : { P::noise (P::NoiseLevel), P::sub (P::SubLevel) }) put (p, 0);
        for (int f = 0; f < 2; ++f) put (P::filter (f, P::FltOn), 0);
        for (int k = P::VarySteps; k < P::fxBase; ++k) usual (k); // a voice of its own would be out of tune
        put (P::osc (osc, P::OscOn), 1); put (P::osc (osc, P::OscLevel), 0.7f); put (P::osc (osc, P::OscPhaseRandom), 0);
        for (int p : { int (P::MasterVolume), int (P::Amp) }) usual (p);
    }
    e.setPatch (patch);
    for (int i = 0; i < P::Count; ++i) e.setParam (i, values[size_t (i)]);
    e.complete();
    e.prepare (rate);

    std::vector<float> l (static_cast<size_t> (kFrameSize)), r = l;
    const auto turn = [&] (bool first)
    {
        const MidiEvent on { 0, 0x90, note, 100 };
        for (int i = 0; i < kFrameSize; i += block) e.process (l.data() + i, r.data() + i, block, &on, first && i == 0 ? 1 : 0, {});
    };
    table::Frames out;
    std::vector<float> line; // everything heard, to cut again where turns begin
    const auto keep = [&] { for (int i = 0; i < kFrameSize; ++i) line.push_back (0.5f * (l[size_t (i)] + r[size_t (i)])); };
    if (osc < 0)
    {
        for (int k = 0; k < kMaxFrames && ! stopAsked(); ++k) { turn (k == 0); keep(); }
        line.resize (size_t (kMaxFrames) * kFrameSize);
        out.assign (line.begin(), line.begin() + kMaxFrames * kFrameSize);
    }
    else
    {
        const auto& t = sound.patch.tables[size_t (osc)];
        const int n = t ? t->frames() : 1, at = P::osc (osc, P::OscPosition);
        for (int k = 0; k < n && ! stopAsked(); ++k)
        {
            // Two turns for the position to settle, then the one that is kept.
            e.setParam (at, n > 1 ? float (k) / float (n - 1) : 0);
            line.clear();
            for (int i = 0; i < 4; ++i) { turn (k == 0 && i == 0); if (i >= 2) keep(); }
            out.insert (out.end(), line.begin(), line.begin() + kFrameSize);
        }
    }
    float peak = 0; for (float v : out) peak = std::max (peak, std::fabs (v));
    if (peak > 1e-5f) for (float& v : out) v /= peak;
    const auto name = osc < 0 ? "Captured sound" : "Captured " + std::string (1, char ('A' + osc));
    return Wavetable::create (name, out);
}
}
