// SPDX-License-Identifier: AGPL-3.0-only
#include "finite_check.h"
#include "float_bits.h"
#include <cstdint>
#include <cstring>
namespace vcompat {
bool finiteFloatBuffer(const void* data, size_t count) {
  if (!data && count) return false;
  auto* bytes = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < count; ++i) {
    std::uint32_t u;
    std::memcpy(&u, bytes + 4 * i, 4);
    if ((u & 0x7f800000u) == 0x7f800000u) return false;
  }
  return true;
}
long long firstNonFiniteFrame(const void* data, size_t frames, size_t stride, size_t channels) {
  auto* bytes = static_cast<const unsigned char*>(data);
  for (size_t frame = 0; frame < frames; ++frame)
    if (!finiteFloatBuffer(bytes + frame * stride * 4, channels)) return static_cast<long long>(frame);
  return -1;
}
bool checkUpgradedNumbers(const json::Value& v, const std::string& path, ImportReport& report) {
  if (v.isNumber() && !bits::isFinite(v.asDouble())) {
    report.add(Severity::Error, "upgrade.non_finite", path,
               "upstream version conversion produced NaN or infinity", "validate_upgraded");
    return false;
  }
  bool ok = true;
  for (size_t i = 0; i < v.items().size(); ++i)
    ok = checkUpgradedNumbers(v.items()[i], json::childPath(path, i), report) && ok;
  for (const auto& m : v.members()) ok = checkUpgradedNumbers(m.second, json::childPath(path, m.first), report) && ok;
  return ok;
}
bool validRenderOptions(const std::vector<int>& notes, double seconds, double tail, float velocity) {
  if (!bits::isFinite(seconds) || !bits::isFinite(tail) || !bits::isFinite(velocity) ||
      seconds < 0 || tail < 0 || seconds + tail > 60 || velocity < 0 || velocity > 1 || notes.size() > 128) return false;
  for (int note : notes) if (note < 0 || note > 127) return false;
  return true;
}
}
