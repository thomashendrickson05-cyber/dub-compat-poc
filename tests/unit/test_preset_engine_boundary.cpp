// SPDX-License-Identifier: AGPL-3.0-only
// This caller deliberately has the same fast-math flags as the engine wrappers.
#include "json_bridge.h"
#include "finite_check.h"
#include "../test_support.h"
#include <cstring>
int main() {
  using namespace vcompat;
  const char* values[] = {"0", "-0", "1", "-1", "18446744073709551615", "-9223372036854775808", "1.0", "1e20", "true", "null", "[]", "{}", "\"text\""};
  for (const char* text : values) {
    json::Value parsed;
    json::ParseError error;
    CHECK(json::parse(text, std::strlen(text), parsed, error));
    auto bridge = toEngineJson(parsed);
    auto reference = EngineJson::parse(text);
    CHECK(bridge.type() == reference.type());
    CHECK(bridge == reference);
    auto roundTrip = fromEngineJson(bridge);
    CHECK(roundTrip == parsed);
  }
  for (std::uint32_t u : {0x7fc00000u, 0x7f800000u, 0xff800000u}) {
    float data[8] = {};
    std::memcpy(data + 5, &u, 4);
    CHECK(!finiteFloatBuffer(data, 8));
    CHECK(firstNonFiniteFrame(data, 2, 4, 2) == 1);
    CHECK(finiteFloatBuffer(data, 4));
  }
  std::uint64_t nan = 0x7ff8000000000000ull;
  double value;
  std::memcpy(&value, &nan, 8);
  json::Value root = json::Value::object();
  root.set("x", json::Value::number(value));
  ImportReport report;
  CHECK(!checkUpgradedNumbers(root, "", report));
  CHECK(report.hasCode("upgrade.non_finite"));
  CHECK(report.firstError()->jsonPath == "/x");
  return TEST_SUMMARY("fast-math boundary");
}
