// SPDX-License-Identifier: AGPL-3.0-only AND ISC
//
// dub-compat-poc: out-of-line parts of the JUCE-free stand-in (compat/shim/JuceHeader.h).
//
// This file contains code ADAPTED FROM JUCE 6.0.5 (as bundled in Vital at commit
// 636ca0ef517a4db087a6a08a6a8a5e704e21f836), modules juce_core and juce_audio_basics,
// which are licensed under the ISC licence. Adapted parts are marked "Adapted from
// JUCE 6.0.5" below; the closest adaptation is Base64 (juce_Base64.cpp), whose
// structure, branch order and identifiers follow JUCE's. JUCE's copyright and
// permission notice, reproduced verbatim as the ISC licence requires:
//
//     ==============================================================================
//
//      This file is part of the JUCE library.
//      Copyright (c) 2020 - Raw Material Software Limited
//
//      JUCE is an open source library subject to commercial or open-source
//      licensing.
//
//      The code included in this file is provided under the terms of the ISC license
//      http://www.isc.org/downloads/software-support-policy/isc-license. Permission
//      To use, copy, modify, and/or distribute this software for any purpose with or
//      without fee is hereby granted provided that the above copyright notice and
//      this permission notice appear in all copies.
//
//      JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
//      EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
//      DISCLAIMED.
//
//     ==============================================================================
//
// The adaptations and the rest of this file are distributed as part of this project
// under AGPL-3.0-only (see LICENSE); the ISC notice above continues to apply to the
// adapted JUCE material. See THIRD_PARTY_LICENSES.md and compat/shim/NOTICE-JUCE-ISC.txt.
#include "JuceHeader.h"

#include <clocale>
#include <cstdlib>
#include <limits>
#include <locale>
#include <sstream>
#if defined(__APPLE__)
#include <xlocale.h>
#elif !defined(_WIN32)
#include <locale.h>
#endif

#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64) || defined(_M_AMD64)
#include <xmmintrin.h>
#define VCOMPAT_SHIM_X86 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#define VCOMPAT_SHIM_AARCH64 1
#endif

namespace vcompat_shim {

  namespace {
    // Adapted from JUCE 6.0.5 CharacterFunctions::isWhitespace (char).
    bool isWhitespace(char c) noexcept {
      return c == ' ' || (c >= 9 && c <= 13);
    }

    char asciiLower(char c) noexcept {
      return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }

    bool equalAt(const std::string& text, size_t pos, const std::string& sub, bool ignoreCase) noexcept {
      for (size_t i = 0; i < sub.size(); ++i) {
        char a = text[pos + i], b = sub[i];
        if (ignoreCase ? asciiLower(a) != asciiLower(b) : a != b)
          return false;
      }
      return true;
    }
  } // namespace

  // ---------------------------------------------------------------- String

  String String::trim() const {
    size_t start = 0, end = text_.size();
    while (start < end && isWhitespace(text_[start]))
      ++start;
    while (end > start && isWhitespace(text_[end - 1]))
      --end;
    return String(text_.substr(start, end - start));
  }

  String String::toLowerCase() const {
    // JUCE lower-cases every Unicode letter; only ASCII letters are changed here.
    std::string lowered = text_;
    for (char& c : lowered)
      c = asciiLower(c);
    return String(std::move(lowered));
  }

  int String::getIntValue() const noexcept {
    // JUCE 6.0.5 String::getIntValue is CharPointer_UTF8::getIntValue32, which is
    // atoi(data) (juce_CharPointer_UTF8.h); JUCE 8.0.6 is the same. atoi is undefined in
    // standard C when the value does not fit in an int, so this uses what glibc and Apple's
    // libc define atoi as, (int) strtol(text, nullptr, 10); with Windows' 32-bit long,
    // strtol saturates to INT_MAX/INT_MIN, which is what the Microsoft atoi returns. Before
    // P7 this was a hand-written loop that rejected a leading '+'; the real-JUCE reference
    // vectors found the difference (docs/UB_REPORT.md F29).
    return static_cast<int>(std::strtol(text_.c_str(), nullptr, 10));
  }

