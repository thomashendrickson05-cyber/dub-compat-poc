// SPDX-License-Identifier: AGPL-3.0-only
// T-VALIDATE support (P9 portability): the strict JSON reader's decimal conversion.
//
// Apple's libc++ has no floating-point std::from_chars, so the reader uses strtod_l in the "C"
// locale there (src/core/decimal_number.cpp). This test checks:
//  1. a table of edge cases against expected bit patterns computed independently (Python's
//     correctly rounded float(); recheck with: python3 -I tools/scripts/check_decimal_table.py),
//     on every platform and for every implementation present;
//  2. round trips: random finite doubles printed with %.17g and with std::to_chars parse back
//     to the same bits;
//  3. where std::from_chars exists (libstdc++): both implementations agree bit for bit and in
//     status on random decimal tokens and on the exact decimal expansions of midpoints between
//     adjacent doubles (the round-half-even cases), when long double can hold those midpoints.
#include "decimal_number.h"
#include "../test_support.h"

#include <cfloat>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>

namespace {

using vcompat::json::DecimalStatus;

std::uint64_t bitsOf(double d) {
  std::uint64_t b;
  std::memcpy(&b, &d, sizeof b);
  return b;
}
double fromBits(std::uint64_t b) {
  double d;
  std::memcpy(&d, &b, sizeof d);
  return d;
}

using ParseFn = DecimalStatus (*)(const char*, const char*, double&);

struct Impl { const char* name; ParseFn fn; };
const Impl kImpls[] = {
    {"parseDecimal", &vcompat::json::parseDecimal},
    {"strtod_l", &vcompat::json::parseDecimalStrtod},
#if VCOMPAT_HAVE_FLOAT_FROM_CHARS
    {"from_chars", &vcompat::json::parseDecimalFromChars},
#endif
};

void testTable() {
  struct Row { const char* text; int status; std::uint64_t bits; };
  const Row rows[] = {
      {"0", 0, 0x0000000000000000ull},
      {"-0", 0, 0x8000000000000000ull},
      {"0.0", 0, 0x0000000000000000ull},
      {"-0.0", 0, 0x8000000000000000ull},
      {"1", 0, 0x3ff0000000000000ull},
      {"-1", 0, 0xbff0000000000000ull},
      {"0.1", 0, 0x3fb999999999999aull},
      {"123.456", 0, 0x405edd2f1a9fbe77ull},
      {"1e-310", 0, 0x000012688b70e62bull},
      {"-1e-310", 0, 0x800012688b70e62bull},
      {"4.9e-324", 0, 0x0000000000000001ull},
      {"5e-324", 0, 0x0000000000000001ull},
      {"2e-324", 1, 0x0000000000000000ull},
      {"3e-324", 0, 0x0000000000000001ull},
      {"2.4703282292062328e-324", 0, 0x0000000000000001ull},
      {"2.4703282292062327e-324", 1, 0x0000000000000000ull},
      {"1e-400", 1, 0x0000000000000000ull},
      {"-1e-400", 1, 0x0000000000000000ull},
      {"0e999999", 0, 0x0000000000000000ull},
      {"0.000e-400", 0, 0x0000000000000000ull},
      {"1e-320", 0, 0x00000000000007e8ull},
      {"2.2250738585072011e-308", 0, 0x000fffffffffffffull},
      {"2.2250738585072014e-308", 0, 0x0010000000000000ull},
      {"2.2250738585072012e-308", 0, 0x0010000000000000ull},
      {"1.7976931348623157e308", 0, 0x7fefffffffffffffull},
      {"1.7976931348623158e308", 0, 0x7fefffffffffffffull},
      {"1.7976931348623159e308", 1, 0x0000000000000000ull},
      {"-1.7976931348623159e308", 1, 0x0000000000000000ull},
      {"1e309", 1, 0x0000000000000000ull},
      {"9007199254740993", 0, 0x4340000000000000ull},
      {"9007199254740992.5", 0, 0x4340000000000000ull},
      {"9007199254740993.0000000000000000001", 0, 0x4340000000000001ull},
      {"18446744073709551616", 0, 0x43f0000000000000ull},
      {"1e23", 0, 0x44b52d02c7e14af6ull},
      {"8.98846567431158e307", 0, 0x7fe0000000000000ull},
      {"0.30000000000000004", 0, 0x3fd3333333333334ull},
      {"1E5", 0, 0x40f86a0000000000ull},
      {"1e+5", 0, 0x40f86a0000000000ull},
      {"1.5e-5", 0, 0x3eef75104d551d69ull},
      {"123456789012345678901234567890e-30", 0, 0x3fbf9add3746f65full},
      {"7.2057594037927933e16", 0, 0x4370000000000000ull},
      {"5e-1", 0, 0x3fe0000000000000ull},
      {"-2.5e-3", 0, 0xbf647ae147ae147bull},
  };
  int checked = 0;
  for (const Impl& impl : kImpls) {
    for (const Row& row : rows) {
      double value = 12345.0;
      const DecimalStatus st = impl.fn(row.text, row.text + std::strlen(row.text), value);
      const DecimalStatus want = row.status == 0 ? DecimalStatus::Ok : DecimalStatus::OutOfRange;
      const bool ok = st == want && (row.status != 0 ? value == 12345.0 : bitsOf(value) == row.bits);
      if (!ok)
        std::printf("  %s(\"%s\"): status %d value %a, expected status %d bits 0x%016llx\n", impl.name, row.text,
                    static_cast<int>(st), value, row.status, static_cast<unsigned long long>(row.bits));
      CHECK(ok);
      ++checked;
    }
    // Text that is not one complete number is rejected without touching the value.
    const char* bad[] = {"", "-", "1.2.3", "1e", "abc", " 1", "1 ", "inf", "nan", "0x10"};
    for (const char* b : bad) {
      double value = 7.0;
      const DecimalStatus st = impl.fn(b, b + std::strlen(b), value);
      CHECK(st == DecimalStatus::Invalid && value == 7.0);
    }
  }
  std::printf("edge-case table: %d rows x %d implementations checked\n", checked / static_cast<int>(sizeof kImpls / sizeof kImpls[0]),
              static_cast<int>(sizeof kImpls / sizeof kImpls[0]));
}

double randomFinite(std::mt19937_64& rng) {
  for (;;) {
    const double d = fromBits(rng());
    if (std::isfinite(d)) return d;
  }
}

void testRoundTrip() {
  std::mt19937_64 rng(20261222);
  int failures = 0;
  const int n = 200000;
  for (int i = 0; i < n; ++i) {
    const double d = randomFinite(rng);
    char a[64], b[64];
    const int la = std::snprintf(a, sizeof a, "%.17g", d);
    const std::to_chars_result r = std::to_chars(b, b + sizeof b, d);
    const char* texts[2] = {a, b};
    const char* ends[2] = {a + la, r.ptr};
    for (int k = 0; k < 2; ++k) {
      for (const Impl& impl : kImpls) {
        double back = 0.0;
        const DecimalStatus st = impl.fn(texts[k], ends[k], back);
        if (st != DecimalStatus::Ok || bitsOf(back) != bitsOf(d)) {
          if (failures < 5)
            std::printf("  round trip %s(\"%.*s\") -> %a, expected %a\n", impl.name,
                        static_cast<int>(ends[k] - texts[k]), texts[k], back, d);
          ++failures;
        }
      }
    }
  }
  std::printf("round trips: %d random doubles x 2 formats, %d failures\n", n, failures);
  CHECK(failures == 0);
}

#if VCOMPAT_HAVE_FLOAT_FROM_CHARS
bool agree(const std::string& t, int& differ) {
  double a = 1.0, b = 1.0;
  const DecimalStatus sa = vcompat::json::parseDecimalFromChars(t.data(), t.data() + t.size(), a);
  const DecimalStatus sb = vcompat::json::parseDecimalStrtod(t.data(), t.data() + t.size(), b);
  const bool same = sa == sb && bitsOf(a) == bitsOf(b);
  if (!same && differ++ < 5)
    std::printf("  disagree on \"%s\": from_chars %d %a, strtod_l %d %a\n", t.size() < 120 ? t.c_str() : "(long)",
                static_cast<int>(sa), a, static_cast<int>(sb), b);
  return same;
}

void testAgreement() {
  std::mt19937_64 rng(31415926);
  int differ = 0;
  int tokens = 0;
  // Random decimal tokens: 1-30 digits, optional point, exponent -420..420.
  for (int i = 0; i < 300000; ++i, ++tokens) {
    std::string t;
    if (rng() & 1) t += '-';
    const int digits = 1 + static_cast<int>(rng() % 30);
    const int point = static_cast<int>(rng() % (digits + 1));
    for (int d = 0; d < digits; ++d) {
      if (d == point && d > 0) t += '.';
      t += static_cast<char>('0' + rng() % 10);
    }
    const int e = static_cast<int>(rng() % 841) - 420;
    t += 'e';
    t += std::to_string(e);
    agree(t, differ);
  }
  int midpoints = 0;
#if LDBL_MANT_DIG >= 54 && LDBL_MAX_EXP >= DBL_MAX_EXP
  // Exact decimal expansions of the midpoint between a double and the next one (ties: the
  // correctly rounded result is the one with an even last bit), and the same text with its
  // last significant digit nudged up or down (just above or below the tie).
  for (int i = 0; i < 20000; ++i) {
    double x = std::fabs(randomFinite(rng));
    if (i % 4 == 0) x = fromBits(rng() % 0x0010000000000000ull);  // subnormal range
    const double y = std::nextafter(x, INFINITY);
    if (!std::isfinite(y)) continue;
    const long double m = (static_cast<long double>(x) + static_cast<long double>(y)) / 2.0L;
    char buffer[1300];
    std::snprintf(buffer, sizeof buffer, "%.1100Le", m);
    std::string t(buffer);
    const std::size_t epos = t.find('e');
    std::string mant = t.substr(0, epos), exp = t.substr(epos);
    while (mant.size() > 2 && mant.back() == '0') mant.pop_back();
    agree(mant + exp, differ);
    ++midpoints;
    std::string up = mant + "1" + exp;
    agree(up, differ);
    if (mant.size() > 3 && mant.back() != '.') {
      std::string down = mant;
      char& c = down.back();
      if (c > '0') { --c; down += "9999"; agree(down + exp, differ); }
    }
  }
#endif
  std::printf("from_chars vs strtod_l: %d random tokens and %d midpoints (each also nudged), %d disagreements\n",
              tokens, midpoints, differ);
  CHECK(differ == 0);
}
#endif

} // namespace

int main() {
  std::printf("parseDecimal uses %s on this platform\n",
              vcompat::json::kDecimalUsesFromChars ? "std::from_chars" : "strtod_l (\"C\" locale)");
  testTable();
  testRoundTrip();
#if VCOMPAT_HAVE_FLOAT_FROM_CHARS
  testAgreement();
#else
  std::printf("from_chars vs strtod_l: not run (this library has no floating-point std::from_chars)\n");
#endif
  return TEST_SUMMARY("decimal conversion");
}
