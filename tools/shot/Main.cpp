// houle-shot --page osc|mix|fx|matrix|global --preset P --scale 1.0 --out a.png
#include "Args.h"
#include "plugin/Processor.h"
#include "ui/Editor.h"
#include <iostream>
using namespace juce;

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const Args args (argc, argv);
    houle::Processor p;
    if (args.has ("--preset"))
    {
        MemoryBlock d; args.file ("--preset").loadFileAsData (d);
        p.setStateInformation (d.getData(), int (d.getSize()));
    }
    const double scale = args.num ("--scale", 1.0);
    std::unique_ptr<AudioProcessorEditor> e (p.createEditor());
    e->setSize (roundToInt (houle::Content::width * scale), roundToInt (houle::Content::height * scale));
    const auto image = e->createComponentSnapshot (e->getLocalBounds());
    const auto f = args.file ("--out");
    f.deleteFile();
    FileOutputStream os (f);
    if (! os.openedOk() || ! PNGImageFormat().writeImageToStream (image, os)) { std::cerr << "cannot write the PNG\n"; return 2; }
    return 0;
}