  double String::getDoubleValue() const {
    // Adapted from JUCE 6.0.5 CharacterFunctions::readDoubleValue (juce_CharacterFunctions.h),
    // the non-MinGW branch, which Vital 1.0.6 used on every platform it shipped for: skip
    // whitespace; copy an optional '-'; "nan"/"inf" (any case) give quiet NaN and +infinity
    // (JUCE 6.0.5 returns +infinity for "-inf" too); copy at most 18 significant digits,
    // dropping leading zeros before the decimal point and counting further integer digits
    // as extra exponent; then an exponent, only if a significant digit was seen, with a
    // magnitude above 308 giving NaN; finally strtod in the "C" locale. The buffer, the
    // exponent writer and the platform calls follow JUCE. Difference from JUCE: the
    // exponent accumulator saturates instead of overflowing int (undefined behaviour in
    // JUCE); every saturated value is far above 308, so the result is still NaN, or the
    // same strtod input on the extra-exponent path.
    constexpr int maxSignificantDigits = 17 + 1;  // an additional digit for rounding
    constexpr int saturation = 100000000;
    std::string buffer;
    size_t i = 0;
    const size_t n = text_.size();
    auto at = [&](size_t k) -> char { return k < n ? text_[k] : '\0'; };
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    while (isWhitespace(at(i)))
      ++i;
    char c = at(i);
    if (c == '-' || c == '+') {
      if (c == '-')
        buffer += '-';
      c = at(++i);
    }
    if ((c == 'n' || c == 'N') && (at(i + 1) == 'a' || at(i + 1) == 'A') && (at(i + 2) == 'n' || at(i + 2) == 'N'))
      return std::numeric_limits<double>::quiet_NaN();
    if ((c == 'i' || c == 'I') && (at(i + 1) == 'n' || at(i + 1) == 'N') && (at(i + 2) == 'f' || at(i + 2) == 'F'))
      return std::numeric_limits<double>::infinity();

    int numSigFigs = 0;
    bool decimalPointFound = false;
    int extraExponent = 0;
    for (;;) {
      if (isDigit(at(i))) {
        const int digit = at(i++) - '0';
        if (decimalPointFound) {
          if (numSigFigs >= maxSignificantDigits)
            continue;
        } else {
          if (numSigFigs >= maxSignificantDigits) {
            if (extraExponent < saturation)
              ++extraExponent;
            continue;
          }
          if (numSigFigs == 0 && digit == 0)
            continue;
        }
        buffer += static_cast<char>('0' + digit);
        numSigFigs++;
      } else if (!decimalPointFound && at(i) == '.') {
        ++i;
        buffer += '.';
        decimalPointFound = true;
      } else {
        break;
      }
    }

    // JUCE writes the hundreds digit as exponent / 100 even when it exceeds 9 (a character
    // after '9', where strtod stops); kept as is.
    auto writeExponentDigits = [&buffer](int exponent) {
      int exponentDivisor = 100;
      while (exponentDivisor > 1) {
        const int digit = exponent / exponentDivisor;
        buffer += static_cast<char>('0' + digit);
        exponent -= digit * exponentDivisor;
        exponentDivisor /= 10;
      }
      buffer += static_cast<char>('0' + exponent);
    };

    c = at(i);
    if ((c == 'e' || c == 'E') && numSigFigs > 0) {
      buffer += 'e';
      bool parsedExponentIsPositive = true;
      c = at(++i);
      if (c == '-' || c == '+') {
        parsedExponentIsPositive = c == '+';
        ++i;
      }
      int exponent = 0;
      while (isDigit(at(i))) {
        const int digit = at(i++) - '0';
        if ((digit != 0 || exponent != 0) && exponent < saturation)
          exponent = exponent * 10 + digit;
      }
      exponent = extraExponent + (parsedExponentIsPositive ? exponent : -exponent);
      if (exponent < 0)
        buffer += '-';
      exponent = std::abs(exponent);
      if (exponent > std::numeric_limits<double>::max_exponent10)
        return std::numeric_limits<double>::quiet_NaN();
      writeExponentDigits(exponent);
    } else if (extraExponent > 0) {
      buffer += 'e';
      writeExponentDigits(extraExponent);
    }

#if defined(_WIN32)
    static _locale_t locale = _create_locale(LC_ALL, "C");
    return _strtod_l(buffer.c_str(), nullptr, locale);
#else
    static locale_t locale = newlocale(LC_ALL_MASK, "C", nullptr);
    return strtod_l(buffer.c_str(), nullptr, locale);
#endif
  }

  bool String::containsOnly(const String& chars) const noexcept {
    for (char c : text_) {
      if (chars.text_.find(c) == std::string::npos)
        return false;
    }
    return true;
  }

  int String::indexOf(const String& sub, bool ignoreCase) const noexcept {
    const std::string& s = sub.text_;
    if (s.size() > text_.size())
      return -1;
    for (size_t pos = 0; pos + s.size() <= text_.size(); ++pos) {
      if (equalAt(text_, pos, s, ignoreCase))
        return static_cast<int>(pos);
    }
    return -1;
  }

