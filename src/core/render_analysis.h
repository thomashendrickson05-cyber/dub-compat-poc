// SPDX-License-Identifier: AGPL-3.0-only
// Read-only analysis of a rendered stereo buffer (built without fast-math, so
// non-finite detection is reliable). Never modifies the audio.
#pragma once

#include <cstddef>
#include <cstdint>

namespace vcompat {

  struct RenderAnalysis {
    bool finite = true;
    std::int64_t firstNonFiniteFrame = -1;
    std::uint64_t nonFiniteSamples = 0;
    double peak = 0.0;        // max |x| over finite samples, both channels
    double rms = 0.0;         // over finite samples, both channels
    std::int64_t firstAudibleFrame = -1;  // first frame with |x| > threshold on either channel
  };

  RenderAnalysis analyzeStereo(const float* left, const float* right, std::size_t frames,
                               double audibleThreshold = 1e-6);

} // namespace vcompat
