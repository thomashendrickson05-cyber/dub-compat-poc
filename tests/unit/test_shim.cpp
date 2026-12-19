// SPDX-License-Identifier: AGPL-3.0-only
//
// T-SHIM: unit tests of the JUCE-free stand-in (compat/shim/JuceHeader.h).
//
// Covered here: Base64 (RFC 4648 vectors, random round trips against an
// independent reference codec, JUCE 6.0.5 decoder edge cases), MemoryOutputStream
// zero-fill, the String / StringArray members the upstream closure uses, File
// (pure path holder), denormal control (MXCSR / FPCR), and the trimmed upstream
// LoadSave version comparison running on top of the shim.
//
// Not covered here (by design, see docs/DESIGN.md "circular dependencies"):
// decoding strings produced by real JUCE 8 Base64. The handoff generates those
// with the T-JUCE8 executable, which belongs to milestone P7.
// The "no file access" property of File is checked by tests/build/check_shim_file_access.sh
// under strace, using this program's --file-probe mode.

#include "JuceHeader.h"
#include "load_save.h"
#include "tuning.h"

#include "../test_support.h"

#include <cfloat>
#include <cstring>
#include <locale>
#include <random>
#include <string>
#include <vector>

namespace {

  // ---------------------------------------------------- independent reference
  // A deliberately different implementation (bit accumulator, table lookups by
  // std::string::find) used only to cross-check the shim's codec.
  std::string refEncode(const std::vector<uint8_t>& in) {
    const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    uint32_t acc = 0;
    int bits = 0;
    for (uint8_t b : in) {
      acc = (acc << 8) | b;
      bits += 8;
      while (bits >= 6) {
        bits -= 6;
        out += alphabet[(acc >> bits) & 63];
      }
    }
    if (bits > 0)
      out += alphabet[(acc << (6 - bits)) & 63];
    while (out.size() % 4)
      out += '=';
    return out;
  }

  std::vector<uint8_t> decode(const std::string& text, bool& ok, MemoryOutputStream& stream) {
    ok = Base64::convertFromBase64(stream, text);
    const uint8_t* d = static_cast<const uint8_t*>(stream.getData());
    return std::vector<uint8_t>(d, d + stream.getDataSize());
  }

  std::vector<uint8_t> decode(const std::string& text, bool& ok) {
    MemoryOutputStream stream;
    return decode(text, ok, stream);
  }