  int String::lastIndexOf(const String& sub, bool ignoreCase) const noexcept {
    const std::string& s = sub.text_;
    if (s.empty() || s.size() > text_.size())
      return -1;  // JUCE's lastIndexOf returns -1 for an empty substring
    for (size_t pos = text_.size() - s.size() + 1; pos-- > 0;) {
      if (equalAt(text_, pos, s, ignoreCase))
        return static_cast<int>(pos);
    }
    return -1;
  }

  String String::upToFirstOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const {
    int i = indexOf(sub, ignoreCase);
    if (i < 0)
      return *this;
    return substring(0, includeSubString ? i + sub.length() : i);
  }

  String String::upToLastOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const {
    int i = lastIndexOf(sub, ignoreCase);
    if (i < 0)
      return *this;
    return substring(0, includeSubString ? i + sub.length() : i);
  }

  String String::fromFirstOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const {
    int i = indexOf(sub, ignoreCase);
    if (i < 0)
      return String();
    return substring(includeSubString ? i : i + sub.length());
  }

  String String::fromLastOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const {
    int i = lastIndexOf(sub, ignoreCase);
    if (i < 0)
      return *this;
    return substring(includeSubString ? i : i + sub.length());
  }

  String String::substring(int start) const {
    if (start <= 0)
      return *this;
    if (static_cast<size_t>(start) >= text_.size())
      return String();
    return String(text_.substr(static_cast<size_t>(start)));
  }

  String String::substring(int start, int end) const {
    if (start < 0)
      start = 0;
    if (end <= start)
      return String();
    if (static_cast<size_t>(start) >= text_.size())
      return String();
    size_t stop = std::min(static_cast<size_t>(end), text_.size());
    return String(text_.substr(static_cast<size_t>(start), stop - static_cast<size_t>(start)));
  }

  String String::removeCharacters(const String& charactersToRemove) const {
    std::string kept;
    kept.reserve(text_.size());
    for (char c : text_) {
      if (charactersToRemove.text_.find(c) == std::string::npos)
        kept += c;
    }
    return String(std::move(kept));
  }

  // ----------------------------------------------------------- StringArray

  int StringArray::addTokens(const String& text, bool preserveQuotedStrings) {
    return addTokens(text, String(" \n\r\t"), String(preserveQuotedStrings ? "\"" : ""));
  }

  int StringArray::addTokens(const String& text, const String& breakCharacters, const String& quoteCharacters) {
    // Adapted from JUCE 6.0.5 StringArray::addTokens + CharacterFunctions::findEndOfToken.
    const std::string& in = text.toStdString();
    const std::string& breaks = breakCharacters.toStdString();
    const std::string& quotes = quoteCharacters.toStdString();
    if (in.empty())
      return 0;
    int num = 0;
    size_t start = 0;
    for (;;) {
      char currentQuote = 0;
      size_t end = start;
      for (; end < in.size(); ++end) {
        char c = in[end];
        if (currentQuote == 0 && breaks.find(c) != std::string::npos)
          break;
        if (quotes.find(c) != std::string::npos) {
          if (currentQuote == 0)
            currentQuote = c;
          else if (currentQuote == c)
            currentQuote = 0;
        }
      }
      strings_.push_back(String(in.substr(start, end - start)));
      ++num;
      if (end >= in.size())
        break;
      start = end + 1;
    }
    return num;
  }

  String StringArray::operator[](int index) const {
    if (index < 0 || index >= size())
      return String();
    return strings_[static_cast<size_t>(index)];
  }

  // ------------------------------------------------------------------ File

  String File::getFileExtension() const {
    const std::string& p = path_.toStdString();
    size_t dot = p.rfind('.');
    size_t slash = p.rfind('/');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
      return String(p.substr(dot));
    return String();
  }

  String File::getFileNameWithoutExtension() const {
    const std::string& p = path_.toStdString();
    size_t slash = p.rfind('/');
    size_t nameStart = slash == std::string::npos ? 0 : slash + 1;
    size_t dot = p.rfind('.');
    if (dot != std::string::npos && dot > nameStart)
      return String(p.substr(nameStart, dot - nameStart));
    return String(p.substr(nameStart));
  }

  // ---------------------------------------------------- MemoryOutputStream

  bool MemoryOutputStream::write(const void* data, size_t numBytes) {
    if (numBytes == 0)
      return true;
    if (size_ + numBytes > storage_.size())
      storage_.resize(size_ + numBytes, 0);
    std::memcpy(storage_.data() + size_, data, numBytes);
    size_ += numBytes;
    return true;
  }

  // ---------------------------------------------------------------- Base64

