// SPDX-License-Identifier: AGPL-3.0-only
#include "engine_internal.h"
#include "float_bits.h"
#include <algorithm>
#include <cmath>
namespace vcompat {
RenderCheck renderCheck(BuiltEngine& built, const std::vector<int>& notes, double seconds,
                        double tail, float velocity) {
  RenderCheck result;
  if (!bits::isFinite(seconds) || !bits::isFinite(tail) || !bits::isFinite(velocity) ||
      seconds < 0 || tail < 0 || seconds + tail > 60 || velocity < 0 || velocity > 1 || notes.size() > 128) {
    result.finite = false;
    return result;
  }
  for (int note : notes) if (note < 0 || note > 127) { result.finite = false; return result; }
  try {
    FpGuard fp;
    auto& d = EngineAccess::get(built);
    auto& engine = *d.engine;
    const long long off = std::llround(seconds * d.sampleRate);
    const long long total = off + std::llround(tail * d.sampleRate);
    for (int note : notes) engine.noteOn(note, velocity, 0, 0);
    double sum = 0;
    for (long long frame = 0; frame < total; frame += vital::kMaxBufferSize) {
      int size = static_cast<int>(std::min<long long>(vital::kMaxBufferSize, total - frame));
      if (off >= frame && off < frame + size)
        for (int note : notes) engine.noteOff(note, 0.0f, static_cast<int>(off - frame), 0);
      engine.process(size);
      const auto* output = engine.output(0)->buffer;
      for (int i = 0; i < size; ++i) for (int c = 0; c < 2; ++c) {
        const float value = output[i][c];
        if (!bits::isFinite(value)) {
          result.finite = false;
          result.firstNonFiniteSample = frame + i;
          engine.allSoundsOff();
          return result;
        }
        result.peak = std::max(result.peak, std::abs(static_cast<double>(value)));
        sum += static_cast<double>(value) * value;
      }
      result.samples += size;
    }
    result.rms = result.samples ? std::sqrt(sum / (2.0 * result.samples)) : 0;
    engine.allSoundsOff();
  } catch (...) { result.finite = false; }
  return result;
}
}
