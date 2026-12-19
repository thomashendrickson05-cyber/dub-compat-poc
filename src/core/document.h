// SPDX-License-Identifier: AGPL-3.0-only
//
// Internal definition of the opaque vcompat::PresetDocument.
#pragma once

#include <string>

#include "json_value.h"
#include "version.h"

namespace vcompat {

  class PresetDocument {
    public:
      json::Value original;   // as read (after strict parsing), never modified
      json::Value loadable;   // after upgrade, 1.x layer and normalization
      Version sourceVersion;
      int tier = 0;
      bool hasSample = false;  // loadable /settings/sample is an object
  };

} // namespace vcompat
