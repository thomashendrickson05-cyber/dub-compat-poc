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
// P7: with --juce605-vectors FILE --juce806-vectors FILE, every case in
// tests/juce_vectors/ is run through the shim: Base64 both directions and
// malformed input, the String/StringArray/File members upstream uses, and
// MemoryOutputStream contents. The files were computed by real JUCE (one source,
// tests/juce8/shim_vectors.cpp, compiled against JUCE 6.0.5 by the test-only REF-A tree
// and against JUCE 8.0.6 by the T-JUCE8 executable, which checks its file again on every
// JUCE build). The shim must equal JUCE 6.0.5 (Vital 1.0.6's version) on every case, and
// may differ from JUCE 8.0.6 only where the two JUCE versions differ. This build needs no JUCE.
// The "no file access" property of File is checked by tests/build/check_shim_file_access.sh
// under strace, using this program's --file-probe mode.

#include "JuceHeader.h"
#include "load_save.h"
#include "tuning.h"

#include "../test_support.h"

#include <algorithm>
#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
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
    // JUCE's getIntValue is atoi (6.0.5 and 8.0.6), which accepts '+'. Until P7 this line
    // expected 0; the real-JUCE reference vectors showed that was wrong (UB_REPORT F29).
    CHECK(String("+5").getIntValue() == 5);
    // Out of range: whatever the C library's atoi gives, as in JUCE (1 with glibc).
    CHECK(String("4294967297").getIntValue() == std::atoi("4294967297"));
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

  // ------------------------------------------------ JUCE 6.0.5 and 8.0.6 reference vectors (P7)
  std::string unhex(const std::string& h) {
    if (h == "-") return {};
    std::string out;
    for (size_t i = 0; i + 1 < h.size(); i += 2)
      out += static_cast<char>(std::strtol(h.substr(i, 2).c_str(), nullptr, 16));
    return out;
  }

  std::string printable(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
      if (c >= 0x20 && c < 0x7f) out += static_cast<char>(c);
      else { char b[8]; std::snprintf(b, sizeof b, "\\x%02x", c); out += b; }
    }
    return out;
  }

  struct VectorCase {
    std::string kind, key, input, got, want;
    bool ok = false;
  };

  // Number of leading fields that identify a case (kind and inputs); the rest is JUCE's result.
  size_t keyFields(const std::string& kind) {
    static const std::map<std::string, size_t> counts = {
      {"b64enc", 2}, {"b64dec", 2}, {"trim", 2}, {"lower", 2}, {"only", 3}, {"upfirst", 5}, {"uplast", 5},
      {"fromfirst", 5}, {"fromlast", 5}, {"substr1", 3}, {"substr2", 4}, {"remove", 3}, {"charat", 3},
      {"tokens", 3}, {"tokens3", 4}, {"int", 2}, {"float", 2}, {"fileext", 2}, {"filebase", 2}, {"mos", 2}};
    const auto it = counts.find(kind);
    return it == counts.end() ? 0 : it->second;
  }

  // Runs every case of a vector file through the shim.
  std::vector<VectorCase> evaluateVectors(const std::string& path, std::string& header) {
    std::vector<VectorCase> result;
    std::ifstream in(path, std::ios::binary);
    CHECK_MSG(in.good(), "cannot open " + path);
    std::string line;
    while (std::getline(in, line)) {
      if (line.empty()) continue;
      if (line[0] == '#') { if (header.empty()) header = line; continue; }
      std::vector<std::string> f;
      std::stringstream fields(line);
      std::string field;
      while (std::getline(fields, field, '\t')) f.push_back(field);
      const std::string& kind = f[0];
      bool ok = false;
      std::string got, want;
      auto str = [&](size_t i) { return String(unhex(f[i])); };
      if (kind == "b64enc") {
        const std::string bytes = unhex(f[1]);
        got = Base64::toBase64(bytes.data(), bytes.size()).toStdString();
        want = unhex(f[2]);
        MemoryOutputStream back;
        const bool decoded = Base64::convertFromBase64(back, String(want));
        ok = got == want && decoded && back.getDataSize() == bytes.size() &&
             std::memcmp(back.getData(), bytes.data(), bytes.size()) == 0;
      }
      else if (kind == "b64dec") {
        MemoryOutputStream out;
        const bool r = Base64::convertFromBase64(out, str(1));
        got = std::string(r ? "1:" : "0:") + std::string(static_cast<const char*>(out.getData()), out.getDataSize());
        want = f[2] + ":" + unhex(f[3]);
        ok = got == want;
      }
      else if (kind == "trim") { got = str(1).trim().toStdString(); want = unhex(f[2]); ok = got == want; }
      else if (kind == "lower") { got = str(1).toLowerCase().toStdString(); want = unhex(f[2]); ok = got == want; }
      else if (kind == "only") { got = str(1).containsOnly(str(2)) ? "1" : "0"; want = f[3]; ok = got == want; }
      else if (kind == "upfirst" || kind == "uplast" || kind == "fromfirst" || kind == "fromlast") {
        const String s = str(1), sub = str(2);
        const bool include = f[3] == "1", ignoreCase = f[4] == "1";
        const String r = kind == "upfirst" ? s.upToFirstOccurrenceOf(sub, include, ignoreCase)
                       : kind == "uplast" ? s.upToLastOccurrenceOf(sub, include, ignoreCase)
                       : kind == "fromfirst" ? s.fromFirstOccurrenceOf(sub, include, ignoreCase)
                       : s.fromLastOccurrenceOf(sub, include, ignoreCase);
        got = r.toStdString();
        want = unhex(f[5]);
        ok = got == want;
      }
      else if (kind == "substr1") { got = str(1).substring(std::atoi(f[2].c_str())).toStdString(); want = unhex(f[3]); ok = got == want; }
      else if (kind == "substr2") {
        got = str(1).substring(std::atoi(f[2].c_str()), std::atoi(f[3].c_str())).toStdString();
        want = unhex(f[4]);
        ok = got == want;
      }
      else if (kind == "remove") { got = str(1).removeCharacters(str(2)).toStdString(); want = unhex(f[3]); ok = got == want; }
      else if (kind == "charat") {
        got = std::to_string(static_cast<long>(str(1)[std::atoi(f[2].c_str())]));
        want = f[3];
        ok = got == want;
      }
      else if (kind == "tokens" || kind == "tokens3") {
        StringArray tokens;
        const size_t first = kind == "tokens" ? 4 : 5;
        const int added = kind == "tokens" ? tokens.addTokens(str(1), f[2] == "1") : tokens.addTokens(str(1), str(2), str(3));
        got = std::to_string(added);
        for (const auto& t : tokens) got += "|" + t.toStdString();
        want = f[first - 1];
        for (size_t i = first; i < f.size(); ++i) want += "|" + unhex(f[i]);
        ok = got == want;
      }
      else if (kind == "int") { got = std::to_string(str(1).getIntValue()); want = f[2]; ok = got == want; }
      else if (kind == "float") {
        const float fv = str(1).getFloatValue();
        const double dv = str(1).getDoubleValue();
        uint32_t fb = 0;
        uint64_t db = 0;
        std::memcpy(&fb, &fv, sizeof fb);
        std::memcpy(&db, &dv, sizeof db);
        char b[64];
        std::snprintf(b, sizeof b, "%08x %016llx", fb, static_cast<unsigned long long>(db));
        got = b;
        want = f[2] + " " + f[3];
        ok = got == want;
      }
      else if (kind == "fileext") { got = File(str(1)).getFileExtension().toStdString(); want = unhex(f[2]); ok = got == want; }
      else if (kind == "filebase") { got = File(str(1)).getFileNameWithoutExtension().toStdString(); want = unhex(f[2]); ok = got == want; }
      else if (kind == "mos") {
        MemoryOutputStream m;
        std::stringstream chunks(f[1]);
        std::string chunk;
        while (std::getline(chunks, chunk, ',')) {
          const std::string bytes = unhex(chunk);
          m.write(bytes.data(), bytes.size());
        }
        got = std::to_string(m.getDataSize()) + ":" + std::string(static_cast<const char*>(m.getData()), m.getDataSize());
        want = f[2] + ":" + unhex(f[3]);
        ok = got == want;
      }
      else {
        CHECK_MSG(false, "unknown vector kind " + kind);
        continue;
      }
      VectorCase c;
      c.kind = kind;
      const size_t keys = std::min(keyFields(kind), f.size());
      for (size_t i = 0; i < keys; ++i) c.key += (i ? "\t" : "") + f[i];
      c.input = f.size() > 1 ? unhex(f[1]) : std::string();
      c.got = got;
      c.want = want;
      c.ok = ok;
      result.push_back(c);
    }
    return result;
  }

  // JUCE 6.0.5 is the version upstream Vital 1.0.6 was built with, so the shim must equal it
  // on every case. JUCE 8.0.6 (DUB MACHINE's pin) is checked on the same inputs: a case may
  // differ from the shim only where JUCE 6.0.5 and 8.0.6 themselves differ; those cases are
  // listed, never hidden.
  void testJuceVectors(const std::string& path605, const std::string& path806) {
    std::string header605, header806;
    const std::vector<VectorCase> v605 = evaluateVectors(path605, header605);
    const std::vector<VectorCase> v806 = evaluateVectors(path806, header806);
    std::printf("%s\n%s\n", header605.c_str(), header806.c_str());
    CHECK_MSG(header605.find("JUCE v6.0.5") != std::string::npos, "first file is not JUCE 6.0.5 output");
    CHECK_MSG(header806.find("JUCE v8.0.6") != std::string::npos, "second file is not JUCE 8.0.6 output");

    std::map<std::string, const VectorCase*> byKey605;
    std::map<std::string, int> cases, mismatches;
    int shown = 0;
    for (const auto& c : v605) {
      CHECK_MSG(byKey605.emplace(c.key, &c).second, "duplicate JUCE 6.0.5 case " + printable(c.key));
      ++cases[c.kind];
      CHECK_MSG(c.ok, "JUCE 6.0.5 vector " + c.kind + " (" + printable(c.input) + "): shim '" + printable(c.got) +
                          "', JUCE 6.0.5 '" + printable(c.want) + "'");
      if (!c.ok) ++mismatches[c.kind];
    }
    int total605 = 0, bad605 = 0;
    std::string summary;
    for (const auto& c : cases) {
      total605 += c.second;
      bad605 += mismatches[c.first];
      summary += " " + c.first + "=" + std::to_string(c.second) +
                 (mismatches[c.first] ? "(" + std::to_string(mismatches[c.first]) + " differ)" : "");
    }
    std::printf("T-SHIM JUCE 6.0.5 vectors: %d cases, %d differ from the shim;%s\n", total605, bad605, summary.c_str());

    int equal806 = 0, versionDiffs = 0, bad806 = 0;
    size_t matched = 0;
    for (const auto& c : v806) {
      const auto it = byKey605.find(c.key);
      CHECK_MSG(it != byKey605.end(), "JUCE 8.0.6 case missing from the JUCE 6.0.5 file: " + printable(c.key));
      if (it == byKey605.end()) { ++bad806; continue; }
      ++matched;
      if (c.ok) { ++equal806; continue; }
      const VectorCase& old = *it->second;
      if (old.want != c.want && c.got == old.want) {
        ++versionDiffs;
        std::printf("JUCE 6.0.5 vs 8.0.6 difference, %s (%s): JUCE 6.0.5 and the shim '%s', JUCE 8.0.6 '%s'\n",
                    c.kind.c_str(), printable(c.input).c_str(), printable(old.want).c_str(), printable(c.want).c_str());
        continue;
      }
      ++bad806;
      CHECK_MSG(false, "JUCE 8.0.6 vector " + c.kind + " (" + printable(c.input) + "): shim '" + printable(c.got) +
                           "', JUCE 8.0.6 '" + printable(c.want) + "', JUCE 6.0.5 '" + printable(old.want) + "'");
      if (shown++ > 25) break;
    }
    CHECK_MSG(matched == v605.size() && v806.size() == v605.size(), "the two vector files have different cases");
    std::printf("T-SHIM JUCE 8.0.6 vectors: %zu cases, %d equal to the shim, %d JUCE 6.0.5 vs 8.0.6 differences "
                "(shim follows 6.0.5), %d other differences\n",
                v806.size(), equal806, versionDiffs, bad806);
    CHECK_MSG(total605 > 3000, "vector file looks truncated");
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
  std::string juce806Vectors;
  std::string juce605Vectors;
  if (argc == 5 && std::string(argv[1]) == "--juce605-vectors" && std::string(argv[3]) == "--juce806-vectors") {
    juce605Vectors = argv[2];
    juce806Vectors = argv[4];
  } else if (argc != 1) {
    std::printf("usage: test_shim [--juce605-vectors FILE --juce806-vectors FILE | --file-probe PATH]\n");
    return 2;
  }
  testBase64();
  testMemoryOutputStream();
  testString();
  testFile();
  testDenormals();
  testUpstreamVersionCompare();
  if (!juce806Vectors.empty()) testJuceVectors(juce605Vectors, juce806Vectors);
  return TEST_SUMMARY("T-SHIM");
}
