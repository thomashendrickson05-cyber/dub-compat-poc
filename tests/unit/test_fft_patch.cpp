// SPDX-License-Identifier: AGPL-3.0-only
//
// Verification of local patch 0004-fft-thread-safe-kiss (upstream
// src/common/fourier_transform.h, KISS FFT branch) and, on Apple, of upstream's
// unchanged vDSP branch. Compiled two or three times:
//   VCOMPAT_FFT_KISS_FIXED=1  -> test_fft_kiss_fixed     (the Linux default)
//   VCOMPAT_FFT_KISS_FIXED=0  -> test_fft_kiss_upstream  (upstream arithmetic)
//   VCOMPAT_TEST_FFT_VDSP=1   -> test_fft_vdsp           (Apple only, P9: Accelerate vDSP)
// Each result is compared with a double-precision DFT.
//
// This is the numeric part of the handoff's T-FFT. kiss_fixed was defined (P2) as the
// vDSP branch's packing contract, so the vDSP variant is held to the same expectations:
// Nyquist kept in data[N], the caller's upper half untouched by the forward transform.
// The concurrent-use part (T-TSAN, P5) is testConcurrentTransforms, run under
// ThreadSanitizer.

#include "JuceHeader.h"
#include "fourier_transform.h"

#include "../test_support.h"

#include <cmath>
#include <complex>
#include <random>
#include <thread>
#include <vector>

#ifndef VCOMPAT_FFT_KISS_FIXED
#error "VCOMPAT_FFT_KISS_FIXED must be defined"
#endif
#ifndef VCOMPAT_TEST_FFT_VDSP
#define VCOMPAT_TEST_FFT_VDSP 0
#endif
#if VCOMPAT_TEST_FFT_VDSP && (!defined(__APPLE__) || VCOMPAT_FFT_FORCE_KISS)
#error "the vDSP variant needs Apple and VCOMPAT_FFT_FORCE_KISS=0"
#endif
// Backends that keep the Nyquist bin and follow the vDSP packing contract.
#define VCOMPAT_TEST_KEEPS_NYQUIST (VCOMPAT_FFT_KISS_FIXED || VCOMPAT_TEST_FFT_VDSP)

namespace {
  constexpr int kBits = 11;
  constexpr int N = 1 << kBits;
  constexpr float kSentinel = 7.25f;
  const double kTwoPi = 6.283185307179586476925286766559;

  std::vector<std::complex<double>> dft(const std::vector<float>& x) {
    std::vector<std::complex<double>> X(N / 2 + 1);
    for (int k = 0; k <= N / 2; ++k) {
      std::complex<double> sum = 0.0;
      for (int n = 0; n < N; ++n)
        sum += double(x[n]) * std::polar(1.0, -kTwoPi * double((long long)k * n % N) / N);
      X[k] = sum;
    }
    return X;
  }

  // Real inverse of a half spectrum (Im of DC and Nyquist ignored), 1/N scaling.
  std::vector<double> idft(const std::vector<std::complex<double>>& X) {
    std::vector<double> x(N);
    for (int n = 0; n < N; ++n) {
      double sum = X[0].real() + X[N / 2].real() * ((n & 1) ? -1.0 : 1.0);
      for (int k = 1; k < N / 2; ++k)
        sum += 2.0 * (X[k] * std::polar(1.0, kTwoPi * double((long long)k * n % N) / N)).real();
      x[n] = sum / N;
    }
    return x;
  }

  // Runs the forward transform on x, returns the max error (relative to N, the
  // full-scale bin magnitude for |x| <= 1) over bins 0 .. N/2 - 1, and reports the
  // Nyquist value separately. Also checks the packing slots.
  double forwardError(const std::vector<float>& x, float* nyquist_out, bool* upper_untouched) {
    std::vector<float> data(2 * N, kSentinel);
    for (int i = 0; i < N; ++i)
      data[i] = x[i];
    vital::FFT<kBits>::transform()->transformRealForward(data.data());
    std::vector<std::complex<double>> X = dft(x);
    double err = std::abs(data[0] - X[0].real());
    for (int k = 1; k < N / 2; ++k) {
      err = std::max(err, std::abs(data[2 * k] - X[k].real()));
      err = std::max(err, std::abs(data[2 * k + 1] - X[k].imag()));
    }
    CHECK(data[1] == 0.0f);
    CHECK(data[N + 1] == 0.0f);
    *nyquist_out = data[N];
    bool untouched = true;
    for (int i = N + 2; i < 2 * N; ++i)
      untouched = untouched && data[i] == kSentinel;
    *upper_untouched = untouched;
    return err / N;
  }

