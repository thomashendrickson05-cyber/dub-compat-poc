// SPDX-License-Identifier: AGPL-3.0-only
//
// Supplementary T-FUZZ target fuzz_preset_read (P5): the hostile-input gate only,
// bytes -> readPreset (read, validate, classify, upgrade, validate again, normalize)
// -> canonical serializers. No engine is built, so it runs thousands of times faster
// than fuzz_preset. It does NOT replace fuzz_preset (which adds build + render);
// docs/P5_COMPLETION.md reports both separately.
#include <cstdint>
#include <cstdio>

#include "vcompat/preset.h"

namespace {
  unsigned long long gAccepted = 0;
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, size_t size) {
  vcompat::ImportReport report;
  auto document = vcompat::readPreset(data, size, report);
  if (!document) return 0;
  ++gAccepted;
  (void)vcompat::originalDocumentJson(*document);
  (void)vcompat::loadableDocumentJson(*document);
  return 0;
}

extern "C" void vcompatFuzzSummary() {
  std::printf("fuzz_preset_read: accepted %llu\n", gAccepted);
}
