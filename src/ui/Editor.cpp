#include "ui/Editor.h"

namespace houle
{
Content::Content (Processor& p)
{
    const auto add = [&] (int i, const char* c) { addAndMakeVisible (knobs.add (new Floater (p, i, c))); };
    add (P::env (0, P::EnvAttack), "ATTACK"); add (P::env (0, P::EnvHold), "HOLD"); add (P::env (0, P::EnvDecay), "DECAY");
    add (P::env (0, P::EnvSustain), "SUSTAIN"); add (P::env (0, P::EnvRelease), "RELEASE");
    add (P::MasterVolume, "MAIN");
    setSize (width, height);
}
void Content::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);
    g.setColour (theme::panel);
    g.fillRect (0, 0, width, 52);
    g.setColour (theme::text);
    g.setFont (theme::label (24, true));
    g.drawText (juce::String (HOULE_NAME).toLowerCase(), 20, 0, 200, 52, juce::Justification::centredLeft);
}
void Content::resized()
{
    int x = 40;
    for (auto* k : knobs) { k->setBounds (x, 90, 76, 104); x += 90; }
}

Editor::Editor (Processor& p) : AudioProcessorEditor (p), content (p), processor (p)
{
    // Read first: the limits below resize the editor once, before its real size is known.
    const int w = p.editorWidth > 0 ? p.editorWidth.load() : Content::width;
    setLookAndFeel (&*look);
    addAndMakeVisible (content);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (double (Content::width) / Content::height);
    setResizeLimits (Content::width * 3 / 4, Content::height * 3 / 4, Content::width * 2, Content::height * 2);
    setSize (w, w * Content::height / Content::width);
}
Editor::~Editor() { setLookAndFeel (nullptr); }
void Editor::resized()
{
    content.setTransform (juce::AffineTransform::scale (float (getWidth()) / Content::width));
    processor.editorWidth = getWidth();
}
}
