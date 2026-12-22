#pragma once
#include "core/Tuning.h"
#include <string>
struct MTSClient;

namespace houle
{
// The tuning shared by the instruments of a session, when a program gives one.
class MtsEsp final : public Retuner
{
public:
    MtsEsp();                                      // not on the audio thread
    ~MtsEsp() override;
    bool connected() noexcept override;
    bool changed() noexcept override;
    bool mapped (int key, int channel) noexcept override;
    double frequency (int key, int channel) noexcept override;
    double period() noexcept override;
    void message (const unsigned char* sysex, int size) noexcept; // audio thread: MIDI Tuning Standard, for when no program gives a tuning
    bool fromProgram() const noexcept;
    std::string name() const;                      // of the scale
private:
    MTSClient* client;
};
}
