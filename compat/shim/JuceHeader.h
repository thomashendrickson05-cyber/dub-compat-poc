// SPDX-License-Identifier: AGPL-3.0-only AND ISC
//
// dub-compat-poc: JUCE-free stand-in for the "JuceHeader.h" that the vendored
// upstream engine files include (third_party/vital/src). It is NOT JUCE.
//
// Rules (handoff section 4.7, plus the owner's instruction to keep this private):
//  * Everything is declared in namespace vcompat_shim, never in namespace juce,
//    so this can share a binary with real JUCE 8 without One Definition Rule
//    clashes. The upstream files use these names unqualified; the using-directive
//    at the end makes that work without editing them.
//  * This directory is only ever on the PRIVATE include path of the targets that
//    compile upstream code (see CMakeLists.txt). Nothing outside this repository
//    can pick this file up instead of a real JuceHeader.h.
//  * Only what the upstream closure actually uses is provided (found by compiling).
//    The final surface is listed in docs/DESIGN.md.
//  * No file-system, network or other OS access. File is a pure path holder whose
//    readLines() yields nothing (tuning files are out of scope; .vital presets do
//    not embed them).
//  * Behaviour follows JUCE 6.0.5 (the version upstream was built with). The class
//    and member names and some inline semantics are taken from JUCE 6.0.5 juce_core /
//    juce_audio_basics (ISC licence, Copyright (c) 2020 - Raw Material Software
//    Limited); the full JUCE notice is in vcompat_shim.cpp and NOTICE-JUCE-ISC.txt.
//    Differences from JUCE are documented next to the member and in docs/DESIGN.md.
#pragma once

#if defined(JUCE_CORE_H_INCLUDED) || defined(JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED) || defined(JUCE_STANDARD_HEADER_H_INCLUDED)
#error "compat/shim/JuceHeader.h must never be compiled together with real JUCE headers"
#endif

// Standard headers that real JuceHeader.h brings in and that the upstream files
// rely on without including them themselves (fourier_transform.h even includes
// KISS FFT from inside namespace vital, so <complex>/<utility> must already be in).
#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Leak detection is a JUCE debugging aid; it has no effect on behaviour.
#define JUCE_LEAK_DETECTOR(className)
#define JUCE_DECLARE_NON_COPYABLE(className)   \
  className(const className&) = delete;        \
  className& operator=(const className&) = delete;
#define JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(className) JUCE_DECLARE_NON_COPYABLE(className)

namespace vcompat_shim {

  // UTF-8 text over std::string. Indices and lengths count bytes; JUCE counts
  // code points. The two agree for ASCII, which is all the upstream callers
  // (version strings, tuning-file keywords) depend on.
  class String {
    public:
      String() = default;
      String(const char* text) : text_(text != nullptr ? text : "") { }
      String(const std::string& text) : text_(text) { }
      String(std::string&& text) : text_(std::move(text)) { }

      const std::string& toStdString() const noexcept { return text_; }
      bool isEmpty() const noexcept { return text_.empty(); }
      bool isNotEmpty() const noexcept { return !text_.empty(); }
      int length() const noexcept { return static_cast<int>(text_.size()); }

      String trim() const;
      String toLowerCase() const;
      int getIntValue() const noexcept;
      double getDoubleValue() const;
      float getFloatValue() const { return static_cast<float>(getDoubleValue()); }

      bool contains(const String& other) const noexcept { return text_.find(other.text_) != std::string::npos; }
      bool containsOnly(const String& chars) const noexcept;

      String upToFirstOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const;
      String upToLastOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const;
      String fromFirstOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const;
      String fromLastOccurrenceOf(const String& sub, bool includeSubString, bool ignoreCase) const;

      String substring(int start) const;
      String substring(int start, int end) const;
      String removeCharacters(const String& charactersToRemove) const;

      // The character at index, or 0 when index is out of range. JUCE returns 0 at
      // index == length() and leaves larger indices undefined (debug assertion).
      // Returns wchar_t like JUCE's juce_wchar on Linux/macOS; bytes >= 0x80 are
      // returned as their byte value (JUCE would decode the UTF-8 sequence).
      wchar_t operator[](int index) const noexcept {
        return (index >= 0 && index < length()) ? static_cast<wchar_t>(static_cast<unsigned char>(text_[static_cast<size_t>(index)])) : 0;
      }

      String& operator+=(const String& other) { text_ += other.text_; return *this; }

