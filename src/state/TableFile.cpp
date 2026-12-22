#include "state/TableFile.h"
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
struct Audio { std::vector<float> x; double rate = 44100; int size = 0; juce::String error; }; // size: of the "clm " block

Audio readAudio (const juce::File& f)
{
    Audio a;
    auto in = f.createInputStream();
    if (! in) { a.error = "This file cannot be opened."; return a; }
    if (f.hasFileExtension ("wav"))
    {
        // The block is near the start, or after the samples: chunks are followed without reading them.
        juce::MemoryBlock head;
        if (f.getSize() < 64 * 1024 * 1024 && f.loadFileAsData (head)) a.size = table::frameSizeIn (static_cast<const unsigned char*> (head.getData()), head.getSize());
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (std::move (in)));
    if (! r || r->lengthInSamples <= 0 || ! (r->sampleRate >= 100 && r->sampleRate <= 1e6) || r->numChannels == 0) { a.error = "This file cannot be read as audio."; return a; }
    const auto longest = juce::int64 (r->sampleRate * 120);
    if (r->lengthInSamples > longest) { a.error = "This file is too long (2 minutes at most)."; return a; }
    const int n = int (r->lengthInSamples);
    juce::AudioBuffer<float> b (1, n);
    if (! r->read (&b, 0, n, 0, true, false)) { a.error = "This file is damaged."; return a; } // the left side
    a.x.assign (b.getReadPointer (0), b.getReadPointer (0) + n);
    a.rate = r->sampleRate;
    return a;
}
LoadedTable made (const juce::File& f, const table::Imported& i)
{
    if (! i.error.empty()) return { {}, juce::String (i.error) + ".", i.period };
    return { Wavetable::create (f.getFileNameWithoutExtension().toStdString(), i.frames), {}, i.period };
}
LoadedTable readPicture (const juce::File& f)
{
    const auto p = juce::ImageFileFormat::loadFrom (f);
    if (! p.isValid()) return { {}, "This picture cannot be read.", 0 };
    // Large ones are read at the places that count.
    const int w = std::min (p.getWidth(), kFrameSize), h = std::min (p.getHeight(), kMaxFrames);
    std::vector<float> light;
    const juce::Image::BitmapData d (p, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto c = d.getPixelColour (int (juce::int64 (x) * p.getWidth() / w), h > 1 ? int (juce::int64 (y) * (p.getHeight() - 1) / (h - 1)) : 0);
            light.push_back ((0.2126f * c.getFloatRed() + 0.7152f * c.getFloatGreen() + 0.0722f * c.getFloatBlue()) * c.getFloatAlpha());
        }
    return { Wavetable::create (f.getFileNameWithoutExtension().toStdString(), table::fromPicture (light, w, h)), {}, 0 };
}
int plainSize (const Audio& a) { return a.size > 0 ? a.size : a.x.size() % kFrameSize == 0 && a.x.size() <= size_t (kFrameSize) * kMaxFrames ? kFrameSize : 0; }
}

bool isPlainTable (const juce::File& f) { if (f.hasFileExtension ("png")) return true; const auto a = readAudio (f); return a.error.isEmpty() && plainSize (a) > 0; }
LoadedTable loadTable (const juce::File& f)
{
    if (f.hasFileExtension ("png")) return readPicture (f);
    const auto a = readAudio (f);
    if (a.error.isNotEmpty()) return { {}, a.error, 0 };
    if (const int size = plainSize (a)) return made (f, table::fromAudio (a.x, a.rate, table::Import::Fixed, size));
    return made (f, table::fromAudio (a.x, a.rate, table::Import::Average));
}
LoadedTable importTable (const juce::File& f, table::Import how, double size)
{
    if (f.hasFileExtension ("png")) return readPicture (f);
    const auto a = readAudio (f);
    if (a.error.isNotEmpty()) return { {}, a.error, 0 };
    return made (f, table::fromAudio (a.x, a.rate, how, size));
}
LoadedTable importCycles (const juce::Array<juce::File>& files)
{
    std::vector<std::vector<float>> all;
    for (auto& f : files) if (auto a = readAudio (f); a.error.isEmpty()) all.push_back (std::move (a.x));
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
    Engine e;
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
        put (P::osc (osc, P::OscOn), 1); put (P::osc (osc, P::OscLevel), 0.7f); put (P::osc (osc, P::OscPhaseRandom), 0);
        for (int p : { int (P::MasterVolume), int (P::Amp) }) usual (p);
    }
    e.setPatch (patch);
    for (int i = 0; i < P::Count; ++i) e.setParam (i, values[size_t (i)]);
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
        for (int k = 0; k < kMaxFrames; ++k) { turn (k == 0); keep(); }
        out.assign (line.begin(), line.begin() + kMaxFrames * kFrameSize);
    }
    else
    {
        const auto& t = sound.patch.tables[size_t (osc)];
        const int n = t ? t->frames() : 1, at = P::osc (osc, P::OscPosition);
        for (int k = 0; k < n; ++k)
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