  void testForward() {
    std::mt19937 rng(2024);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    double worst = 0.0, worst_nyquist = 0.0;
    int nyquist_zeroed = 0, upper_untouched_count = 0;
    const int kFrames = 1000;
    for (int f = 0; f < kFrames; ++f) {
      std::vector<float> x(N);
      for (float& v : x)
        v = dist(rng);
      float nyquist = 0.0f;
      bool untouched = false;
      worst = std::max(worst, forwardError(x, &nyquist, &untouched));
      double expected_nyquist = 0.0;
      for (int n = 0; n < N; ++n)
        expected_nyquist += (n & 1) ? -x[n] : x[n];
      worst_nyquist = std::max(worst_nyquist, std::abs(nyquist - expected_nyquist) / N);
      nyquist_zeroed += nyquist == 0.0f;
      upper_untouched_count += untouched;
    }
    std::printf("forward, %d random frames: max error %.3g (bins 0..N/2-1), %.3g (Nyquist), "
                "Nyquist exactly 0 in %d frames, upper half untouched in %d frames\n",
                kFrames, worst, worst_nyquist, nyquist_zeroed, upper_untouched_count);
    CHECK(worst <= 1e-4);
#if VCOMPAT_TEST_KEEPS_NYQUIST
    CHECK(worst_nyquist <= 1e-4);                 // Nyquist kept
    CHECK(nyquist_zeroed == 0);
    CHECK(upper_untouched_count == kFrames);      // vDSP contract: caller's upper half untouched
#else
    CHECK(nyquist_zeroed == kFrames);             // upstream: Nyquist always overwritten with 0
    CHECK(upper_untouched_count == 0);            // upstream: mirror spectrum written there
#endif

    // Special signals: DC only, Nyquist only, a single bin.
    std::vector<float> dc(N, 1.0f), nyq(N), bin(N);
    for (int n = 0; n < N; ++n) {
      nyq[n] = (n & 1) ? -1.0f : 1.0f;
      bin[n] = static_cast<float>(std::cos(kTwoPi * 5.0 * n / N));
    }
    float nyquist = 0.0f;
    bool untouched = false;
    CHECK(forwardError(dc, &nyquist, &untouched) <= 1e-6);
    CHECK(std::abs(nyquist) <= 1e-3f);
    CHECK(forwardError(nyq, &nyquist, &untouched) <= 1e-6);
#if VCOMPAT_TEST_KEEPS_NYQUIST
    CHECK(std::abs(nyquist - N) <= 1e-3f * N);
#else
    CHECK(nyquist == 0.0f);
    std::printf("upstream KISS: a pure Nyquist signal of amplitude 1 transforms to Nyquist bin 0 (expected %d)\n", N);
#endif
    CHECK(forwardError(bin, &nyquist, &untouched) <= 1e-5);
  }

  void testInverse() {
    std::mt19937 rng(77);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    for (int with_nyquist = 0; with_nyquist <= 1; ++with_nyquist) {
      for (int dirty = 0; dirty <= 1; ++dirty) {
        std::vector<std::complex<double>> X(N / 2 + 1);
        std::vector<float> data(2 * N, 0.0f);
        for (int k = 0; k <= N / 2; ++k) {
          float re = dist(rng), im = (k == 0 || k == N / 2) ? 0.0f : dist(rng);
          if (k == N / 2 && !with_nyquist)
            re = 0.0f;
          X[k] = { re, im };
          if (k < N / 2) {
            data[2 * k] = re;
            data[2 * k + 1] = im;
          }
        }
        data[N] = static_cast<float>(X[N / 2].real());
        if (dirty) {   // values the vDSP branch never reads
          data[1] = 3.0f;
          for (int i = N + 1; i < 2 * N; ++i)
            data[i] = 5.0f;
        }
        std::vector<double> expected = idft(X);
        vital::FFT<kBits>::transform()->transformRealInverse(data.data());
        double err = 0.0, scale = 0.0;
        for (int n = 0; n < N; ++n) {
          err = std::max(err, std::abs(data[n] - expected[n]));
          scale = std::max(scale, std::abs(expected[n]));
        }
        bool upper_zero = true;
        for (int i = N; i < 2 * N; ++i)
          upper_zero = upper_zero && data[i] == 0.0f;
        CHECK(upper_zero);
        std::printf("inverse (nyquist %s, unread slots %s): max error %.3g (signal peak %.3g)\n",
                    with_nyquist ? "set" : "zero", dirty ? "dirty" : "clean", err, scale);
#if VCOMPAT_TEST_KEEPS_NYQUIST
        CHECK(err <= 1e-5 * std::max(1.0, scale));
#else
        if (!with_nyquist && !dirty)
          CHECK(err <= 1e-5 * std::max(1.0, scale));   // upstream matches when Nyquist is 0 and the upper half is clean
        else
          CHECK(err > 1e-4);                            // documented upstream deviation (Nyquist doubled / upper half read)
#endif
      }
    }
  }