  std::vector<uint8_t> bytes(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

  void testBase64() {
    // RFC 4648 section 10 test vectors.
    const char* plain[] = { "", "f", "fo", "foo", "foob", "fooba", "foobar" };
    const char* coded[] = { "", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy" };
    for (int i = 0; i < 7; ++i) {
      CHECK(Base64::toBase64(plain[i], std::strlen(plain[i])).toStdString() == coded[i]);
      bool ok = false;
      CHECK(decode(coded[i], ok) == bytes(plain[i]));
      CHECK(ok);
    }

    // Random round trips, lengths 0..4096, against the reference encoder.
    std::mt19937 rng(12345);
    int mismatches = 0;
    for (int length = 0; length <= 4096; length += (length < 64 ? 1 : 37)) {
      std::vector<uint8_t> data(length);
      for (auto& b : data)
        b = static_cast<uint8_t>(rng());
      std::string encoded = Base64::toBase64(data.data(), data.size()).toStdString();
      bool ok = false;
      if (encoded != refEncode(data) || decode(encoded, ok) != data || !ok)
        ++mismatches;
    }
    CHECK_MSG(mismatches == 0, std::to_string(mismatches) + " round-trip mismatches");

    // JUCE 6.0.5 decoder behaviour (juce_Base64.cpp), reproduced exactly.
    bool ok = true;
    CHECK(decode("Zm9v YmFy", ok) == bytes("foo") && !ok);   // whitespace is invalid; earlier groups kept
    CHECK(decode("Zm9vYg", ok) == bytes("foo") && !ok);      // trailing partial group fails
    CHECK(decode("=m9v", ok).empty() && !ok);                // '=' at position 0
    CHECK(decode("Z=9v", ok).empty() && !ok);                // '=' at position 1
    CHECK(decode("Zg==Zg==", ok) == bytes("ff") && ok);      // decoding continues after padding
    CHECK(decode("Zm=v", ok) == bytes("f") && ok);           // '=' at position 2 ends the group's output
    CHECK(decode("Zm9v\xC3\xA9", ok) == bytes("foo") && !ok); // non-ASCII is invalid
    CHECK(decode(std::string("Zm9v\0Zm9v", 9), ok) == bytes("foo") && ok); // text ends at NUL, as a C string
    CHECK(decode("Zm9-", ok).empty() && !ok);                // '-' (URL-safe alphabet) is invalid
  }

  void testMemoryOutputStream() {
    // Sized stream: getData() covers the initial size, zero beyond what was written.
    MemoryOutputStream sized(8192);
    bool ok = false;
    std::vector<uint8_t> out = decode("AAEC", ok, sized);
    CHECK(ok && out == (std::vector<uint8_t>{ 0, 1, 2 }));
    CHECK(sized.getDataSize() == 3);
    const uint8_t* data = static_cast<const uint8_t*>(sized.getData());
    bool zeros = true;
    for (int i = 3; i < 8192; ++i)
      zeros = zeros && data[i] == 0;
    CHECK(zeros);

    // Default stream: 256 zero bytes available, like JUCE's default allocation.
    MemoryOutputStream deflt;
    const uint8_t* d = static_cast<const uint8_t*>(deflt.getData());
    bool zero256 = true;
    for (int i = 0; i < 256; ++i)
      zero256 = zero256 && d[i] == 0;
    CHECK(zero256 && deflt.getDataSize() == 0);

    // Growth past the initial size keeps all written data.
    MemoryOutputStream small(2);
    std::vector<uint8_t> payload(1000);
    for (size_t i = 0; i < payload.size(); ++i)
      payload[i] = static_cast<uint8_t>(i * 7);
    CHECK(small.write(payload.data(), payload.size()));
    CHECK(small.getDataSize() == 1000);
    CHECK(std::memcmp(small.getData(), payload.data(), payload.size()) == 0);
    CHECK(small.write(nullptr, 0));
  }

  struct CommaDecimal : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
  };

  void testString() {
    CHECK(String(" \t a b \r\n").trim() == "a b");
    CHECK(String("   ").trim().isEmpty());
    CHECK(String("AbC-1").toLowerCase() == "abc-1");
    CHECK(String("  -12abc").getIntValue() == -12);
    CHECK(String("+5").getIntValue() == 0);           // JUCE does not accept '+'
    CHECK(String("4294967297").getIntValue() == 1);   // wraps like JUCE's unsigned accumulator
    CHECK(String("").getIntValue() == 0);
    CHECK(String(" 3.5e2x").getFloatValue() == 350.0f);
    CHECK(String("-0.25").getFloatValue() == -0.25f);
    CHECK(String("1e").getDoubleValue() == 1.0);
    CHECK(String(".5").getDoubleValue() == 0.5);
    CHECK(String("abc").getDoubleValue() == 0.0);
    CHECK(String("100.0 cents").getFloatValue() == 100.0f);

    // Number parsing must not depend on the process locale (JUCE uses the C locale).
    std::locale previous = std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
    CHECK(String("1.5").getDoubleValue() == 1.5);
    std::locale::global(previous);

    String s("1.2.3");
    CHECK(s.upToFirstOccurrenceOf(".", false, true) == "1");
    CHECK(s.upToFirstOccurrenceOf(".", true, true) == "1.");
    CHECK(s.upToLastOccurrenceOf(".", false, true) == "1.2");
    CHECK(s.fromFirstOccurrenceOf(".", false, true) == "2.3");
    CHECK(s.fromLastOccurrenceOf(".", false, true) == "3");
    CHECK(s.fromLastOccurrenceOf(".", true, true) == ".3");
    CHECK(s.upToFirstOccurrenceOf("x", false, true) == "1.2.3");   // not found: whole string
    CHECK(s.fromFirstOccurrenceOf("x", false, true).isEmpty());    // not found: empty
    CHECK(s.fromLastOccurrenceOf("x", false, true) == "1.2.3");    // not found: whole string
    CHECK(String("NOTE 5").upToFirstOccurrenceOf("note", false, true).isEmpty());  // ignoreCase
    CHECK(String("abcdef").substring(2) == "cdef");
    CHECK(String("abcdef").substring(9).isEmpty());
    CHECK(String("abcdef").substring(-3) == "abcdef");
    CHECK(String("abcdef").substring(1, 3) == "bc");
    CHECK(String("abcdef").substring(4, 99) == "ef");
    CHECK(String("abcdef").substring(3, 2).isEmpty());
    CHECK(String("a b c").removeCharacters(" ") == "abc");
    CHECK(String("0123").containsOnly("0123456789"));
    CHECK(String("").containsOnly("0123456789"));                   // JUCE: true for empty
    CHECK(!String("1a").containsOnly("0123456789"));
    CHECK(String("abc").contains("bc") && !String("abc").contains("cd"));
    CHECK(String("ab")[0] == L'a' && String("ab")[2] == 0 && String("ab")[-1] == 0);
    CHECK(String("x") + String("y") == "xy");
    CHECK(String("x") != "y");

    StringArray tokens;
    CHECK(tokens.addTokens(String("a  b"), false) == 3);           // consecutive breaks: empty token
    CHECK(tokens.size() == 3 && tokens[0] == "a" && tokens[1].isEmpty() && tokens[2] == "b");
    CHECK(tokens[3].isEmpty() && tokens[-1].isEmpty());
    StringArray quoted;
    quoted.addTokens(String("say \"a b\" c"), true);
    CHECK(quoted.size() == 3 && quoted[1] == "\"a b\"");
    StringArray ratio;
    ratio.addTokens(String("3/2"), String("/"), String(""));
    CHECK(ratio.size() == 2 && ratio[0].getIntValue() == 3 && ratio[1].getIntValue() == 2);
    StringArray empty;
    CHECK(empty.addTokens(String(""), false) == 0 && empty.size() == 0);
  }

  void testFile() {
    File f(String("/some/dir/scale.name.scl"));
    CHECK(f.getFileExtension() == ".scl");
    CHECK(f.getFileNameWithoutExtension() == "scale.name");
    CHECK(File(String("/a.b/noext")).getFileExtension().isEmpty());
    CHECK(File(String("/a.b/noext")).getFileNameWithoutExtension() == "noext");
    StringArray lines;
    f.readLines(lines);
    CHECK(lines.size() == 0);   // never reads anything
  }

  void testDenormals() {
#if defined(__SSE__) || defined(__x86_64__) || defined(__aarch64__)
    intptr_t saved = FloatVectorOperations::getFpStatusRegister();
  #if defined(__aarch64__)
    const intptr_t mask = intptr_t(1) << 24;
  #else
    const intptr_t mask = 0x8040;
  #endif
    FloatVectorOperations::disableDenormalisedNumberSupport(true);
    CHECK((FloatVectorOperations::getFpStatusRegister() & mask) == mask);
    volatile float tiny = FLT_MIN / 8.0f;          // a denormal
    volatile float product = tiny * 0.5f;
    CHECK(product == 0.0f);                          // flushed
    FloatVectorOperations::disableDenormalisedNumberSupport(false);
    CHECK((FloatVectorOperations::getFpStatusRegister() & mask) == 0);
    volatile float kept = tiny * 0.5f;
    CHECK(kept != 0.0f);                             // denormals back
    FloatVectorOperations::setFpStatusRegister(saved);
    CHECK(FloatVectorOperations::getFpStatusRegister() == saved);
#else
    std::printf("note: denormal control not implemented on this architecture (no-op)\n");
#endif
  }

  void testUpstreamVersionCompare() {
    // Trimmed upstream load_save.cpp (patch 0001) running on the shim's String.
    CHECK(LoadSave::compareVersionStrings("1.0.6", "1.0.6") == 0);
    CHECK(LoadSave::compareVersionStrings("1.5.5", "1.0.6") > 0);
    CHECK(LoadSave::compareVersionStrings("0.9.0", "1.0.6") < 0);
    CHECK(LoadSave::compareVersionStrings("1.0.10", "1.0.6") > 0);
    CHECK(LoadSave::compareFeatureVersionStrings("1.0.7", "1.0.6") == 0);   // same major.minor
    CHECK(LoadSave::compareFeatureVersionStrings("1.5.0", "1.0.6") > 0);    // gate would refuse
    CHECK(LoadSave::compareFeatureVersionStrings("2.0.0", "1.0.6") > 0);
    // Upstream calls a.trim() and discards the result (a no-op in JUCE too), so a
    // leading space makes the major part non-numeric, which counts as 0.
    CHECK(LoadSave::compareVersionStrings(" 1.0.6", "1.0.6") < 0);
    json j = { { "author", "someone" } };
    CHECK(LoadSave::getAuthor(j) == "someone");
    CHECK(LoadSave::getLicense(j).empty());
  }

} // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::string(argv[1]) == "--file-probe") {
    // Used under strace by tests/build/check_shim_file_access.sh: the upstream
    // tuning loader must not touch the file system through the shim.
    Tuning tuning = Tuning::getTuningForFile(File(String(argv[2])));
    std::printf("file-probe done: tuning name '%s'\n", tuning.getName().c_str());
    return 0;
  }
  testBase64();
  testMemoryOutputStream();
  testString();
  testFile();
  testDenormals();
  testUpstreamVersionCompare();
  return TEST_SUMMARY("T-SHIM");
}
