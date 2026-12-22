// SPDX-License-Identifier: AGPL-3.0-only
//
// Floating-point control register access for tests (P9). The engine host saves the
// host's register, sets flush-to-zero for the engine, and restores the register after
// process(); tests read the register around process() to check that. Same bits as the
// shim's FloatVectorOperations (JUCE 6.0.5):
//   x86-64:  MXCSR, FTZ (bit 15) | DAZ (bit 6) = 0x8040. MXCSR also holds sticky
//            exception flags (bits 0-5), which the host's own arithmetic can set.
//   AArch64: FPCR, FZ (bit 24); FZ flushes denormal inputs and results. FPCR holds
//            no exception flags (those are in FPSR), so a read is not disturbed by
//            arithmetic between the read and process().
// Other targets: VTEST_HAVE_FP_REGISTER is 0 and tests that need the register report
// "not run" (exit 77).
#pragma once

#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#define VTEST_HAVE_FP_REGISTER 1
#define VTEST_FP_REGISTER_NAME "MXCSR"
#elif defined(__aarch64__) || defined(_M_ARM64)
#define VTEST_HAVE_FP_REGISTER 1
#define VTEST_FP_REGISTER_NAME "FPCR"
#else
#define VTEST_HAVE_FP_REGISTER 0
#define VTEST_FP_REGISTER_NAME "none"
#endif

namespace vtest {

#if defined(__x86_64__) || defined(_M_X64)
  inline std::uint64_t readFpRegister() { return _mm_getcsr(); }
  inline void writeFpRegister(std::uint64_t value) { _mm_setcsr(static_cast<unsigned>(value)); }
  constexpr std::uint64_t kFpFlushBits = 0x8040u;  // FTZ | DAZ
  constexpr std::uint64_t kFpStatusFlagBits = 0x3Fu;  // sticky exception flags (set by any arithmetic)
  constexpr std::uint64_t kFpDefault = 0x1F80u;    // all exceptions masked, round to nearest
  // Host states the lifecycle test runs process() under: default, round toward zero,
  // round toward minus infinity.
  constexpr std::uint64_t kFpHostModes[3] = {0x1F80u, 0x1F80u | 0x6000u, 0x1F80u | 0x2000u};
#elif defined(__aarch64__) || defined(_M_ARM64)
  inline std::uint64_t readFpRegister() {
    std::uint64_t value;
    asm volatile("mrs %0, fpcr" : "=r"(value));
    return value;
  }
  inline void writeFpRegister(std::uint64_t value) { asm volatile("msr fpcr, %0" : : "r"(value)); }
  constexpr std::uint64_t kFpFlushBits = std::uint64_t{1} << 24;  // FZ
  constexpr std::uint64_t kFpStatusFlagBits = 0;                   // flags live in FPSR, not FPCR
  constexpr std::uint64_t kFpDefault = 0;                          // round to nearest, no flush
  // RMode (bits 23:22): 0b11 toward zero, 0b10 toward minus infinity.
  constexpr std::uint64_t kFpHostModes[3] = {0, std::uint64_t{3} << 22, std::uint64_t{2} << 22};
#else
  inline std::uint64_t readFpRegister() { return 0; }
  inline void writeFpRegister(std::uint64_t) {}
  constexpr std::uint64_t kFpFlushBits = 0;
  constexpr std::uint64_t kFpStatusFlagBits = 0;
  constexpr std::uint64_t kFpDefault = 0;
  constexpr std::uint64_t kFpHostModes[3] = {0, 0, 0};
#endif

} // namespace vtest

// Forces a floating-point value to be computed before the next statement (an empty asm
// with the value as an in/out operand in a floating-point register). Used before reading
// MXCSR so arithmetic is not scheduled after the read (docs/UB_REPORT.md F42).
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(_M_X64))
#define VTEST_FP_VALUE_BARRIER(value) asm volatile("" : "+x"(value))
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__aarch64__) || defined(_M_ARM64))
#define VTEST_FP_VALUE_BARRIER(value) asm volatile("" : "+w"(value))
#else
#define VTEST_FP_VALUE_BARRIER(value) ((void)(value))
#endif