      friend String operator+(const String& a, const String& b) { return String(a.text_ + b.text_); }
      friend bool operator==(const String& a, const String& b) noexcept { return a.text_ == b.text_; }
      friend bool operator!=(const String& a, const String& b) noexcept { return a.text_ != b.text_; }
      friend bool operator==(const String& a, const char* b) noexcept { return a.text_ == (b != nullptr ? b : ""); }
      friend bool operator!=(const String& a, const char* b) noexcept { return !(a == b); }

    private:
      int indexOf(const String& sub, bool ignoreCase) const noexcept;
      int lastIndexOf(const String& sub, bool ignoreCase) const noexcept;

      std::string text_;
  };

  class StringArray {
    public:
      // JUCE semantics: every break character ends a token (so two in a row make an
      // empty token); quote characters are kept in the token; empty text adds nothing.
      int addTokens(const String& text, bool preserveQuotedStrings);
      int addTokens(const String& text, const String& breakCharacters, const String& quoteCharacters);

      void add(const String& item) { strings_.push_back(item); }
      int size() const noexcept { return static_cast<int>(strings_.size()); }
      // Out-of-range indices give an empty string, as in JUCE.
      String operator[](int index) const;

      std::vector<String>::const_iterator begin() const noexcept { return strings_.begin(); }
      std::vector<String>::const_iterator end() const noexcept { return strings_.end(); }

    private:
      std::vector<String> strings_;
  };

  // A path holder only. It never touches the file system: readLines() leaves the
  // array empty, so Tuning::loadFile(File) loads nothing. Unlike JUCE's File it does
  // not normalise or require absolute paths.
  class File {
    public:
      File() = default;
      explicit File(const String& path) : path_(path) { }

      const String& getFullPathName() const noexcept { return path_; }
      String getFileExtension() const;              // ".scl" including the dot, or ""
      String getFileNameWithoutExtension() const;
      void readLines(StringArray& /*destLines*/) const { }

    private:
      String path_;
  };

  // A growable byte buffer. Differences from JUCE, deliberate:
  //  * getData() always points at max(initialSize, 256 for the default constructor,
  //    bytes written) bytes, and every byte past the written data is zero. JUCE
  //    pre-allocates the same amount but leaves it uninitialised, so upstream's
  //    fixed-size memcpy after decoding short base64 read indeterminate bytes; here
  //    it reads zeros (still in bounds). The preset validator (milestone P3) will
  //    reject such input before upstream code sees it.
  class MemoryOutputStream {
    public:
      MemoryOutputStream() : MemoryOutputStream(256) { }
      explicit MemoryOutputStream(size_t initialSize) : storage_(initialSize, 0) { }

      bool write(const void* data, size_t numBytes);
      bool writeByte(char byte) { return write(&byte, 1); }
      const void* getData() const noexcept { return storage_.data(); }
      size_t getDataSize() const noexcept { return size_; }

    private:
      std::vector<uint8_t> storage_;
      size_t size_ = 0;
  };

  // Byte-for-byte the JUCE 6.0.5 algorithm (RFC 4648 alphabet, '=' padding).
  // Decoding is as strict as JUCE's: input is read in groups of four characters; any
  // character outside the alphabet (including whitespace), '=' in the first two
  // positions of a group, or a trailing partial group makes it return false, after
  // writing the bytes of the complete groups before it.
  struct Base64 {
    static bool convertFromBase64(MemoryOutputStream& binaryOutput, const String& base64TextInput);
    static String toBase64(const void* sourceData, size_t sourceDataSize);
  };

  struct FloatVectorOperations {
    // x86: MXCSR FTZ|DAZ (0x8040). AArch64: FPCR.FZ (bit 24). Other targets: no-op.
    // Same masks as JUCE 6.0.5 juce_FloatVectorOperations.cpp. (Upstream calls this
    // at the start of every SoundEngine::process.)
    static void disableDenormalisedNumberSupport(bool shouldDisable = true) noexcept;
    // Raw MXCSR / FPCR access so a host can save and restore the mode (and tests can
    // check it). Returns 0 / does nothing on other targets.
    static intptr_t getFpStatusRegister() noexcept;
    static void setFpStatusRegister(intptr_t value) noexcept;
  };

  // Used by the trimmed upstream load_save.cpp as the version presets are written
  // with and upgraded to: the vendored source is Vital 1.0.6. Inside the shim
  // namespace, so it cannot clash with a JUCE-generated ProjectInfo.
  namespace ProjectInfo {
    constexpr const char* versionString = "1.0.6";
  }

} // namespace vcompat_shim

using namespace vcompat_shim;
