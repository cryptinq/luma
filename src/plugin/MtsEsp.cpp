#include "plugin/MtsEsp.h"
#include <MtsEspClient.h>

namespace houle
{
MtsEsp::MtsEsp() : client (MTS_RegisterClient()) {}
MtsEsp::~MtsEsp() { MTS_DeregisterClient (client); }
bool MtsEsp::connected() noexcept { return MTS_HasSource (client) || MTS_HasReceivedMTSSysEx (client); }
bool MtsEsp::fromProgram() const noexcept { return MTS_HasSource (client); }
void MtsEsp::message (const unsigned char* b, int size) noexcept { MTS_ParseMIDIDataU (client, b, size); }
bool MtsEsp::changed() noexcept { return MTS_HasTuningChanged (client); }
bool MtsEsp::mapped (int key, int channel) noexcept { return ! MTS_ShouldFilterNote (client, char (key), static_cast<signed char> (channel)); }
double MtsEsp::frequency (int key, int channel) noexcept { return MTS_NoteToFrequency (client, char (key), static_cast<signed char> (channel)); }
double MtsEsp::period() noexcept { return MTS_GetPeriodSemitones (client); }
std::string MtsEsp::name() const { const char* n = MTS_GetScaleName (client); return n ? n : ""; }
}
