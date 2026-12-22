#pragma once
#include <array>
#include <memory>
#include <string>

namespace houle
{
// Where each key sounds, from Scala files. Pitches are in semitones: 69 is the A of the reference, 440 Hz.
struct Tuning
{
    std::string name;                    // shown
    std::string scale, keys;             // the text of the .scl and of the .kbm, either may be empty
    std::array<float, 128> pitch {};
    std::array<bool, 128> mapped {};     // false: the key plays nothing
    float period = 12;                   // of the scale, in semitones
    int steps = 12;                      // keys in a period

    float at (int key) const noexcept;   // beyond the keyboard, the scale goes on
    bool operator== (const Tuning& o) const { return name == o.name && scale == o.scale && keys == o.keys; }

    static constexpr size_t longest = 256 * 1024; // of a file
    // Null when a text cannot be read: `why` then says what is wrong, and where.
    static std::shared_ptr<const Tuning> make (const std::string& name, const std::string& scl, const std::string& kbm, std::string& why);
};

// Pitches given from outside, for all the instruments of a song at once (MTS-ESP). Audio thread.
struct Retuner
{
    virtual ~Retuner() = default;
    virtual bool connected() noexcept = 0;
    virtual bool changed() noexcept = 0;                          // since the last question
    virtual bool mapped (int key, int channel) noexcept = 0;      // channel: -1 when it says nothing
    virtual double frequency (int key, int channel) noexcept = 0;
    virtual double period() noexcept = 0;                         // semitones
};
}
