#include "plugin/MtsEsp.h"
#include <MtsEspClient.h>

namespace houle
{
MtsEsp::MtsEsp() : client (MTS_RegisterClient()) {}
MtsEsp::~MtsEsp() { MTS_DeregisterClient (client); }
bool MtsEsp::connected() noexcept { return MTS_HasSource (client) || told.load (std::memory_order_acquire); }
bool MtsEsp::fromProgram() const noexcept { return MTS_HasSource (client); }
void MtsEsp::message (const unsigned char* b, int size) noexcept
{
    MTS_ParseMIDIDataU (client, b, size);
    if (! MTS_HasReceivedMTSSysEx (client)) return;
    if (! MTS_HasSource (client))
    {
        const char* n = MTS_GetScaleName (client);
        turn.fetch_add (1, std::memory_order_acq_rel);
        bool over = n == nullptr;
        for (size_t i = 0; i < said.size(); ++i) { over = over || i + 1 == said.size() || n[i] == 0; said[i].store (over ? char (0) : n[i], std::memory_order_release); }
        turn.fetch_add (1, std::memory_order_acq_rel);
    }
    told.store (true, std::memory_order_release);
}
bool MtsEsp::changed() noexcept { return MTS_HasTuningChanged (client); }
bool MtsEsp::mapped (int key, int channel) noexcept { return ! MTS_ShouldFilterNote (client, char (key), static_cast<signed char> (channel)); }
double MtsEsp::frequency (int key, int channel) noexcept { return MTS_NoteToFrequency (client, char (key), static_cast<signed char> (channel)); }
double MtsEsp::period() noexcept { return MTS_GetPeriodSemitones (client); }
std::string MtsEsp::name() const
{
    if (MTS_HasSource (client)) { const char* n = MTS_GetScaleName (client); return n ? n : ""; }
    for (int tries = 0; tries < 8; ++tries)
    {
        const auto before = turn.load (std::memory_order_acquire);
        std::string s; for (auto& c : said) { const char x = c.load (std::memory_order_acquire); if (x == 0) break; s += x; }
        if (before % 2 == 0 && turn.load (std::memory_order_acquire) == before) return s;
    }
    return "";
}
}
