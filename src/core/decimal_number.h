// SPDX-License-Identifier: AGPL-3.0-only
// Decimal-to-double conversion for the strict JSON reader (P9 portability).
//
// The reader used std::from_chars for floating-point tokens. Apple's libc++ (Xcode 16.4, and
// LLVM libc++ 18 on Linux) does not provide the floating-point overload, so a second
// implementation based on strtod_l in the "C" locale is used where it is missing. Both are
// correctly rounded (round to nearest, ties to even) and report the same status:
//   Ok          the token is a number and `value` holds the nearest double (subnormals included);
//   OutOfRange  the token's magnitude rounds to infinity, or a non-zero token rounds to zero;
//               `value` is unchanged;
//   Invalid     the token is not one complete decimal number; `value` is unchanged.
// test_decimal_number checks that both implementations agree bit for bit wherever both exist.
#pragma once

#include <cstddef>

#if defined(__has_include)
#if __has_include(<version>)
#include <version>
#endif
#endif
#include <charconv>

#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
#define VCOMPAT_HAVE_FLOAT_FROM_CHARS 1
#else
#define VCOMPAT_HAVE_FLOAT_FROM_CHARS 0
#endif

namespace vcompat {
namespace json {

  enum class DecimalStatus { Ok, OutOfRange, Invalid };

  // [first, last) must be a JSON number token (the reader checks the grammar first); other
  // text is reported as Invalid by both implementations for the cases the tests cover.
  DecimalStatus parseDecimalStrtod(const char* first, const char* last, double& value);
#if VCOMPAT_HAVE_FLOAT_FROM_CHARS
  DecimalStatus parseDecimalFromChars(const char* first, const char* last, double& value);
#endif
  // The one the reader uses: std::from_chars where the library has it, strtod_l otherwise.
  DecimalStatus parseDecimal(const char* first, const char* last, double& value);
  // True when parseDecimal uses std::from_chars (reported by the tests).
  constexpr bool kDecimalUsesFromChars = VCOMPAT_HAVE_FLOAT_FROM_CHARS != 0;

} // namespace json
} // namespace vcompat
