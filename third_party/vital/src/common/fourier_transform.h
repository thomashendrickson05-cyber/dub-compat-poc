/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "JuceHeader.h"

namespace vital {
  #if INTEL_IPP

  #include "ipps.h"

  class FourierTransform {
    public:
      FourierTransform(int bits) : size_(1 << bits) {
        int spec_size = 0;
        int spec_buffer_size = 0;
        int buffer_size = 0;
        ippsFFTGetSize_R_32f(bits, IPP_FFT_DIV_INV_BY_N, ippAlgHintNone, &spec_size, &spec_buffer_size, &buffer_size);

        spec_ = std::make_unique<Ipp8u[]>(spec_size);
        spec_buffer_ = std::make_unique<Ipp8u[]>(spec_buffer_size);
        buffer_ = std::make_unique<Ipp8u[]>(buffer_size);

        ippsFFTInit_R_32f(&ipp_specs_, bits, IPP_FFT_DIV_INV_BY_N, ippAlgHintNone, spec_.get(), spec_buffer_.get());
      }

      void transformRealForward(float* data) {
        data[size_] = 0.0f;
        ippsFFTFwd_RToPerm_32f_I((Ipp32f*)data, ipp_specs_, buffer_.get());
        data[size_] = data[1];
        data[size_ + 1] = 0.0f;
        data[1] = 0.0f;
      }

      void transformRealInverse(float* data) {
        data[1] = data[size_];
        ippsFFTInv_PermToR_32f_I((Ipp32f*)data, ipp_specs_, buffer_.get());
        memset(data + size_, 0, size_ * sizeof(float));
      }

    private:
      int size_;
      IppsFFTSpec_R_32f *ipp_specs_;
      std::unique_ptr<Ipp8u[]> spec_;
      std::unique_ptr<Ipp8u[]> spec_buffer_;
      std::unique_ptr<Ipp8u[]> buffer_;

      JUCE_LEAK_DETECTOR(FourierTransform)
  };

  #elif JUCE_MODULE_AVAILABLE_juce_dsp

  class FourierTransform {
    public:
      FourierTransform(int bits) : fft_(bits) { }

      void transformRealForward(float* data) { fft_.performRealOnlyForwardTransform(data, true); }
      void transformRealInverse(float* data) { fft_.performRealOnlyInverseTransform(data); }

    private:
      dsp::FFT fft_;

      JUCE_LEAK_DETECTOR(FourierTransform)
  };

  #elif __APPLE__ && !VCOMPAT_FFT_FORCE_KISS // dub-compat-poc patch 0004: VCOMPAT_FFT_FORCE_KISS selects KISS on Apple
  #define VIMAGE_H
  #include <Accelerate/Accelerate.h>

  class FourierTransform {
    public:
      FourierTransform(vDSP_Length bits) : setup_(vDSP_create_fftsetup(bits, 2)), bits_(bits), size_(1 << bits) { }
      ~FourierTransform() {
        vDSP_destroy_fftsetup(setup_);
      }

      void transformRealForward(float* data) {
        static const float kMult = 0.5f;
        data[size_] = 0.0f;
        DSPSplitComplex split = { data, data + 1 };
        vDSP_fft_zrip(setup_, &split, 2, bits_, kFFTDirection_Forward);
        vDSP_vsmul(data, 1, &kMult, data, 1, size_);

        data[size_] = data[1];
        data[size_ + 1] = 0.0f;
        data[1] = 0.0f;
      }

      void transformRealInverse(float* data) {
        float multiplier = 1.0f / size_;
        DSPSplitComplex split = { data, data + 1 };
        data[1] = data[size_];

        vDSP_fft_zrip(setup_, &split, 2, bits_, kFFTDirection_Inverse);
        vDSP_vsmul(data, 1, &multiplier, data, 1, size_ * 2);
        memset(data + size_, 0, size_ * sizeof(float));
      }

    private:
      FFTSetup setup_;
      vDSP_Length bits_;
      vDSP_Length size_;

      JUCE_LEAK_DETECTOR(FourierTransform)
  };

  #else

  #include "kissfft/kissfft.h"

