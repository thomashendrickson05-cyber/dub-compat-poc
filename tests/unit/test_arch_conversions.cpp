// SPDX-License-Identifier: AGPL-3.0-only AND GPL-3.0-or-later
//
// T-ARCH unit half (P9): documents, without changing upstream code, how the float-to-integer
// conversions the engine relies on behave on x86-64 and on AArch64 (handoff R3).
//
// 1. Random-phase conversion (synth_oscillator.cpp, patch 0003). Upstream converted a float
//    in [-2^31, 2^31) straight to uint32_t, which is undefined for negative values. The
//    hardware instructions compilers emit for it differ: x86-64 GCC/Clang use cvttss2si into
//    a 64-bit register and keep the low 32 bits (negative values wrap modulo 2^32); AArch64
//    uses fcvtzu, which saturates negative values to 0. Both instructions are executed here
//    directly (inline asm, so the test itself has no undefined behaviour). Patch 0003's
//    conversion (through int64_t) must give the x86-64 result on every architecture.
// 2. vital::utils::toInt / truncToInt (poly_utils.h). Upstream maps them to _mm_cvtps_epi32
//    on SSE2, which rounds to nearest (ties to even) under the default MXCSR, and to
//    vcvtq_s32_f32 on NEON, which truncates toward zero. truncToInt is toInt, so on x86-64
//    "truncation" rounds. 34 upstream call sites outside poly_utils.h use toInt/truncToInt
//    (19 in synth_oscillator.cpp, among them the wavetable frame index, lines 854 and 866),
//    plus utils::trunc in synth_oscillator.cpp:68. floor/ceil/floorToInt/roundToInt are
//    corrected after the conversion and agree on both. The audible effect is measured by the
//    cross-architecture renders (tools/arch), not here.
// 3. Out-of-range toInt (pulse-width warp): x86-64 gives INT_MIN, AArch64 saturates (F45).
// The test prints a table for the evidence logs and checks the architecture's documented
// behaviour; an architecture without one of these instruction sets only prints the
// portable rows.

#include "poly_utils.h"

#include "../test_support.h"

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

namespace {

#if defined(__x86_64__) || defined(_M_X64)
constexpr const char* kArch = "x86-64 (SSE2: cvttss2si, cvtps2dq)";
#elif defined(__aarch64__) || defined(_M_ARM64)
constexpr const char* kArch = "AArch64 (NEON: fcvtzu, fcvtzs)";
#else
constexpr const char* kArch = "other";
#endif

// Patch 0003's conversion, copied from third_party/vital/patches/0003-random-phase-conversion.patch
// (a change to the GPL-3.0-or-later file synth_oscillator.cpp, hence the SPDX line above;
// randomPhaseToUnsigned has internal linkage there, so it cannot be called from here).
std::uint32_t patchedRandomPhase(float value) {
  constexpr float kLimit = 9.0e18f;
  if (!(value > -kLimit && value < kLimit)) return 0;
  return static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
}

// What upstream's `uint32_t p = float_value;` compiles to on this architecture, executed
// as the instruction itself.
bool originalRandomPhase(float value, std::uint32_t* out) {
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(_M_X64))
  long long wide;
  asm("cvttss2si %1, %0" : "=r"(wide) : "x"(value));
  *out = static_cast<std::uint32_t>(static_cast<unsigned long long>(wide));
  return true;
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__aarch64__) || defined(_M_ARM64))
  std::uint32_t r;
  asm("fcvtzu %w0, %s1" : "=r"(r) : "w"(value));
  *out = r;
  return true;
#else
  (void)value;
  (void)out;
  return false;
#endif
}

