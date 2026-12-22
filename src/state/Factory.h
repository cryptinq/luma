#pragma once
#include "core/Wavetable.h"
#include <string>
#include <string_view>
#include <vector>

namespace houle { struct Sound; }

// What comes with Houle, computed from the texts of tools/factory. Never on the audio thread.
namespace houle::factory
{
struct TableInfo { std::string name, folder; };
const std::vector<TableInfo>& tables();
std::shared_ptr<const Wavetable> table (std::string_view name); // computed the first time it is asked for, then kept; null when unknown
bool isFactory (const std::shared_ptr<const Wavetable>&);

struct PresetInfo { std::string name, category, note; std::vector<std::string> tags; };
const std::vector<PresetInfo>& presets();
Sound preset (size_t index);
std::vector<std::string> mistakes();             // in the texts, with their line: for the tests
}
