// SPDX-License-Identifier: AGPL-3.0-only
#include "upgrade.h"
#include "engine_internal.h"
#include "load_save.h"
#include "float_bits.h"
namespace vcompat {
namespace {
bool checkNumbers(const json::Value& v, const std::string& path, ImportReport& report) {
  if (v.isNumber() && !bits::isFinite(v.asDouble())) {
    report.add(Severity::Error, "upgrade.non_finite", path,
               "upstream version conversion produced NaN or infinity", "validate_upgraded");
    return false;
  }
  bool ok = true;
  for (size_t i = 0; i < v.items().size(); ++i)
    ok = checkNumbers(v.items()[i], json::childPath(path, i), report) && ok;
  for (const auto& m : v.members())
    ok = checkNumbers(m.second, json::childPath(path, m.first), report) && ok;
  return ok;
}
}
bool upgradeLegacy(json::Value& root, const Version& version, ImportReport& report) {
  try {
    std::lock_guard<std::mutex> lock(constructionMutex());
    FpGuard fp;
    bool sub = root.find("settings")->has("sub_octave");
    root = fromEngineJson(LoadSave::updateFromOldVersion(toEngineJson(root)));
    const char* steps[] = {"0.2.0", "0.2.1", "0.2.4", "0.2.5", "0.2.6", "0.3.0", "0.3.1", "0.3.2",
      "0.3.4", "0.3.5", "0.3.6", "0.3.7", "0.4.1", "0.4.3", "0.4.4", "0.4.5", "0.4.7", "0.5.0",
      "0.5.5", "0.5.7", "0.5.8", "0.6.5", "0.6.6", "0.6.7", "0.7.1", "0.7.5", "0.7.6", "0.8.1", "0.9.0"};
    for (auto step : steps) {
      Version threshold;
      parseVersion(step, threshold);
      if (compareVersions(version, threshold) < 0 || (sub && std::string(step) == "0.2.0"))
        report.upgradeSteps.push_back(std::string("upstream checks before ") + step);
    }
    return checkNumbers(root, "", report);
  } catch (const std::exception& e) {
    report.add(Severity::Error, "upgrade.failed", "/settings", e.what(), "upgrade");
  } catch (...) {
    report.add(Severity::Error, "upgrade.failed", "/settings", "unknown exception", "upgrade");
  }
  return false;
}
}