  // dub-compat-poc patch 0004-fft-thread-safe-kiss:
  //  * The process-wide FFT<bits> singleton below becomes thread_local for this branch,
  //    because buffer_ is mutable scratch shared by every caller (data race when two
  //    loader threads render wavetables at once). Each per-oscillator FourierTransform
  //    still owns its scratch and is only used by its own engine's audio thread.
  //  * With VCOMPAT_FFT_KISS_FIXED=1 the packing matches the vDSP branch's contract:
  //    forward keeps the Nyquist bin in data[size_] (upstream overwrote it with
  //    data[1] = Im(DC) = 0) and leaves data[size_ + 2 .. 2 * size_) untouched;
  //    inverse reads only data[0], data[size_] and bins 1 .. size_ / 2 - 1 (upstream
  //    also read data[size_ + 2 ..) and counted the Nyquist bin twice).
  //    Without it (VCOMPAT_FFT_KISS_FIXED=0) the upstream arithmetic is unchanged.
  #define VCOMPAT_FFT_THREAD_LOCAL_SINGLETON 1

  class FourierTransform {
    public:
      FourierTransform(size_t bits) : bits_(bits), size_(1 << bits), forward_(size_, false), inverse_(size_, true) {
        buffer_ = std::make_unique<std::complex<float>[]>(size_);
  #if VCOMPAT_FFT_KISS_FIXED
        input_ = std::make_unique<std::complex<float>[]>(size_);
  #endif
      }

      ~FourierTransform() { }

  #if VCOMPAT_FFT_KISS_FIXED
      void transformRealForward(float* data) {
        for (size_t i = 0; i < size_; ++i)
          input_[i] = std::complex<float>(data[i], 0.0f);

        forward_.transform(input_.get(), buffer_.get());

        data[0] = buffer_[0].real();
        data[1] = 0.0f;
        for (size_t i = 1; i < size_ / 2; ++i) {
          data[2 * i] = buffer_[i].real();
          data[2 * i + 1] = buffer_[i].imag();
        }
        data[size_] = buffer_[size_ / 2].real();
        data[size_ + 1] = 0.0f;
      }

      void transformRealInverse(float* data) {
        input_[0] = std::complex<float>(data[0], 0.0f);
        input_[size_ / 2] = std::complex<float>(data[size_], 0.0f);
        for (size_t i = 1; i < size_ / 2; ++i) {
          std::complex<float> bin(data[2 * i], data[2 * i + 1]);
          input_[i] = bin;
          input_[size_ - i] = std::conj(bin);
        }

        inverse_.transform(input_.get(), buffer_.get());

        float multiplier = 1.0f / size_;
        for (size_t i = 0; i < size_; ++i)
          data[i] = buffer_[i].real() * multiplier;

        memset(data + size_, 0, size_ * sizeof(float));
      }
  #else
      void transformRealForward(float* data) {
        for (int i = size_ - 1; i >= 0; --i) {
          data[2 * i] = data[i];
          data[2 * i + 1] = 0.0f;
        }

        forward_.transform((std::complex<float>*)data, buffer_.get());

        int num_floats = size_ * 2;
        memcpy(data, buffer_.get(), num_floats * sizeof(float));
        data[size_] = data[1];
        data[size_ + 1] = 0.0f;
        data[1] = 0.0f;
      }

      void transformRealInverse(float* data) {
        data[0] *= 0.5f;
        data[1] = data[size_];
        inverse_.transform((std::complex<float>*)data, buffer_.get());
        int num_floats = size_ * 2;

        float multiplier = 2.0f / size_;
        for (int i = 0; i < size_; ++i)
          data[i] = buffer_[i].real() * multiplier;

        memset(data + size_, 0, size_ * sizeof(float));
      }
  #endif

    private:
      size_t bits_;
      size_t size_;
      std::unique_ptr<std::complex<float>[]> buffer_;
  #if VCOMPAT_FFT_KISS_FIXED
      std::unique_ptr<std::complex<float>[]> input_;
  #endif
      kissfft<float> forward_;
      kissfft<float> inverse_;

      JUCE_LEAK_DETECTOR(FourierTransform)
  };

  #endif

  template <size_t bits>
  class FFT {
    public:
      static FourierTransform* transform() {
  #if VCOMPAT_FFT_THREAD_LOCAL_SINGLETON
        static thread_local FFT<bits> instance; // dub-compat-poc patch 0004: one per thread
  #else
        static FFT<bits> instance;
  #endif
        return &instance.fourier_transform_;
      }

    private:
      FFT() : fourier_transform_(bits) { }

      FourierTransform fourier_transform_;
  };

} // namespace vital
