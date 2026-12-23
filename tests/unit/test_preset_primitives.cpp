// SPDX-License-Identifier: AGPL-3.0-only
#include "JuceHeader.h"
#include "json_value.h"
#include "codec.h"
#include "float_bits.h"
#include "version.h"
#include "../test_support.h"
#include <cstring>
#include <limits>
#include <random>
#include <stdexcept>
int main() {
  using namespace vcompat;
  using json::Value;
  json::ParseError error;
  Value value;
  auto parse = [&](const std::string& s) { return json::parse(s.data(), s.size(), value, error); };
  CHECK(parse("{\"z\":[true,false,null],\"a\":\"\\uD834\\uDD1E\"}"));
  CHECK(json::writeCanonical(value) == "{\"a\":\"\xF0\x9D\x84\x9E\",\"z\":[true,false,null]}");
  CHECK(parse("18446744073709551615"));
  CHECK(value.numberKind() == json::NumberKind::Unsigned);
  CHECK(value.asUnsigned() == UINT64_MAX);
  CHECK(parse("-9223372036854775808"));
  CHECK(value.asSigned() == INT64_MIN);
  CHECK(parse("18446744073709551616"));
  CHECK(value.numberKind() == json::NumberKind::Float);
  CHECK(!value.isIntegerIn(INT64_MIN, INT64_MAX));
  CHECK(parse("9223372036854775808.0"));
  CHECK(!value.isIntegerIn(INT64_MIN, INT64_MAX));
  CHECK(parse("-0")); CHECK(value.numberKind() == json::NumberKind::Signed);
  CHECK(parse("-1e-999")); CHECK(value.asDouble() == 0); CHECK(json::formatDouble(value.asDouble()) == "-0.0");
  CHECK(parse("0e999")); CHECK(value.asDouble() == 0);
  for (const std::string text : {"[1,]", "{\"x\":1,}", "01", "1.", "+1", "1e", "-", "[", "//x", "true false"})
    CHECK(!parse(text));
  for (const std::string text : {"1e999", "-1e999", "1.8e308"}) {
    CHECK(!parse(text)); CHECK(error.code == "json.number_overflow");
  }
  for (const std::string text : {"NaN", "Infinity", "-Infinity"}) CHECK(!parse(text));
  CHECK(!parse("{\"x\":0,\"x\":1}")); CHECK(error.code == "json.duplicate_key");
  CHECK(!parse("{\"x\":0,\"\\u0078\":1}")); CHECK(error.code == "json.duplicate_key");
  for (const std::string text : {"\"\\uD800\"", "\"\\uDC00\"", "\"\xC0\xAF\"", "\"\xED\xA0\x80\"", "\"\xF4\x90\x80\x80\""}) {
    CHECK(!parse(text)); CHECK(error.code == "json.invalid_utf8");
  }
  CHECK(!parse("\xEF\xBB\xBF{}")); CHECK(error.code == "json.bom");
  CHECK(!json::parse("[[[]]]", 6, value, error, {1, 100})); CHECK(error.code == "json.too_deep");
  CHECK(!json::parse("[1,2]", 5, value, error, {64, 2})); CHECK(error.code == "json.too_many_values");
  CHECK(!json::parse(nullptr, 1, value, error));
  CHECK(json::childPath("/x", "a~/b") == "/x/a~0~1b");
  bool threw = false;
  try { (void)json::formatDouble(std::numeric_limits<double>::infinity()); } catch (const std::invalid_argument&) { threw = true; }
  CHECK(threw);
  CHECK(!bits::isFinite(std::numeric_limits<float>::quiet_NaN()));
  CHECK(!bits::fitsFloat(1e39)); CHECK(bits::fitsFloat(3.4028234663852886e38));

  const char* plain[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
  const char* encoded[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
  std::vector<std::uint8_t> decoded;
  for (int i = 0; i < 7; ++i) {
    CHECK(decodeBase64Strict(encoded[i], decoded, 100) == Base64Status::Ok);
    CHECK(std::string(decoded.begin(), decoded.end()) == plain[i]);
  }
  for (const std::string text : {"Zg", "Zg=", "=g==", "Z===", "Zh==", "Zm9=", "Zg==AAAA", "Zg=Z", "Zm 8", "@@@@"})
    CHECK(decodeBase64Strict(text, decoded, 100) != Base64Status::Ok);
  CHECK(decodeBase64Strict(std::string("AA\0A", 4), decoded, 100) == Base64Status::BadCharacter);
  CHECK(decodeBase64Strict("Zm9v", decoded, 2) == Base64Status::TooLarge);
  std::mt19937 rng(76193);
  for (size_t length = 0; length < 1024; ++length) {
    std::vector<std::uint8_t> bytes(length);
    for (auto& b : bytes) b = static_cast<std::uint8_t>(rng());
    auto text = Base64::toBase64(bytes.data(), bytes.size()).toStdString();
    CHECK(decodeBase64Strict(text, decoded, length) == Base64Status::Ok);
    CHECK(decoded == bytes);
    MemoryOutputStream shim;
    CHECK(Base64::convertFromBase64(shim, text));
    CHECK(shim.getDataSize() == decoded.size());
    CHECK(decoded.empty() || std::memcmp(shim.getData(), decoded.data(), decoded.size()) == 0);
  }
  // Published FIPS/NIST vectors: functional correctness, including both padding blocks.
  CHECK(sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  CHECK(sha256Hex(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  Version version;
  CHECK(parseVersion("1.0.6", version)); CHECK(compareVersions(version, kEngineVersion) == 0);
  for (const char* text : {"1.0", "1.0.6x", "-1.0.6", "1..6", "12345.0.1"}) CHECK(!parseVersion(text, version));
  return TEST_SUMMARY("preset primitives");
}