void testRandomPhase() {
  // random_generator_.next() * random_amount * INT_MAX for next() in [-1, 1), amount in [0, 1].
  const float int_max = static_cast<float>(INT_MAX);
  const float values[] = {0.0f, 0.25f * int_max, 0.9999f * int_max, -0.25f * int_max, -0.5f * int_max,
                          -0.9999f * int_max, -1.0f * int_max, -1.0f, -0.4f, 1.5f};
  int negatives_differ = 0, negatives = 0;
  std::printf("random phase (patch 0003) on %s:\n  %16s %12s %12s %12s\n", kArch, "value", "patched", "original",
              "x86 wrap");
  for (float v : values) {
    const std::uint32_t patched = patchedRandomPhase(v);
    // The x86-64 result, computed portably: truncate to int64, keep the low 32 bits.
    const auto wrap = static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(v)));
    std::uint32_t original = 0;
    const bool measured = originalRandomPhase(v, &original);
    std::printf("  %16.1f %12u %12s %12u\n", static_cast<double>(v), patched,
                measured ? std::to_string(original).c_str() : "n/a", wrap);
    CHECK_MSG(patched == wrap, "patch 0003 gives the x86-64 result on every architecture");
#if defined(__x86_64__) || defined(_M_X64)
    CHECK_MSG(original == wrap, "x86-64: cvttss2si (64-bit) keeps the low 32 bits");
#elif defined(__aarch64__) || defined(_M_ARM64)
    if (v < 0.0f) {
      CHECK_MSG(original == 0u, "AArch64: fcvtzu saturates negative values to 0");
    } else {
      CHECK_MSG(original == wrap, "AArch64: fcvtzu equals truncation for values in range");
    }
#endif
    if (v <= -1.0f) {
      ++negatives;
      negatives_differ += measured && original != patched;
    }
  }
  // Patch 0003 also maps non-finite and huge values (only reachable from unvalidated
  // presets) to phase 0 instead of undefined behaviour.
  CHECK(patchedRandomPhase(std::numeric_limits<float>::quiet_NaN()) == 0u);
  CHECK(patchedRandomPhase(std::numeric_limits<float>::infinity()) == 0u);
  CHECK(patchedRandomPhase(-std::numeric_limits<float>::infinity()) == 0u);
  CHECK(patchedRandomPhase(1.0e19f) == 0u);
  std::printf("  unpatched upstream would differ from x86-64 for %d of %d negative inputs on this architecture\n",
              negatives_differ, negatives);
#if defined(__aarch64__) || defined(_M_ARM64)
  CHECK(negatives_differ == negatives);
#elif defined(__x86_64__) || defined(_M_X64)
  CHECK(negatives_differ == 0);
#endif
}

