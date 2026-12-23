// SPDX-License-Identifier: AGPL-3.0-only
#include "version.h"

namespace vcompat {

  bool parseVersion(const std::string& text, Version& out) {
    int parts[3] = { 0, 0, 0 };
    size_t pos = 0;
    for (int part = 0; part < 3; ++part) {
      size_t digits = 0;
      int value = 0;
      while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
        if (++digits > 4)
          return false;
        value = value * 10 + (text[pos] - '0');
        ++pos;
      }
      if (digits == 0)
        return false;
      parts[part] = value;
      if (part < 2) {
        if (pos >= text.size() || text[pos] != '.')
          return false;
        ++pos;
      }
    }
    if (pos != text.size())
      return false;
    out.major = parts[0];
    out.minor = parts[1];
    out.patch = parts[2];
    return true;
  }

  int compareVersions(const Version& a, const Version& b) {
    if (a.major != b.major)
      return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor)
      return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch)
      return a.patch < b.patch ? -1 : 1;
    return 0;
  }

  int compareFeatureVersions(const Version& a, const Version& b) {
    if (a.major != b.major)
      return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor)
      return a.minor < b.minor ? -1 : 1;
    return 0;
  }

  std::string versionString(const Version& v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
  }

} // namespace vcompat
