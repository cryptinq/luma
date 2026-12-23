// houle-shot --page osc|fx|matrix|global|browser --search bass --save --fx distortion,delay --mod lfo1 --demo --preset P --scale 1.0 --out a.png
#include "Args.h"
#include "FindPreset.h"
#include "Sounds.h"
#include "plugin/Processor.h"
#include "ui/Editor.h"
#include <iostream>
using namespace juce;

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const Args args (argc, argv);
    houle::Processor p;
    if (args.has ("--preset") && ! findPreset (args.get ("--preset"), args.file ("--preset"), p)) { std::cerr << "no such preset: " << args.get ("--preset") << "\n"; return 2; }
    if (args.has ("--sound") && ! makeSound (p, args.get ("--sound"))) { std::cerr << "unknown sound\n"; return 2; }
    if (args.has ("--fx") && ! addEffects (p, args.get ("--fx"))) { std::cerr << "unknown effect\n"; return 2; }
    for (const auto& [name, setting] : args.list)
        if (name == "--set")
        {
            const int k = houle::findParam (setting.upToFirstOccurrenceOf ("=", false, false).toStdString());
            float n;
            if (k < 0 || ! p.parameter (k).info().parse (setting.fromFirstOccurrenceOf ("=", false, false).toStdString(), n)) { std::cerr << "bad --set " << setting << "\n"; return 2; }
            p.parameter (k).setValueNotifyingHost (n);
        }
    const double scale = args.num ("--scale", 1.0);
    std::unique_ptr<AudioProcessorEditor> e (p.createEditor());
    e->setSize (roundToInt (houle::Content::width * scale), roundToInt (houle::Content::height * scale));
    auto& editor = dynamic_cast<houle::Editor&> (*e);
    if (args.get ("--page") == "browser")
    {
        editor.content.browse (true);
        auto& b = editor.content.presets();
        for (int i = 0; i < 500 && b.busy(); ++i) { Thread::sleep (10); editor.frame(); }
        if (args.has ("--search")) b.search (args.get ("--search"));
        if (args.has ("--save")) b.saveForm();
    }
    else if (args.has ("--page") && ! editor.content.showPage (args.get ("--page"))) { std::cerr << "unknown page\n"; return 2; }
    if (args.has ("--table")) editor.content.editTable (args.get ("--table").getIntValue());
    if (args.has ("--mod")) editor.content.showModulator (houle::findSource (args.get ("--mod").toStdString()));
    if (args.has ("--demo")) // a few modulations and a note, to see the displays at work
    {
        using namespace houle;
        p.addRoute (Source::Lfo1, P::osc (0, P::OscPosition), 0.5f); p.addRoute (Source::Env1 + 1, P::osc (0, P::OscDetune), 0.4f);
        p.addRoute (Source::Velocity, P::osc (0, P::OscLevel), 0.2f); p.addRoute (Source::Macro1, P::MasterVolume, -0.3f); p.addRoute (Source::Env1, P::osc (0, P::OscPan), -0.3f);
        p.addRoute (Source::Macro1, P::osc (0, P::OscPosition), -0.3f);
        p.setParam (P::osc (0, P::OscPosition), 0.3f); p.setParam (P::osc (0, P::OscUnison), 0.4f); p.setParam (P::osc (1, P::OscOn), 1);
        p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
        AudioBuffer<float> b (2, 512);
        for (int i = 0; i < 30; ++i) { MidiBuffer m; if (i == 0) for (int k : { 48, 55, 64 }) m.addEvent (MidiMessage::noteOn (1, k, uint8 (100)), 0); p.processBlock (b, m); }
    }
    for (int i = 0; i < 6; ++i) editor.frame(); // some displays take a few to settle
    if (args.has ("--sound")) for (int i = 0; i < 60; ++i) { Thread::sleep (10); editor.frame(); } // and what is drawn in the background
    const auto image = e->createComponentSnapshot (e->getLocalBounds());
    const auto f = args.file ("--out");
    f.deleteFile();
    FileOutputStream os (f);
    if (! os.openedOk() || ! PNGImageFormat().writeImageToStream (image, os)) { std::cerr << "cannot write the PNG\n"; return 2; }
    return 0;
}
