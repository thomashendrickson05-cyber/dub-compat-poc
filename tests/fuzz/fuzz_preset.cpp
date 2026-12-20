// SPDX-License-Identifier: AGPL-3.0-only
//
// T-FUZZ target fuzz_preset (P5): bytes -> readPreset (read, validate, classify,
// upgrade, validate again, normalize) -> buildEngine -> render 256 samples.
// Built as a libFuzzer target (Clang, -DVCOMPAT_BUILD_FUZZERS=ON, under ASan+UBSan)
// and, in every build, as a corpus replay test (replay_main.cpp).
//
// A crash, sanitizer report, uncaught exception or abort is a failure. Non-finite
// audio from an accepted preset is not a memory-safety failure; it is counted and
// printed (FUZZ_NONFINITE) so it can be investigated, as the engine host and
// compat-render detect and report it at run time.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "vcompat/preset.h"

namespace {
  unsigned long long gAccepted = 0, gBuilt = 0, gNonFinite = 0;
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, size_t size) {
  vcompat::ImportReport report;
  auto document = vcompat::readPreset(data, size, report);
  if (!document) return 0;
  ++gAccepted;
  // Serializers of the accepted document (exercise the canonical writer).
  (void)vcompat::originalDocumentJson(*document);
  (void)vcompat::loadableDocumentJson(*document);
  vcompat::BuildOptions options;
  options.sampleRate = 48000.0;
  auto engine = vcompat::buildEngine(*document, report, options);
  if (!engine) return 0;
  ++gBuilt;
  // 128 samples with three notes held, then 128 samples of release: 256 in all.
  const auto render = vcompat::renderCheck(*engine, {48, 60, 67}, 128.0 / 48000.0, 128.0 / 48000.0, 0.8f);
  if (!render.finite && ++gNonFinite <= 5)
    std::fprintf(stderr, "FUZZ_NONFINITE accepted preset rendered non-finite audio at sample %lld\n",
                 render.firstNonFiniteSample);
  return 0;
}

extern "C" void vcompatFuzzSummary() {
  std::printf("fuzz_preset: accepted %llu, built %llu, non-finite renders %llu\n", gAccepted, gBuilt, gNonFinite);
}
