// SPDX-License-Identifier: AGPL-3.0-only
//
// Strict preset version strings ("MAJOR.MINOR.PATCH", decimal digits only, each part
// at most 4 digits). For strings of this form, compare() orders versions exactly as
// upstream LoadSave::compareVersionStrings does (numeric, part by part), and
// compareFeature() as compareFeatureVersionStrings (MAJOR.MINOR only).
#pragma once

#include <string>

namespace vcompat {

  struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
  };

  bool parseVersion(const std::string& text, Version& out);
  int compareVersions(const Version& a, const Version& b);
  int compareFeatureVersions(const Version& a, const Version& b);
  std::string versionString(const Version& v);

  // The version of the vendored engine (upstream ProjectInfo::versionString).
  constexpr Version kEngineVersion = { 1, 0, 6 };

} // namespace vcompat
