// SPDX-License-Identifier: AGPL-3.0-only
//
// Finiteness tests that look at the IEEE-754 bit pattern instead of calling
// std::isfinite. Under -ffast-math (-ffinite-math-only) GCC and Clang compile
// std::isfinite to a constant `true` (measured; docs/UB_REPORT.md F4). These
// integer tests are used only in the safe half, without fast-math. Engine code
// must call the out-of-line raw-buffer checks in finite_check.h: optimizers can
// propagate finite-only assumptions into bit tests in a fast-math caller too.
#pragma once

#include <cstdint>
#include <cstring>

namespace vcompat {
namespace bits {

  inline bool isFinite(double value) noexcept {
    std::uint64_t u;
    std::memcpy(&u, &value, sizeof(u));
    return (u & 0x7ff0000000000000ull) != 0x7ff0000000000000ull;
  }

  inline bool isFinite(float value) noexcept {
    std::uint32_t u;
    std::memcpy(&u, &value, sizeof(u));
    return (u & 0x7f800000u) != 0x7f800000u;
  }

  // True if `value` is finite and its magnitude is <= limit (limit must be finite
  // and positive). Magnitude is compared on the absolute bit pattern, which orders
  // finite non-negative doubles the same way as their values.
  inline bool isFiniteWithin(double value, double limit) noexcept {
    if (!isFinite(value))
      return false;
    std::uint64_t u, l;
    std::memcpy(&u, &value, sizeof(u));
    std::memcpy(&l, &limit, sizeof(l));
    u &= 0x7fffffffffffffffull;
    l &= 0x7fffffffffffffffull;
    return u <= l;
  }

  // Finite double that is exactly representable as a float after rounding, i.e.
  // converting it to float does not overflow to infinity. (Vital stores controls
  // as float; a finite double above FLT_MAX would become inf.)
  inline bool fitsFloat(double value) noexcept {
    return isFiniteWithin(value, 3.4028234663852886e38);
  }

} // namespace bits
} // namespace vcompat
