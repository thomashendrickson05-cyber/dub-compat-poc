// SPDX-License-Identifier: AGPL-3.0-only
//
// Internal definition of the opaque vcompat::PresetDocument.
#pragma once

#include <string>

#include "json_value.h"
#include "version.h"
#include "vcompat/preset.h"

namespace vcompat {

  struct PresetDocument::Impl {
      json::Value original;   // as read (after strict parsing), never modified
      json::Value loadable;   // after upgrade, 1.x layer and normalization
      Version sourceVersion;
      int tier = 0;
      bool hasSample = false;  // loadable /settings/sample is an object
  };

  struct DocumentAccess {
    static std::unique_ptr<PresetDocument> create() {
      return std::unique_ptr<PresetDocument>(new PresetDocument());
    }
    static PresetDocument::Impl& get(PresetDocument& d) { return *d.impl_; }
    static const PresetDocument::Impl& get(const PresetDocument& d) { return *d.impl_; }
  };

} // namespace vcompat
