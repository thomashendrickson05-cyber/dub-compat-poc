// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "json_value.h"
#include "json/json.h"
namespace vcompat {
using EngineJson = nlohmann::json;
EngineJson toEngineJson(const json::Value& value);
json::Value fromEngineJson(const EngineJson& value);
}
