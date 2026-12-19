// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "json_value.h"
#include "version.h"
#include "vcompat/import_report.h"
namespace vcompat {
bool upgradeLegacy(json::Value& root, const Version& version, ImportReport& report);
}
