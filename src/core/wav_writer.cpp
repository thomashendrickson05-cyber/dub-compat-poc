// SPDX-License-Identifier: AGPL-3.0-only
#include "wav_writer.h"

#include <cstring>

namespace vcompat {

namespace {
  void put16(std::vector<std::uint8_t>& o, std::uint32_t v) {
    o.push_back(static_cast<std::uint8_t>(v & 0xff));
    o.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
  }
  void put32(std::vector<std::uint8_t>& o, std::uint32_t v) {
    put16(o, v & 0xffff);
    put16(o, v >> 16);
  }
  void putTag(std::vector<std::uint8_t>& o, const char* tag) { o.insert(o.end(), tag, tag + 4); }
  std::uint32_t get16(const std::uint8_t* p) { return p[0] | (static_cast<std::uint32_t>(p[1]) << 8); }
  std::uint32_t get32(const std::uint8_t* p) { return get16(p) | (get16(p + 2) << 16); }
  constexpr std::size_t kHeaderBytes = 12 + (8 + 18) + (8 + 4) + 8;  // RIFF/WAVE, fmt, fact, data header
} // namespace

bool encodeWavFloat32(const float* const* channels, int numChannels, std::size_t frames,
                      int sampleRate, std::vector<std::uint8_t>& out, std::string& error) {
  if (!channels || (numChannels != 1 && numChannels != 2)) {
    error = "channel count must be 1 or 2";
    return false;
  }
  for (int c = 0; c < numChannels; ++c)
    if (!channels[c] && frames) {
      error = "missing channel data";
      return false;
    }
  if (sampleRate < 1 || sampleRate > 384000 * 4) {
    error = "invalid sample rate";
    return false;
  }
  const std::uint64_t blockAlign = 4ull * static_cast<std::uint64_t>(numChannels);
  const std::uint64_t dataBytes = blockAlign * frames;
  if (dataBytes + kHeaderBytes - 8 > 0xffffffffull) {
    error = "WAV data would exceed 4 GiB";
    return false;
  }
  out.clear();
  out.reserve(kHeaderBytes + static_cast<std::size_t>(dataBytes));
  putTag(out, "RIFF");
  put32(out, static_cast<std::uint32_t>(dataBytes + kHeaderBytes - 8));
  putTag(out, "WAVE");
  putTag(out, "fmt ");
  put32(out, 18);
  put16(out, 3);  // WAVE_FORMAT_IEEE_FLOAT
  put16(out, static_cast<std::uint32_t>(numChannels));
  put32(out, static_cast<std::uint32_t>(sampleRate));
  put32(out, static_cast<std::uint32_t>(blockAlign * static_cast<std::uint64_t>(sampleRate)));
  put16(out, static_cast<std::uint32_t>(blockAlign));
  put16(out, 32);
  put16(out, 0);  // cbSize
  putTag(out, "fact");
  put32(out, 4);
  put32(out, static_cast<std::uint32_t>(frames));
  putTag(out, "data");
  put32(out, static_cast<std::uint32_t>(dataBytes));
  for (std::size_t i = 0; i < frames; ++i)
    for (int c = 0; c < numChannels; ++c) {
      std::uint32_t bits;
      std::memcpy(&bits, &channels[c][i], 4);
      put32(out, bits);
    }
  return true;
}

bool inspectWavFloat32(const std::uint8_t* d, std::size_t size, WavInfo& info, std::string& error) {
  info = WavInfo();
  if (!d || size < kHeaderBytes) { error = "file too short"; return false; }
  if (std::memcmp(d, "RIFF", 4) || std::memcmp(d + 8, "WAVE", 4)) { error = "not RIFF/WAVE"; return false; }
  if (get32(d + 4) != size - 8) { error = "RIFF size mismatch"; return false; }
  if (std::memcmp(d + 12, "fmt ", 4) || get32(d + 16) != 18) { error = "unexpected fmt chunk"; return false; }
  info.formatTag = static_cast<int>(get16(d + 20));
  info.channels = static_cast<int>(get16(d + 22));
  info.sampleRate = static_cast<int>(get32(d + 24));
  const std::uint32_t byteRate = get32(d + 28);
  const std::uint32_t blockAlign = get16(d + 32);
  info.bitsPerSample = static_cast<int>(get16(d + 34));
  if (info.formatTag != 3 || info.bitsPerSample != 32 || info.channels < 1 || info.channels > 2 ||
      blockAlign != 4u * static_cast<std::uint32_t>(info.channels) ||
      byteRate != blockAlign * static_cast<std::uint32_t>(info.sampleRate) || get16(d + 36) != 0) {
    error = "not 32-bit IEEE float";
    return false;
  }
  if (std::memcmp(d + 38, "fact", 4) || get32(d + 42) != 4) { error = "missing fact chunk"; return false; }
  const std::uint32_t factFrames = get32(d + 46);
  if (std::memcmp(d + 50, "data", 4)) { error = "missing data chunk"; return false; }
  const std::uint32_t dataBytes = get32(d + 54);
  if (dataBytes != size - kHeaderBytes || dataBytes % blockAlign) { error = "data size mismatch"; return false; }
  info.frames = dataBytes / blockAlign;
  if (info.frames != factFrames) { error = "fact frame count mismatch"; return false; }
  info.dataOffset = kHeaderBytes;
  return true;
}

} // namespace vcompat
