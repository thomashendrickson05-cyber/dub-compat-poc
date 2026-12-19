// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <vector>
#include "json_value.h"
#include "vcompat/import_report.h"
namespace vcompat {
// Out-of-line safe code: callers compiled with fast-math pass raw bytes. No
// floating-point inline/template implementation is shared with the engine half.
bool finiteFloatBuffer(const void* data, size_t count);
long long firstNonFiniteFrame(const void* data, size_t frames, size_t stride, size_t channels);
bool checkUpgradedNumbers(const json::Value& value, const std::string& path, ImportReport& report);
bool validRenderOptions(const std::vector<int>& notes, double seconds, double tail, float velocity);
}