  void testRoundTrip() {
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::vector<float> data(2 * N, 0.0f), x(N);
    for (int i = 0; i < N; ++i)
      data[i] = x[i] = dist(rng);
    vital::FourierTransform* t = vital::FFT<kBits>::transform();
    t->transformRealForward(data.data());
#if !VCOMPAT_TEST_KEEPS_NYQUIST
    for (int i = N + 2; i < 2 * N; ++i)   // upstream leaves the mirror spectrum here; callers clear it
      data[i] = 0.0f;
#endif
    t->transformRealInverse(data.data());
    double err = 0.0;
    for (int i = 0; i < N; ++i)
      err = std::max(err, double(std::abs(data[i] - x[i])));
    std::printf("round trip: max error %.3g\n", err);
#if VCOMPAT_TEST_KEEPS_NYQUIST
    CHECK(err <= 1e-5);
#else
    CHECK(err > 1e-4);   // the Nyquist bin is lost by the upstream forward transform
#endif
  }

  void testThreadLocalSingleton() {
    vital::FourierTransform* a = vital::FFT<kBits>::transform();
    vital::FourierTransform* b = vital::FFT<kBits>::transform();
    vital::FourierTransform* other = nullptr;
    std::thread thread([&] { other = vital::FFT<kBits>::transform(); });
    thread.join();
    CHECK(a == b);
#if VCOMPAT_TEST_FFT_VDSP
    // Upstream's vDSP branch keeps one process-wide instance: it holds only a read-only
    // FFTSetup and works in place on the caller's data (no scratch buffer), so sharing it
    // is safe; testConcurrentTransforms checks that (and runs under TSan on macOS).
    CHECK(other == a);
    std::printf("vDSP: one shared FourierTransform per size (no scratch buffer)\n");
#else
    CHECK(other != nullptr && other != a);   // one instance (and scratch buffer) per thread
#endif
  }

  // T-TSAN (P5): two threads transform different random frames through the process's
  // FFT<kBits>::transform() at the same time, many times, and each result must equal
  // bit for bit the same frame transformed alone on the main thread first. Before
  // patch 0004 the KISS branch shared one scratch buffer between threads.
  void testConcurrentTransforms() {
    constexpr int kFramesPerThread = 64, kRepeats = 40;
    std::vector<std::vector<float>> input[2], expected[2];
    for (int t = 0; t < 2; ++t) {
      std::mt19937 rng(900u + static_cast<unsigned>(t));
      std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
      for (int f = 0; f < kFramesPerThread; ++f) {
        std::vector<float> data(2 * N, 0.0f);
        for (int i = 0; i < N; ++i)
          data[i] = dist(rng);
        input[t].push_back(data);
        vital::FFT<kBits>::transform()->transformRealForward(data.data());
        vital::FFT<kBits>::transform()->transformRealInverse(data.data());
        expected[t].push_back(data);
      }
    }
    int mismatches[2] = {0, 0};
    auto worker = [&](int t) {
      for (int r = 0; r < kRepeats; ++r)
        for (int f = 0; f < kFramesPerThread; ++f) {
          std::vector<float> data = input[t][static_cast<size_t>(f)];
          vital::FFT<kBits>::transform()->transformRealForward(data.data());
          vital::FFT<kBits>::transform()->transformRealInverse(data.data());
          if (data != expected[t][static_cast<size_t>(f)]) ++mismatches[t];
        }
    };
    std::thread a(worker, 0), b(worker, 1);
    a.join();
    b.join();
    std::printf("concurrent: 2 threads x %d forward+inverse transforms, mismatches %d and %d\n",
                kFramesPerThread * kRepeats, mismatches[0], mismatches[1]);
    CHECK(mismatches[0] == 0 && mismatches[1] == 0);
  }
} // namespace

int main() {
  testForward();
  testInverse();
  testRoundTrip();
  testThreadLocalSingleton();
  testConcurrentTransforms();
#if VCOMPAT_TEST_FFT_VDSP
  return TEST_SUMMARY("T-FFT (vdsp, upstream Accelerate branch)");
#elif VCOMPAT_TEST_KEEPS_NYQUIST
  return TEST_SUMMARY("patch 0004 (kiss_fixed)");
#else
  return TEST_SUMMARY("patch 0004 (kiss_upstream)");
#endif
}