  bool Base64::convertFromBase64(MemoryOutputStream& binaryOutput, const String& base64TextInput) {
    // Adapted from JUCE 6.0.5 Base64::convertFromBase64 (juce_Base64.cpp). The text ends
    // at the first NUL, as a C string does in JUCE.
    const std::string& s = base64TextInput.toStdString();
    const size_t n = s.size();
    size_t pos = 0;
    auto atEnd = [&](size_t k) { return k >= n || s[k] == '\0'; };

    while (!atEnd(pos)) {
      uint8_t data[4];
      for (int i = 0; i < 4; ++i) {
        uint32_t c = atEnd(pos) ? 0u : static_cast<unsigned char>(s[pos]);
        ++pos;
        if (c >= 'A' && c <= 'Z')         c -= 'A';
        else if (c >= 'a' && c <= 'z')    c = c - 'a' + 26;
        else if (c >= '0' && c <= '9')    c = c - '0' + 52;
        else if (c == '+')                c = 62;
        else if (c == '/')                c = 63;
        else if (c == '=')                { c = 64; if (i <= 1) return false; }
        else                              return false;
        data[i] = static_cast<uint8_t>(c);
      }

      binaryOutput.writeByte(static_cast<char>((data[0] << 2) | (data[1] >> 4)));
      if (data[2] < 64) {
        binaryOutput.writeByte(static_cast<char>((data[1] << 4) | (data[2] >> 2)));
        if (data[3] < 64)
          binaryOutput.writeByte(static_cast<char>((data[2] << 6) | data[3]));
      }
    }
    return true;
  }

  // Adapted from JUCE 6.0.5 Base64::convertToBase64 / toBase64 (juce_Base64.cpp).
  String Base64::toBase64(const void* sourceData, size_t sourceDataSize) {
    static const char lookup[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const uint8_t* source = static_cast<const uint8_t*>(sourceData);
    std::string out;
    out.reserve((sourceDataSize + 2) / 3 * 4);
    while (sourceDataSize > 0) {
      uint8_t byte0 = *source++;
      out += lookup[(byte0 & 0xfcu) >> 2];
      uint32_t bits = (byte0 & 0x03u) << 4;
      if (sourceDataSize > 1) {
        uint8_t byte1 = *source++;
        out += lookup[bits | ((byte1 & 0xf0u) >> 4)];
        bits = (byte1 & 0x0fu) << 2;
        if (sourceDataSize > 2) {
          uint8_t byte2 = *source++;
          out += lookup[bits | ((byte2 & 0xc0u) >> 6)];
          out += lookup[byte2 & 0x3fu];
          sourceDataSize -= 3;
        }
        else {
          out += lookup[bits];
          out += '=';
          sourceDataSize = 0;
        }
      }
      else {
        out += lookup[bits];
        out += "==";
        sourceDataSize = 0;
      }
    }
    return String(std::move(out));
  }

  // ------------------------------------------------- FloatVectorOperations

  intptr_t FloatVectorOperations::getFpStatusRegister() noexcept {
#if VCOMPAT_SHIM_X86
    return static_cast<intptr_t>(_mm_getcsr());
#elif VCOMPAT_SHIM_AARCH64
    uint64_t fpcr;
    asm volatile("mrs %0, fpcr" : "=r"(fpcr));
    return static_cast<intptr_t>(fpcr);
#else
    return 0;
#endif
  }

  void FloatVectorOperations::setFpStatusRegister(intptr_t value) noexcept {
#if VCOMPAT_SHIM_X86
    _mm_setcsr(static_cast<unsigned int>(value));
#elif VCOMPAT_SHIM_AARCH64
    uint64_t fpcr = static_cast<uint64_t>(value);
    asm volatile("msr fpcr, %0" : : "r"(fpcr));
#else
    (void)value;
#endif
  }

  // Adapted from JUCE 6.0.5 FloatVectorOperations (juce_FloatVectorOperations.cpp):
  // same register bits and read-modify-write.
  void FloatVectorOperations::disableDenormalisedNumberSupport(bool shouldDisable) noexcept {
#if VCOMPAT_SHIM_X86
    constexpr intptr_t mask = 0x8040;            // FTZ (bit 15) | DAZ (bit 6)
#elif VCOMPAT_SHIM_AARCH64
    constexpr intptr_t mask = intptr_t(1) << 24; // FZ
#else
    constexpr intptr_t mask = 0;
#endif
    if (mask != 0)
      setFpStatusRegister((getFpStatusRegister() & ~mask) | (shouldDisable ? mask : 0));
  }

} // namespace vcompat_shim
