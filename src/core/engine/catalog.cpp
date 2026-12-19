// SPDX-License-Identifier: AGPL-3.0-only
#include "engine_internal.h"
#include "catalog.h"
#include <algorithm>
#include <set>
namespace vcompat {
std::mutex& constructionMutex() { static std::mutex mutex; return mutex; }
namespace catalog {
namespace {
struct Catalog {
  std::vector<ControlSpec> specs;
  std::vector<std::string> sources, destinations;
  std::set<std::string> parameters;
  Catalog() {
    std::lock_guard<std::mutex> lock(constructionMutex());
    FpGuard fp;
    vital::SoundEngine engine;
    for (const auto& entry : engine.getControls()) {
      const auto& d = vital::Parameters::getDetails(entry.first);
      specs.push_back({entry.first, d.min, d.max, d.default_value,
                       d.value_scale == vital::ValueDetails::kIndexed, d.version_added});
    }
    for (const auto& m : engine.getModulationSources()) sources.push_back(m.first);
    for (const auto& m : engine.getMonoModulationDestinations()) destinations.push_back(m.first);
    for (const auto& m : vital::Parameters::getAllDetails()) parameters.insert(m.first);
  }
};
const Catalog& instance() { static const Catalog data; return data; }
}
const std::vector<ControlSpec>& controls() { return instance().specs; }
const ControlSpec* findControl(const std::string& name) {
  const auto& all = controls();
  auto it = std::lower_bound(all.begin(), all.end(), name,
                            [](const auto& spec, const auto& key) { return spec.name < key; });
  return it != all.end() && it->name == name ? &*it : nullptr;
}
bool isParameter(const std::string& name) { return instance().parameters.count(name) != 0; }
const std::vector<std::string>& modulationSources() { return instance().sources; }
const std::vector<std::string>& modulationDestinations() { return instance().destinations; }
bool isModulationSource(const std::string& n) {
  const auto& all = modulationSources(); return std::binary_search(all.begin(), all.end(), n);
}
bool isModulationDestination(const std::string& n) {
  const auto& all = modulationDestinations(); return std::binary_search(all.begin(), all.end(), n);
}
int maxModulations() { return vital::kMaxModulationConnections; }
int numLfos() { return vital::kNumLfos; }
int numOscillators() { return vital::kNumOscillators; }
int numWaveFrames() { return vital::kNumOscillatorWaveFrames; }
int waveformSize() { return vital::WaveFrame::kWaveformSize; }
int maxLinePoints() { return LineGenerator::kMaxPoints; }
}
std::vector<ControlInfo> engineControls() {
  std::vector<ControlInfo> result;
  for (const auto& s : catalog::controls())
    result.push_back({s.name, s.min, s.max, s.defaultValue, s.indexed, s.versionAdded});
  return result;
}
}
