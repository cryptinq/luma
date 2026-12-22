// houle-factory                  checks the texts and every preset, says what is wrong
// houle-factory --levels FILE    also measures the presets and writes the levels that bring them to -6 dBFS
// houle-factory --only NAME      one preset, in detail
// houle-factory --out FOLDER     writes the wavetables as WAV files
#include "Args.h"
#include "state/Audition.h"
#include "state/Factory.h"
#include "state/TableFile.h"
#include <iostream>

using namespace houle;

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const Args args (argc, argv);
    int wrong = 0;
    const bool levels = args.has ("--levels");
    for (auto& m : factory::mistakes()) if (! levels || m.find ("level has not") == std::string::npos) { std::cout << m << "\n"; ++wrong; }
    if (args.has ("--out"))
        for (auto& t : factory::tables()) state::saveTable (args.file ("--out").getChildFile (juce::String (t.folder)).getChildFile (juce::String (t.name) + ".wav"), factory::table (t.name)->source());

    juce::StringArray lines { "# Written by houle-factory: the volume that brings each preset to the same level, in dB." };
    const auto& all = factory::presets();
    for (size_t i = 0; i < all.size(); ++i)
    {
        const juce::String name (all[i].name);
        if (args.has ("--only") && ! name.containsIgnoreCase (args.get ("--only"))) continue;
        auto s = factory::preset (i);
        auto& volume = s.values[P::MasterVolume];
        const auto& info = registry()[P::MasterVolume];
        double set = audition::dB (info.toReal (volume));
        if (levels)
        {
            audition::setLevel (s);
            set = audition::dB (info.toReal (volume));
            lines.add (name + " ; " + juce::String (set, 1));
        }
        const auto h = audition::play (s, {}, 30);
        juce::StringArray bad;
        if (! h.finite) bad.add ("not finite");
        if (const double p = audition::dB (h.peak); p < -12 || p > -3) bad.add ("peak " + juce::String (p, 1));
        if (audition::dB (h.quietest) < -45) bad.add ("a note is silent " + juce::String (audition::dB (h.quietest), 1));
        if (audition::dB (h.offset) > -54) bad.add ("offset " + juce::String (audition::dB (h.offset), 1));
        if (audition::dB (h.tail) > -70) bad.add ("tail " + juce::String (audition::dB (h.tail), 1));
        const auto wheel = audition::play (s, { -1, 1, 1 }), soft = audition::play (s, { -1, 0, 0.4f });
        juce::String detail = "wheel " + juce::String (audition::distance (h, wheel), 1) + " velocity " + juce::String (audition::distance (h, soft), 1);
        if (audition::distance (h, wheel) < -30 && audition::distance (h, soft) < -30) bad.add ("neither wheel nor velocity");
        if (audition::dB (wheel.peak) > 0) bad.add ("wheel: peak " + juce::String (audition::dB (wheel.peak), 1));
        int macros = 0;
        for (int m = 0; m < kNumMacros; ++m)
            if (! s.patch.macroNames[size_t (m)].empty())
            {
                const auto x = audition::play (s, { m, 0, 1 });
                const double d = audition::distance (h, x);
                const juce::String label (s.patch.macroNames[size_t (m)]);
                detail << "  " << label << " " << juce::String (d, 1) << "/" << juce::String (audition::dB (x.peak), 1);
                if (d < -30) bad.add (label + " does nothing"); else ++macros;
                if (! x.finite || audition::dB (x.peak) > 0) bad.add (label + ": peak " + juce::String (audition::dB (x.peak), 1));
                if (audition::dB (x.rms) < -60) bad.add (label + ": silent");
            }
        if (macros < 4) bad.add (juce::String (macros) + " useful macros");
        if (! bad.isEmpty() || args.has ("--only")) std::cout << name << ": " << bad.joinIntoString (", ") << "   [volume " << juce::String (set, 1) << ", rms " << juce::String (audition::dB (h.rms), 1) << ", " << detail << "]\n";
        wrong += ! bad.isEmpty();
    }
    if (levels) args.file ("--levels").replaceWithText (lines.joinIntoString ("\n") + "\n");
    std::cout << all.size() << " presets, " << factory::tables().size() << " wavetables, " << wrong << " to correct\n";
    return wrong ? 1 : 0;
}
