#pragma once
#include "ui/Panels.h"

namespace houle
{
// A strip for each source, filter, bus, then what is not processed and the main mix.
class MixPage final : public juce::Component
{
public:
    explicit MixPage (Ui&);
    ~MixPage() override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override { visibilityChanged(); }
private:
    struct Strip;
    Ui& ui;
    juce::OwnedArray<Strip> strips;
};
}
