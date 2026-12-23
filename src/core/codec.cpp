// SPDX-License-Identifier: AGPL-3.0-only
#include "codec.h"

#include <cstring>

namespace vcompat {

  namespace {
    int base64Value(unsigned char c) {
      if (c >= 'A' && c <= 'Z') return c - 'A';
      if (c >= 'a' && c <= 'z') return c - 'a' + 26;
      if (c >= '0' && c <= '9') return c - '0' + 52;
      if (c == '+') return 62;
      if (c == '/') return 63;
      return -1;
    }
  }

  bool base64DecodedSize(const std::string& text, size_t& size) {
    const size_t n = text.size();
    if (n % 4 != 0)
      return false;
    size_t padding = 0;
    if (n >= 1 && text[n - 1] == '=') ++padding;
    if (n >= 2 && text[n - 2] == '=') ++padding;
    if (padding == 1 && n >= 2 && text[n - 2] == '=')
      return false;
    size = n / 4 * 3 - padding;
    return true;
  }

  Base64Status decodeBase64Strict(const std::string& text, std::vector<std::uint8_t>& out,
                                  size_t max_output) {
    out.clear();
    const size_t n = text.size();
    if (n % 4 != 0)
      return Base64Status::BadLength;
    size_t expected = 0;
    if (!base64DecodedSize(text, expected))
      return Base64Status::BadPadding;
    if (expected > max_output)
      return Base64Status::TooLarge;
    out.reserve(expected);

    for (size_t i = 0; i < n; i += 4) {
      const bool last_group = i + 4 == n;
      int v[4];
      int pad = 0;
      for (int k = 0; k < 4; ++k) {
        unsigned char c = static_cast<unsigned char>(text[i + k]);
        if (c == '=') {
          // Only allowed in the last group, positions 2-3, and padding must run to
          // the end of the group.
          if (!last_group || k < 2)
            return Base64Status::BadPadding;
          v[k] = 0;
          ++pad;
        }
        else {
          if (pad > 0)
            return Base64Status::BadPadding;
          v[k] = base64Value(c);
          if (v[k] < 0)
            return Base64Status::BadCharacter;
        }
      }
      out.push_back(static_cast<std::uint8_t>((v[0] << 2) | (v[1] >> 4)));
      if (pad == 2) {
        if ((v[1] & 0x0F) != 0)
          return Base64Status::NonCanonical;
        break;
      }
      out.push_back(static_cast<std::uint8_t>(((v[1] & 0x0F) << 4) | (v[2] >> 2)));
      if (pad == 1) {
        if ((v[2] & 0x03) != 0)
          return Base64Status::NonCanonical;
        break;
      }
      out.push_back(static_cast<std::uint8_t>(((v[2] & 0x03) << 6) | v[3]));
    }
    return Base64Status::Ok;
  }

  const char* base64StatusName(Base64Status status) {
    switch (status) {
      case Base64Status::Ok: return "ok";
      case Base64Status::BadLength: return "length is not a multiple of 4";
      case Base64Status::BadCharacter: return "character outside the Base64 alphabet";
      case Base64Status::BadPadding: return "misplaced '=' padding";
      case Base64Status::NonCanonical: return "non-zero bits in the final padding group";
      case Base64Status::TooLarge: return "decoded size exceeds the limit";
    }
    return "unknown";
  }

  // ---------------------------------------------------------------- SHA-256
  // FIPS 180-4 section 6.2.

  namespace {
    constexpr std::uint32_t kK[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
    };

    inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void compress(std::uint32_t h[8], const std::uint8_t block[64]) {
      std::uint32_t w[64];
      for (int i = 0; i < 16; ++i) {
        w[i] = (std::uint32_t(block[4 * i]) << 24) | (std::uint32_t(block[4 * i + 1]) << 16) |
               (std::uint32_t(block[4 * i + 2]) << 8) | std::uint32_t(block[4 * i + 3]);
      }
      for (int i = 16; i < 64; ++i) {
        std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
      }
      std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
      for (int i = 0; i < 64; ++i) {
        std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        std::uint32_t ch = (e & f) ^ (~e & g);
        std::uint32_t t1 = hh + s1 + ch + kK[i] + w[i];
        std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        std::uint32_t t2 = s0 + maj;
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
      }
      h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
  }

  std::string sha256Hex(const void* data, size_t size) {
    std::uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                           0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    const std::uint8_t* p = static_cast<const std::uint8_t*>(data);
    size_t remaining = size;
    while (remaining >= 64) {
      compress(h, p);
      p += 64;
      remaining -= 64;
    }
    std::uint8_t block[128] = {};
    std::memcpy(block, p, remaining);
    block[remaining] = 0x80;
    size_t total = remaining + 1 + 8 <= 64 ? 64 : 128;
    std::uint64_t bit_length = static_cast<std::uint64_t>(size) * 8u;
    for (int i = 0; i < 8; ++i)
      block[total - 1 - i] = static_cast<std::uint8_t>(bit_length >> (8 * i));
    compress(h, block);
    if (total == 128)
      compress(h, block + 64);

    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (std::uint32_t word : h) {
      for (int shift = 28; shift >= 0; shift -= 4)
        out += kHex[(word >> shift) & 0xF];
    }
    return out;
  }

} // namespace vcompat
