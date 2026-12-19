// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright 2013-2019 Matt Tytel
 * Adapted from LoadSave::stateToJson at upstream 636ca0e. Distributed under the
 * GNU General Public License, version 3 or (at your option) any later version,
 * without any warranty. See third_party/vital/LICENSE and SOURCE_PROVENANCE.md.
 */
#include "engine_internal.h"
namespace vcompat {
std::string defaultDocumentJson(const BuildOptions& options) {
  std::lock_guard<std::mutex> lock(constructionMutex());
  FpGuard fp;
  auto fresh = makeFreshEngine(options);
  auto& d = EngineAccess::get(*fresh);
  auto& engine = *d.engine;
  EngineJson settings = EngineJson::object();
  for (const auto& c : engine.getControls()) settings[c.first] = c.second->value();
  settings["sample"] = engine.getSample()->stateToJson();
  settings["modulations"] = EngineJson::array();
  for (int i = 0; i < vital::kMaxModulationConnections; ++i)
    settings["modulations"].push_back({{"source", ""}, {"destination", ""}});
  settings["lfos"] = EngineJson::array();
  for (int i = 0; i < vital::kNumLfos; ++i) settings["lfos"].push_back(engine.getLfoSource(i)->stateToJson());
  settings["wavetables"] = EngineJson::array();
  for (auto& creator : d.creators) settings["wavetables"].push_back(creator->stateToJson());
  EngineJson root = {{"synth_version", "1.0.6"}, {"preset_name", ""}, {"author", ""}, {"comments", ""},
                     {"preset_style", ""}, {"settings", settings}};
  for (int i = 1; i <= 4; ++i) root["macro" + std::to_string(i)] = "MACRO " + std::to_string(i);
  return json::writeCanonical(fromEngineJson(root));
}
}
