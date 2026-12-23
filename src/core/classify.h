// SPDX-License-Identifier: AGPL-3.0-only
//
// VersionClassifier and the 1.x compatibility layer (docs/DESIGN.md, "Fidelity
// tiers"). Facts about retail 1.5/1.6 come from SLOPPY 2ab38d4 (consulted, not
// copied; see SOURCE_PROVENANCE.md) and are unverified against retail Vital.
#pragma once

#include <set>
#include <string>

#include "json_value.h"
#include "version.h"
#include "vcompat/import_report.h"

namespace vcompat {

  struct Classification {
    int tier = 0;
    std::string reason;
    bool refuse = false;          // tier 4
    bool legacyUpgrade = false;   // run upstream updateFromOldVersion
    bool compat1x = false;        // run the 1.x layer
  };

  Classification classify(const json::Value& root, const Version& version, ImportReport& report);

  // Applies the 1.x layer to `root` (the loadable copy) in place and reports every
  // change. May raise the tier from 2 to 3 when post-1.0.6 features are found.
  void apply1xLayer(json::Value& root, const Version& version, ImportReport& report, int& tier,
                    std::string& tierReason);

  // Settings keys introduced after 1.0.6 that the layer knows and reports itself
  // (so the validator does not also report them as unknown).
  std::set<std::string> known1xSettings(const json::Value& settings);

  // Warnings for 1.0.6 features whose public implementation is a stub (all tiers).
  void reportStubFeatures(const json::Value& root, ImportReport& report);

} // namespace vcompat
