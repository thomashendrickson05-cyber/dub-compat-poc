// SPDX-License-Identifier: AGPL-3.0-only
#include "decimal_number.h"

#include <clocale>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <locale.h>
#include <string>
#if defined(__APPLE__)
#include <xlocale.h>
#endif

namespace vcompat {
namespace json {

  namespace {
    locale_t cLocale() {
      // newlocale is thread-safe; the static is initialised once (C++11 guarantees it).
      static const locale_t locale = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(0));
      return locale;
    }

    // Both implementations first require the characters of a JSON number: a leading '-' or
    // digit and only digits, '-', '+', '.', 'e', 'E' (so neither accepts white space, "inf",
    // "nan" or hexadecimal floats, which std::from_chars or strtod_l would otherwise read).
    bool numberCharacters(const char* first, const char* last) {
      if (!first || last <= first) return false;
      if (!(*first == '-' || (*first >= '0' && *first <= '9'))) return false;
      for (const char* p = first; p < last; ++p) {
        const char c = *p;
        if (!((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E'))
          return false;
      }
      return true;
    }

    // True if the mantissa (the part before any exponent) has a non-zero digit.
    bool hasNonZeroDigit(const char* first, const char* last) {
      for (const char* p = first; p < last; ++p) {
        if (*p == 'e' || *p == 'E') return false;
        if (*p >= '1' && *p <= '9') return true;
      }
      return false;
    }
  } // namespace

  DecimalStatus parseDecimalStrtod(const char* first, const char* last, double& value) {
    if (!numberCharacters(first, last)) return DecimalStatus::Invalid;
    const locale_t locale = cLocale();
    if (locale == static_cast<locale_t>(0)) return DecimalStatus::Invalid;  // fail closed
    const std::size_t length = static_cast<std::size_t>(last - first);
    std::string text(first, length);  // strtod needs a terminated string (loader thread only)
    char* end = nullptr;
    const double parsed = strtod_l(text.c_str(), &end, locale);
    if (end != text.c_str() + length) return DecimalStatus::Invalid;
    // Status from the value, not errno (whether underflow sets ERANGE is implementation-
    // defined): infinity means overflow; zero from a non-zero mantissa means underflow.
    if (std::isinf(parsed)) return DecimalStatus::OutOfRange;
    if (parsed == 0.0 && hasNonZeroDigit(first, last)) return DecimalStatus::OutOfRange;
    value = parsed;
    return DecimalStatus::Ok;
  }

#if VCOMPAT_HAVE_FLOAT_FROM_CHARS
  DecimalStatus parseDecimalFromChars(const char* first, const char* last, double& value) {
    if (!numberCharacters(first, last)) return DecimalStatus::Invalid;
    double parsed = 0.0;
    const std::from_chars_result r = std::from_chars(first, last, parsed, std::chars_format::general);
    if (r.ec == std::errc::result_out_of_range) return DecimalStatus::OutOfRange;
    if (r.ec != std::errc() || r.ptr != last) return DecimalStatus::Invalid;
    value = parsed;
    return DecimalStatus::Ok;
  }
#endif

  DecimalStatus parseDecimal(const char* first, const char* last, double& value) {
#if VCOMPAT_HAVE_FLOAT_FROM_CHARS
    return parseDecimalFromChars(first, last, value);
#else
    return parseDecimalStrtod(first, last, value);
#endif
  }

} // namespace json
} // namespace vcompat
