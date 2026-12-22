#pragma once
#include "plugin/Processor.h"
#include <cstdint>

// Sounds made from others. Any thread but the audio thread: each candidate is played to itself, so
// that what comes out is neither silent nor too loud.
namespace houle::mix
{
// Sources, filters, modulators and effects each come from one of the two, with the modulations that
// aim at them and their macros. Both always give something.
Sound hybrid (const Sound& a, const Sound& b, uint64_t seed);
// Everything continuous moves a little, or a lot. Pitches, levels and routings stay.
Sound vary (const Sound&, float amount, uint64_t seed);
// A new one, from three of these and some variation.
Sound random (const std::vector<Sound>& from, uint64_t seed);
}
