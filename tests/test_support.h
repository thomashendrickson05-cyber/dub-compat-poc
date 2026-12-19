// SPDX-License-Identifier: AGPL-3.0-only
// Minimal test helpers: every CHECK prints file:line and the expression when it
// fails; main() returns the failure count, so CTest sees any failure.
#pragma once

#include <cstdio>
#include <string>

namespace vtest {
  inline int& failures() { static int count = 0; return count; }
  inline int& checks() { static int count = 0; return count; }
} // namespace vtest

#define CHECK(expr)                                                                   \
  do {                                                                                \
    ++vtest::checks();                                                                \
    if (!(expr)) {                                                                    \
      ++vtest::failures();                                                            \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                     \
    }                                                                                 \
  } while (false)

#define CHECK_MSG(expr, msg)                                                          \
  do {                                                                                \
    ++vtest::checks();                                                                \
    if (!(expr)) {                                                                    \
      ++vtest::failures();                                                            \
      std::printf("FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #expr, std::string(msg).c_str()); \
    }                                                                                 \
  } while (false)

#define TEST_SUMMARY(name)                                                            \
  (std::printf("%s: %d checks, %d failures\n", name, vtest::checks(), vtest::failures()), \
   vtest::failures() == 0 ? 0 : 1)
