// SPDX-License-Identifier: AGPL-3.0-only
// Independent double-length history, including the old masked reset semantics.
// Run the real interpolator against both layouts to compare every result bit.
#include "memory.h"
#include "../test_support.h"
#include <array>
#include <cstring>
#include <vector>

namespace {
using vital::poly_float;
using vital::poly_mask;
template<class Base, int Channels>
struct Probe : Base {
  using Base::Base;
  float* lane(int i) { return this->buffers_[i]; }
  poly_float reference(poly_float delay, std::array<std::vector<float>, Channels>& ref) {
    for (int c = 0; c < Channels; ++c) this->buffers_[c] = ref[c].data();
    auto result = this->get(delay);
    for (int c = 0; c < Channels; ++c) this->buffers_[c] = this->memories_[c].get();
    return result;
  }
};

template<class Base, int Channels>
void check(int request) {
  Probe<Base, Channels> ring(request);
  int n = ring.getSize();
  CHECK(n >= request && n < request * 2);
  CHECK(ring.getMaxPeriod() == n - 3);
  std::array<std::vector<float>, Channels> ref;
  for (auto& r : ref) r.resize(2 * n);
  int offset = 0;
  poly_float feedback(0.0f);
  auto step = [&](poly_float past, int frame) {
    offset = (offset + 1) % n;
    const float x = float(frame % 31 - 15) / 16;
    auto input = poly_float(x, -x, x * 0.25f, -x * 0.5f) + feedback * poly_float(-0.6875f);
    ring.push(input);
    CHECK(ring.getOffset() == unsigned(offset));
    for (int c = 0; c < Channels; ++c)
      ref[c][offset] = ref[c][offset + n] = input[c];
    if (frame % 251 == 0) {
      const int length = frame % 17;
      const unsigned mask = (frame / 251) % 16;
      ring.clearMemory(length, poly_mask(0u-(mask&1), 0u-((mask>>1)&1),
                                        0u-((mask>>2)&1), 0u-((mask>>3)&1)));
      for (int c = 0; c < Channels; ++c) {
        if (!(mask & (1u << c))) continue;
        int k = (offset - length - 3 + 4*n) % n;
        for (;;) {
          ref[c][k] = 0;
          if (k == (offset+3)%n) break;
          k = (k+1)%n;
        }
        for (int i = 0; i < 3; ++i) ref[c][n+i] = 0;
      }
    }
    feedback = ring.get(past);
    auto expected = ring.reference(past, ref);
    CHECK(std::memcmp(&feedback, &expected, sizeof(expected)) == 0);
  };
  for (int i = 0; i < 2*n+16; ++i)
    step(poly_float(2.0f, 2.5f, float(n)-3.25f, float(n)-3.0f), i);
  if (n == 64) {
    // Rate-independent storage. Drive fractional periods across the entire
    // accepted rate domain, including every oversampling reduction boundary.
    for (int rate = 1000; rate <= 384000; ++rate) {
      for (int factor : {1, 2, 4, 8}) {
        int os = factor;
        for (int mult = rate/44100; mult > 1 && os > 1; mult /= 2) os /= 2;
        float d = 2.0f + float((rate*os) % 59000)/1000;
        step(poly_float(d), rate*8+factor);
      }
    }
  }
  Probe<Base, Channels> copy(ring);
  CHECK(copy.getOffset() == ring.getOffset());
  for (int c = 0; c < Channels; ++c) {
    CHECK(!std::memcmp(ring.lane(c), ref[c].data(), (n+3)*sizeof(float)));
    std::vector<float> out(n+1);
    ring.readSamples(out.data(), n+1, 1, c);
    for (int i = 0; i <= n; ++i) CHECK(out[i] == ref[c][(offset+i+n-2)%n]);
    for (int i = 0; i < n+3; ++i) CHECK(copy.lane(c)[i] == 0);
  }
  ring.clearAll();
  for (int c = 0; c < Channels; ++c)
    for (int i = 0; i < n+3; ++i) CHECK(ring.lane(c)[i] == 0);
}
}

int main() {
  for (int n : {8, 13, 64, 25000, 65536, 524288, 1048576}) {
    check<vital::Memory, 4>(n);
    check<vital::StereoMemory, 2>(n);
  }
  return TEST_SUMMARY("ring_storage");
}
