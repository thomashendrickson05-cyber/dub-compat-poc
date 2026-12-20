// SPDX-License-Identifier: AGPL-3.0-only
// Minimal WAV encoder: stereo (or mono) IEEE 32-bit float, little-endian, with
// a WAVE_FORMAT_IEEE_FLOAT fmt chunk (cbSize 0) and a fact chunk, as required for
// non-PCM data. Pure function: no file access (the caller writes the bytes).
// Samples are stored exactly as given (no normalization, dithering or limiting).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vcompat {

  // channels: one pointer per channel (1 or 2), each `frames` long.
  // Returns false (and sets error) for invalid arguments or a file >= 4 GiB.
  bool encodeWavFloat32(const float* const* channels, int numChannels, std::size_t frames,
                        int sampleRate, std::vector<std::uint8_t>& out, std::string& error);

  // Header facts read back from an encoded file (used by tests and the renderer's
  // self-check). Strict: only the layout encodeWavFloat32 produces is accepted.
  struct WavInfo {
    int formatTag = 0;
    int channels = 0;
    int sampleRate = 0;
    int bitsPerSample = 0;
    std::uint64_t frames = 0;
    std::size_t dataOffset = 0;
  };
  bool inspectWavFloat32(const std::uint8_t* data, std::size_t size, WavInfo& info, std::string& error);

} // namespace vcompat
