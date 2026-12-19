// SPDX-License-Identifier: AGPL-3.0-only
#include "normalizer.h"
#include "catalog.h"
#include <algorithm>
#include <cmath>
namespace vcompat {
void normalize(json::Value& root, ImportReport& report) {
  json::Value& settings = *root.find("settings");
  for (const auto& spec : catalog::controls()) {
    json::Value* value = settings.find(spec.name);
    if (!value) continue;
    double current = value->asDouble();
    double clamped = std::clamp(current, spec.min, spec.max);
    auto changed = [&](const char* code, double from, double to) {
      report.add(Severity::Warning, code, json::childPath("/settings", spec.name),
                 "corrected " + json::formatDouble(from) + " to " + json::formatDouble(to), "normalize");
    };
    if (clamped != current) changed("control.clamped", current, clamped);
    double snapped = spec.indexed ? std::clamp(std::round(clamped), spec.min, spec.max) : clamped;
    if (snapped != clamped) changed("control.indexed_snapped", clamped, snapped);
    if (snapped != current) *value = json::Value::number(snapped);
  }
}
}
