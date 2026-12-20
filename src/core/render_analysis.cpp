// SPDX-License-Identifier: AGPL-3.0-only
#include "render_analysis.h"

#include <cmath>

namespace vcompat {

RenderAnalysis analyzeStereo(const float* left, const float* right, std::size_t frames, double threshold) {
  RenderAnalysis r;
  double sum = 0.0;
  std::uint64_t counted = 0;
  for (std::size_t i = 0; i < frames; ++i) {
    const float values[2] = {left[i], right[i]};
    for (float v : values) {
      if (!std::isfinite(v)) {
        if (r.firstNonFiniteFrame < 0) r.firstNonFiniteFrame = static_cast<std::int64_t>(i);
        r.finite = false;
        ++r.nonFiniteSamples;
        continue;
      }
      const double a = std::fabs(static_cast<double>(v));
      if (a > r.peak) r.peak = a;
      if (a > threshold && r.firstAudibleFrame < 0) r.firstAudibleFrame = static_cast<std::int64_t>(i);
      sum += a * a;
      ++counted;
    }
  }
  r.rms = counted ? std::sqrt(sum / static_cast<double>(counted)) : 0.0;
  return r;
}

} // namespace vcompat
