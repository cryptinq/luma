#pragma once
#include "core/Wavetable.h"
#include <string>
#include <string_view>
#include <vector>

#include "core/Score.h"
#include "core/Sample.h"

namespace houle { struct Sound; }

// What comes with Houle, computed from the texts of tools/factory. Never on the audio thread.
namespace houle::factory
{
struct TableInfo { std::string name, folder; };
const std::vector<TableInfo>& tables();
std::shared_ptr<const Wavetable> table (std::string_view name); // computed the first time it is asked for, then kept; null when unknown
bool isFactory (const std::shared_ptr<const Wavetable>&);

const std::vector<std::shared_ptr<const ArpPattern>>& patterns();
std::shared_ptr<const Sample> sampled (std::string_view table); // four seconds of C3 that cross a wavetable: something for the grains and the spectra. Null when unknown

struct PresetInfo { std::string name, category, note; std::vector<std::string> tags; };
bool keeps (const std::shared_ptr<const Wavetable>&);          // this very object, which stays in memory anyway
const std::vector<PresetInfo>& presets();
Sound preset (size_t index);
std::vector<std::string> mistakes();             // in the texts, with their line: for the tests
}