void testToInt() {
  using vital::poly_float;
  using vital::poly_int;
  const float values[] = {2.5f, 3.5f, 2.7f, -2.7f, -2.5f, 0.49f, -0.5f, 254.6f, 1.0e9f};
  int rounded = 0, truncated = 0;
  std::printf("vital::utils conversions on %s:\n  %12s %8s %10s %8s %8s %10s %10s %8s\n", kArch, "value", "toInt",
              "truncToInt", "trunc", "floor", "floorToInt", "roundToInt", "ceil");
  for (float v : values) {
    const poly_float x(v);
    const auto to_int = static_cast<std::int32_t>(vital::utils::toInt(x)[0]);
    const auto trunc_to_int = static_cast<std::int32_t>(vital::utils::truncToInt(x)[0]);
    const float trunc = vital::utils::trunc(x)[0];
    const float floor = vital::utils::floor(x)[0];
    const auto floor_to_int = static_cast<std::int32_t>(vital::utils::floorToInt(x)[0]);
    const auto round_to_int = static_cast<std::int32_t>(vital::utils::roundToInt(x)[0]);
    const float ceil = vital::utils::ceil(x)[0];
    std::printf("  %12.2f %8d %10d %8.1f %8.1f %10d %10d %8.1f\n", static_cast<double>(v), to_int, trunc_to_int,
                static_cast<double>(trunc), static_cast<double>(floor), floor_to_int, round_to_int,
                static_cast<double>(ceil));
    CHECK(to_int == trunc_to_int);  // upstream: truncToInt is toInt
    // Architecture-independent results (corrected after the conversion).
    CHECK(floor == std::floor(v));
    CHECK(ceil == std::ceil(v));
    CHECK(floor_to_int == static_cast<std::int32_t>(std::floor(v)));
    CHECK(round_to_int == static_cast<std::int32_t>(std::floor(v + 0.5f)));
    rounded += to_int == static_cast<std::int32_t>(std::nearbyint(v));
    truncated += to_int == static_cast<std::int32_t>(std::trunc(v));
#if defined(__x86_64__) || defined(_M_X64)
    CHECK_MSG(to_int == static_cast<std::int32_t>(std::nearbyint(v)), "SSE2 cvtps2dq rounds to nearest even");
#elif defined(__aarch64__) || defined(_M_ARM64)
    CHECK_MSG(to_int == static_cast<std::int32_t>(std::trunc(v)), "NEON vcvtq_s32_f32 truncates toward zero");
#endif
  }
  const int n = static_cast<int>(sizeof(values) / sizeof(values[0]));
  std::printf("  toInt matched round-to-nearest for %d and truncation for %d of %d values\n", rounded, truncated, n);
  // Wavetable frame index (synth_oscillator.cpp:854/866): toInt(clamp(frame, 0, 255)).
  const float frame = 254.6f;
  const auto index = static_cast<std::int32_t>(vital::utils::toInt(poly_float(frame))[0]);
  std::printf("  wavetable frame position %.1f selects frame %d on this architecture (x86-64: 255, AArch64: 254)\n",
              static_cast<double>(frame), index);
#if defined(__x86_64__) || defined(_M_X64)
  CHECK(index == 255);
#elif defined(__aarch64__) || defined(_M_ARM64)
  CHECK(index == 254);
#endif
}

// Out-of-range conversion (P9, T-ARCH finding F45). The pulse-width warp
// (synth_oscillator.cpp pulseWidthPhase/pulseWidthWindow) clamps phase * distortion to
// [INT_MIN, INT_MAX] as floats, but (float)INT_MAX is 2^31, which is outside int32_t. It then
// converts with toInt and mutes the samples whose converted phase equals INT_MIN. SSE2's
// cvtps2dq returns the "integer indefinite" value 0x80000000 (INT_MIN) for 2^31, so on x86-64
// those samples are muted; NEON's fcvtzs saturates to INT_MAX, so on AArch64 they are not.
void testOutOfRange() {
  using vital::poly_float;
  // Explicit casts: the same values upstream gets implicitly (Clang warns about INT_MAX there).
  const float clamped = vital::utils::clamp(poly_float(3.0e9f), static_cast<float>(INT_MIN), static_cast<float>(INT_MAX))[0];
  const auto converted = static_cast<std::int32_t>(vital::utils::toInt(poly_float(clamped))[0]);
  const float window = (poly_float(1.0f) & ~vital::poly_int::equal(vital::utils::toInt(poly_float(clamped)),
                                                                   INT_MIN))[0];
  std::printf("out-of-range: clamp(3e9, INT_MIN, INT_MAX) = %.1f; toInt -> %d; pulse-width window %.1f "
              "(x86-64: -2147483648 and 0.0, AArch64: 2147483647 and 1.0)\n",
              static_cast<double>(clamped), converted, static_cast<double>(window));
  CHECK(clamped == 2147483648.0f);  // (float)INT_MAX rounds up to 2^31
#if defined(__x86_64__) || defined(_M_X64)
  CHECK_MSG(converted == INT_MIN && window == 0.0f, "SSE2: 2^31 converts to INT_MIN, the sample is muted");
#elif defined(__aarch64__) || defined(_M_ARM64)
  CHECK_MSG(converted == INT_MAX && window == 1.0f, "NEON: 2^31 saturates to INT_MAX, the sample is not muted");
#endif
}

} // namespace

int main() {
  testRandomPhase();
  testToInt();
  testOutOfRange();
  return TEST_SUMMARY("T-ARCH conversions");
}
