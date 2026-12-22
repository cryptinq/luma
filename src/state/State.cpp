#include "state/State.h"
#include "plugin/Processor.h"

namespace houle::state
{
void save (Processor& p, juce::MemoryBlock& out)
{
    auto* values = new juce::DynamicObject();
    juce::var valuesVar (values);
    for (int i = 0; i < P::Count; ++i) values->setProperty (juce::Identifier (registry()[size_t (i)].id), double (p.engine.getParam (i)));
    auto* root = new juce::DynamicObject();
    juce::var rootVar (root);
    root->setProperty ("version", formatVersion);
    root->setProperty ("params", valuesVar);
    root->setProperty ("editorWidth", p.editorWidth.load());

    const auto json = juce::JSON::toString (rootVar, true, 17);
    juce::MemoryOutputStream s (out, false);
    s.write ("HOUL", 4);
    s.writeInt (formatVersion);
    s.write ("JSON", 4);
    s.writeInt (int (json.getNumBytesAsUTF8()));
    s.write (json.toRawUTF8(), json.getNumBytesAsUTF8());
}

bool load (Processor& p, const void* data, int size)
{
    if (size < 8 || std::memcmp (data, "HOUL", 4) != 0) return false;
    juce::MemoryInputStream s (data, size_t (size), false);
    s.skipNextBytes (4);
    s.readInt();
    juce::var root;
    while (s.getNumBytesRemaining() >= 8)
    {
        char tag[4];
        s.read (tag, 4);
        const int n = s.readInt();
        if (n < 0 || n > s.getNumBytesRemaining()) return false;
        if (std::memcmp (tag, "JSON", 4) == 0)
            root = juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (data) + s.getPosition(), n));
        s.skipNextBytes (n);
    }
    auto* values = root.getProperty ("params", {}).getDynamicObject();
    if (! values) return false;
    for (int i = 0; i < P::Count; ++i)
    {
        const auto& info = registry()[size_t (i)];
        const auto v = values->getProperty (juce::Identifier (info.id));
        const float n = v.isVoid() ? info.defaultNorm() : float (double (v));
        p.parameter (i).setValueNotifyingHost (std::isfinite (n) ? n : info.defaultNorm());
    }
    p.editorWidth = int (root.getProperty ("editorWidth", 0));
    return true;
}
}
