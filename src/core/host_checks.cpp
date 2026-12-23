// SPDX-License-Identifier: AGPL-3.0-only
#include "host_checks.h"

#include <algorithm>
#include <cmath>

#include "catalog.h"

namespace vcompat {
namespace hostcheck {

  bool validPrepare(double sampleRate, int maxBlock) {
    return std::isfinite(sampleRate) && sampleRate >= 1000.0 && sampleRate <= 384000.0 &&
           std::floor(sampleRate) == sampleRate && maxBlock >= 1 && maxBlock <= (1 << 20);
  }

  bool validBpm(double bpm) {
    // upstream's tempo parameter range is wide; keep a sane, finite host range
    return std::isfinite(bpm) && bpm >= 1.0 && bpm <= 999.0;
  }

  // Controls whose change reallocates or reconfigures the graph inside the engine
  // (see docs/DESIGN.md section 12, "Structural controls"). They need a rebuild.
  bool isStructural(const std::string& name) {
    return name == "oversampling" || name == "polyphony";
  }

  int controlCount() { return static_cast<int>(catalog::controls().size()); }

  int controlIndex(const std::string& name) {
    const auto& controls = catalog::controls();
    auto it = std::lower_bound(controls.begin(), controls.end(), name,
                               [](const catalog::ControlSpec& s, const std::string& n) { return s.name < n; });
    if (it == controls.end() || it->name != name) return -1;
    return static_cast<int>(it - controls.begin());
  }

  ControlStatus checkControl(int index, double value) {
    const auto& controls = catalog::controls();
    if (index < 0 || index >= static_cast<int>(controls.size())) return ControlStatus::UnknownControl;
    const auto& spec = controls[static_cast<size_t>(index)];
    if (isStructural(spec.name)) return ControlStatus::Structural;
    if (!std::isfinite(value)) return ControlStatus::NotFinite;
    if (value < spec.min || value > spec.max) return ControlStatus::OutOfRange;
    if (spec.indexed && std::floor(value) != value) return ControlStatus::OutOfRange;
    return ControlStatus::Queued;
  }

} // namespace hostcheck
} // namespace vcompat
