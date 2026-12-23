// SPDX-License-Identifier: AGPL-3.0-only
// Argument checks for EngineHost, compiled in the safe (no fast-math) half so that
// NaN/Inf and range comparisons are reliable. Never called on the audio thread.
#pragma once

#include <string>

#include "vcompat/engine_host.h"

namespace vcompat {
namespace hostcheck {

  bool validPrepare(double sampleRate, int maxBlock);
  bool validBpm(double bpm);
  // Index = position in catalog::controls() (== engineControls()).
  ControlStatus checkControl(int index, double value);
  int controlIndex(const std::string& name);
  int controlCount();
  bool isStructural(const std::string& name);

} // namespace hostcheck
} // namespace vcompat
