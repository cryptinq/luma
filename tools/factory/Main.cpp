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
        std::string detail;
        juce::StringArray bad;
        for (auto& f : audition::faults (s, detail)) bad.add (f);
        if (! bad.isEmpty() || args.has ("--only")) std::cout << name << ": " << bad.joinIntoString (", ") << "   [volume " << juce::String (set, 1) << ", " << detail << "]\n";
        wrong += ! bad.isEmpty();
    }
    if (levels) args.file ("--levels").replaceWithText (lines.joinIntoString ("\n") + "\n");
    std::cout << all.size() << " presets, " << factory::tables().size() << " wavetables, " << wrong << " to correct\n";
    return wrong ? 1 : 0;
}
