// SPDX-License-Identifier: AGPL-3.0-only
#include "vcompat/preset.h"
#include "../test_support.h"
#include <limits>
#include "../fp_register.h"
#if __has_include("JuceHeader.h") || __has_include("sound_engine.h") || __has_include("json/json.h")
#error "private engine headers leaked through vcompat_core"
#endif
int main() {
  using namespace vcompat;
  ImportReport report;
  auto text = defaultDocumentJson();
  auto document = readPreset(reinterpret_cast<const std::uint8_t*>(text.data()), text.size(), report);
  CHECK(document != nullptr); CHECK(report.ok()); CHECK(report.tier == 1);
  CHECK(!originalDocumentJson(*document).empty());
  CHECK(engineControls().size() == 772);
  auto engine = buildEngine(*document, report);
  CHECK(engine != nullptr); CHECK(report.ok());
  CHECK(!dumpEngineState(*engine).empty());
  // renderCheck restores the caller's FP control register exactly (MXCSR or FPCR).
  const auto before = vtest::readFpRegister();
  auto render = renderCheck(*engine, {60, 64, 67}, 0.02, 0.02);
  CHECK(render.finite); CHECK(render.samples == 1920); CHECK(render.peak > 0); CHECK(render.rms > 0);
  CHECK(vtest::readFpRegister() == before);
  CHECK(!renderCheck(*engine, {128}, 0.01, 0.01).finite);
  CHECK(!renderCheck(*engine, {60}, std::numeric_limits<double>::infinity(), 0.01).finite);
  for (double rate : {0.0, 999.0, 384001.0, 48000.5, std::numeric_limits<double>::quiet_NaN()}) {
    ImportReport bad;
    CHECK(buildEngine(*document, bad, {rate}) == nullptr); CHECK(bad.hasCode("build.failed"));
  }
  LoadLimits small; small.maxFileBytes = 1;
  CHECK(readPreset(reinterpret_cast<const std::uint8_t*>(text.data()), text.size(), report, small) == nullptr);
  CHECK(report.hasCode("file.too_large"));
  CHECK(readPreset(nullptr, 1, report) == nullptr); CHECK(report.hasCode("file.invalid_buffer"));
  CHECK(readPreset(nullptr, 0, report) == nullptr); CHECK(report.hasCode("json.syntax"));
  return TEST_SUMMARY("preset public API");
}
