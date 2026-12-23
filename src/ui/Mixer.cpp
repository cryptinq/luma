#include "ui/Mixer.h"

namespace houle
{
using juce::Justification;

struct MixPage::Strip final : juce::Component, juce::SettableTooltipClient, Live
{
    // which: a strip of P::strip, or P::numStrips + one of the four mixes.
    Strip (Ui& u, int w) : Live (u), which (w), mute (u, w < P::numStrips ? P::strip (w, P::StripMute) : P::mixStrip (w - P::numStrips, P::MixMute), "M", "silences it"),
        open ("EFFECTS", [this] { ui.showRack (rack()); }, "Goes to this rack")
    {
        static const char* const names[] = { "OSC A", "OSC B", "OSC C", "SUB", "NOISE", "FILTER 1", "FILTER 2", "MAIN", "BUS 1", "BUS 2", "DIRECT" };
        name = names[w];
        setTitle (name);
        addAndMakeVisible (mute);
        const auto knob = [&] (int p, const char* c, const char* h = "") { addAndMakeVisible (knobs.add (new Floater (u, p, c, h))); };
        if (w < P::numSources)
        {
            for (int f = 0; f < 2; ++f)
                addAndMakeVisible (filters.add (new Push (f ? "F2" : "F1", [this, f] { const bool a = goesThrough (ui, which, 0), b = goesThrough (ui, which, 1); sendThrough (ui, which, f == 0 ? ! a : a, f == 1 ? ! b : b); }, f ? "Goes through the second filter" : "Goes through the first filter")));
            for (auto* b : filters) b->colour = theme::wave;
            balance = std::make_unique<Floater> (u, P::sourceBalance (w), "F1 > F2", "how much goes to each filter");
            addAndMakeVisible (*balance);
        }
        if (w == P::numSources)
        {
            series = std::make_unique<Switch> (u, P::FilterSeries, "TO FILTER 2", "in series: this filter feeds the second one, when that one is on");
            addAndMakeVisible (*series);
        }
        if (w < P::numStrips)
        {
            out = std::make_unique<Choice> (u, P::strip (w, P::StripOut), w < P::numSources ? "THE REST TO" : "TO", w < P::numSources ? "where what no filter takes goes" : "where what comes out goes");
            knob (P::strip (w, P::StripBus1), "BUS 1", "sent to the first bus besides"); knob (P::strip (w, P::StripBus2), "BUS 2", "sent to the second bus besides");
            knob (P::strip (w, P::StripAmount), "AMOUNT", "how much goes to the destination above"); knob (P::strip (w, P::StripDirect), "DIRECT", "sent past all the effects besides");
        }
        else if (w == P::numStrips + P::ToBus1 || w == P::numStrips + P::ToBus2) out = std::make_unique<Choice> (u, P::busOut (w - P::numStrips - 1), "TO", "where it goes after its effects");
        if (out) addAndMakeVisible (*out);
        if (rack() >= 0) { addAndMakeVisible (open); view.setTitle ("Effects of this channel"); view.setViewedComponent (&inside, false); view.setScrollBarsShown (true, false); view.setScrollBarThickness (6); addAndMakeVisible (view); }
        const int f = w - P::numSources, m = w - P::numStrips;
        knob (w < P::numOscs ? P::osc (w, P::OscPan) : w == P::SourceSub ? P::sub (P::SubPan) : w == P::SourceNoise ? P::noise (P::NoisePan) : m < 0 ? P::filterPan (f) : P::mixStrip (m, P::MixPan), "PAN");
        knob (w < P::numOscs ? P::osc (w, P::OscLevel) : w == P::SourceSub ? P::sub (P::SubLevel) : w == P::SourceNoise ? P::noise (P::NoiseLevel) : m < 0 ? P::filter (f, P::FltLevel) : P::mixStrip (m, P::MixLevel), "LEVEL");
        tick();
    }
    int rack() const { const int m = which - P::numStrips; return m >= 0 && m < kRacks ? m : -1; }
    void tick() override
    {
        if (! ui.visible (*this)) return;
        const float now = std::max (ui.p.engine.shownStrip (which), level * 0.9f), next = now < 1e-5f ? 0 : now;
        if (std::fabs (next - level) > 1e-4f || (next == 0 && level != 0)) { level = next; repaint (meter().getSmallestIntegerContainer()); }
        for (int f = 0; f < filters.size(); ++f) if (const bool s = goesThrough (ui, which, f); s != filters[f]->selected) { filters[f]->selected = s; filters[f]->repaint(); }
        const bool o = which < P::numSources ? value (P::sourceOn (which)) : which < P::numStrips ? value (P::filter (which - P::numSources, P::FltOn)) : true;
        const bool silent = value (which < P::numStrips ? P::strip (which, P::StripMute) : P::mixStrip (which - P::numStrips, P::MixMute));
        if (o != on || silent != muted) { on = o; muted = silent; repaint(); }
        if (rack() < 0) return;
        // The modules of the rack, each with its switch.
        const auto& fx = ui.patch().fx;
        std::vector<std::pair<int, int>> list;
        for (int s : fx.racks[size_t (rack())])
        {
            list.push_back ({ s, 0 });
            for (int l = 0; l < fxLanes (fx.slots[size_t (s)].type); ++l) for (int c : fx.slots[size_t (s)].lanes[size_t (l)]) list.push_back ({ c, 1 });
        }
        std::vector<int> types;
        for (auto& [s, in] : list) types.push_back (fx.slots[size_t (s)].type);
        if (list == shown && types == shownTypes) return;
        shown = list; shownTypes = types;
        effects.clear();
        for (size_t i = 0; i < list.size(); ++i) inside.addAndMakeVisible (effects.add (new Switch (ui, P::fx (list[i].first, P::FxOn), fxTypes()[size_t (types[i])].name, "effect on or off")));
        resized(); repaint();
    }
    bool value (int p) const { return ui.p.parameter (p).getValue() > 0.5f; }
    juce::Rectangle<float> meter() const { return { 7, float (getHeight()) - 122, 8, 114 }; }
    void paint (juce::Graphics& g) override
    {
        drawPanel (g, getLocalBounds());
        g.setColour (on && ! muted ? theme::text : theme::dim); g.setFont (theme::label (12, true));
        g.drawText (name, 8, 6, getWidth() - 34, 20, Justification::centredLeft);
        const auto m = meter();
        g.setColour (theme::well); g.fillRoundedRectangle (m, 2);
        const float h = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -60.0f) + 60) / 66) * m.getHeight();
        g.setColour (level > 1 ? theme::action : theme::wave); g.fillRoundedRectangle (m.withTop (m.getBottom() - h), 2);
        g.setColour (theme::line); g.fillRect (m.getX(), m.getY() + m.getHeight() * 6 / 66, m.getWidth(), 1.0f); // 0 dB
        g.setColour (theme::dim); g.setFont (theme::label (10));
        if (rack() >= 0 && shown.empty()) g.drawText ("no effect", 8, listTop, getWidth() - 12, 16, Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        mute.setBounds (r.getRight() - 22, r.getY(), 22, 20);
        r.removeFromTop (26);
        if (out) { out->setBounds (r.removeFromTop (34)); r.removeFromTop (6); }
        if (! filters.isEmpty())
        {
            auto row = r.removeFromTop (20);
            filters[0]->setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (2)); filters[1]->setBounds (row.withTrimmedLeft (2));
            r.removeFromTop (4);
            balance->setBounds (r.removeFromTop (58)); r.removeFromTop (6);
        }
        if (series) series->setBounds (r.removeFromTop (20));
        auto low = getLocalBounds().reduced (6).removeFromBottom (116).withTrimmedLeft (14);
        const int last = knobs.size();
        knobs[last - 2]->setBounds (low.removeFromTop (54)); low.removeFromTop (4); knobs[last - 1]->setBounds (low);
        if (which < P::numStrips)
        {
            auto sends = getLocalBounds().reduced (6).withTrimmedBottom (124).removeFromBottom (120);
            for (int row : { 2, 0 }) { auto s = sends.removeFromTop (58); sends.removeFromTop (4); knobs[row]->setBounds (s.removeFromLeft (s.getWidth() / 2)); knobs[row + 1]->setBounds (s); }
        }
        if (rack() >= 0)
        {
            open.setBounds (r.removeFromTop (20)); r.removeFromTop (4);
            listTop = r.getY();
            view.setBounds (r.withBottom (getHeight() - 130));
            const int high = effects.size() * 21, w = view.getWidth() - (high > view.getHeight() ? view.getScrollBarThickness() + 2 : 0);
            inside.setSize (w, high);
            for (int i = 0; i < effects.size(); ++i) effects[i]->setBounds (shown[size_t (i)].second * 8, i * 21, w - shown[size_t (i)].second * 8, 19);
        }
    }
    const int which;
    juce::String name;
    Switch mute;
    Push open;
    std::unique_ptr<Choice> out;
    std::unique_ptr<Switch> series;
    std::unique_ptr<Floater> balance;
    juce::OwnedArray<Push> filters;
    juce::OwnedArray<Floater> knobs;     // the last two: pan, level
    juce::Component inside;              // the switches of its effects, as many as there are
    juce::OwnedArray<Switch> effects;
    juce::Viewport view;
    std::vector<std::pair<int, int>> shown; // slot, whether it is in a lane
    std::vector<int> shownTypes;
    float level = 0;
    int listTop = 0;
    bool on = true, muted = false;
};

MixPage::MixPage (Ui& u) : ui (u)
{
    for (int i = 0; i < P::numStrips; ++i) strips.add (new Strip (u, i));
    for (int m : { int (P::ToBus1), int (P::ToBus2), int (P::ToDirect), int (P::ToMain) }) strips.add (new Strip (u, P::numStrips + m));
    for (auto* s : strips) addAndMakeVisible (s);
}
MixPage::~MixPage() { ui.p.engine.setMetering (false); }
void MixPage::visibilityChanged() { ui.p.engine.setMetering (isVisible()); } // measured only when it is looked at
void MixPage::resized()
{
    auto r = getLocalBounds();
    const int gaps[] = { 5, 7, 9 };      // a wider space between the groups
    const int w = (r.getWidth() - 4 * (strips.size() - 1) - 3 * 8) / strips.size();
    for (int i = 0; i < strips.size(); ++i)
    {
        if (std::find (std::begin (gaps), std::end (gaps), i) != std::end (gaps)) r.removeFromLeft (8);
        strips[i]->setBounds (r.removeFromLeft (w)); r.removeFromLeft (4);
    }
}
}
