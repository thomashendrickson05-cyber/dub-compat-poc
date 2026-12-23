// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "json_value.h"
#include "vcompat/import_report.h"
namespace vcompat {
void normalize(json::Value& root, ImportReport& report);
}
