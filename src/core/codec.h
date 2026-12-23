// SPDX-License-Identifier: AGPL-3.0-only
//
// Strict Base64 (RFC 4648 section 4) and SHA-256 (FIPS 180-4), written from the
// specifications for the preset loader.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vcompat {

  enum class Base64Status { Ok, BadLength, BadCharacter, BadPadding, NonCanonical, TooLarge };

  // Canonical Base64 only: length a multiple of 4, alphabet A-Z a-z 0-9 + /,
  // '=' only as the last one or two characters, and unused bits of the last group
  // equal to zero (JUCE's and therefore Vital's encoder always writes this form).
  // For every string this function accepts, JUCE 6.0.5's convertFromBase64 (and
  // the shim's copy of it) produces exactly the same bytes; tests check that.
  // `max_output` bounds the decoded size before anything is allocated.
  Base64Status decodeBase64Strict(const std::string& text, std::vector<std::uint8_t>& out,
                                  size_t max_output);

  // Number of bytes `text` would decode to if it is canonical (no allocation).
  // Returns false if the length or padding is malformed.
  bool base64DecodedSize(const std::string& text, size_t& size);

  const char* base64StatusName(Base64Status status);

  std::string sha256Hex(const void* data, size_t size);

  inline std::string sha256Hex(const std::string& s) { return sha256Hex(s.data(), s.size()); }

} // namespace vcompat
