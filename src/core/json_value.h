// SPDX-License-Identifier: AGPL-3.0-only
//
// A small, strict JSON document model and parser written for the preset loader.
//
// Why not nlohmann/json (which upstream uses)? The same nlohmann template code is
// also instantiated inside the upstream unity units, which are compiled with
// -ffast-math. The linker keeps one copy of each inline/template function, so a
// finiteness check inside nlohmann can end up as the fast-math copy (where
// std::isfinite is constant true) even when *our* translation unit was compiled
// without fast-math. Every accept/reject decision of the loader is therefore made
// here, in functions with our own names, on values we parsed ourselves.
//
// Strictness (all violations are reported with a JSON path):
//  * RFC 8259 grammar only: no comments, no trailing commas, no NaN/Infinity
//    literals, no leading zeros, no control characters in strings.
//  * Input must be valid UTF-8; \u escapes must form valid code points (no lone
//    surrogates).
//  * Duplicate keys in one object are rejected (nlohmann silently keeps the last).
//  * Numbers that overflow double are rejected; the finiteness test is bit-based.
//  * Nesting depth and total node count are capped (stack and memory safety).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vcompat {
namespace json {

  enum class Type { Null, Bool, Number, String, Array, Object };

  // How a number literal was written. nlohmann/json 3.1.2 stores integers without a
  // fraction or exponent as unsigned (no minus sign) or signed integers when they
  // fit, and everything else as double. We record the same distinction so the
  // conversion to nlohmann (src/core/engine/json_bridge.cpp) reproduces exactly what
  // upstream's own parser would have produced.
  enum class NumberKind { Unsigned, Signed, Float };

  class Value {
    public:
      using Member = std::pair<std::string, Value>;

      Value() = default;
      static Value null() { return Value(); }
      static Value boolean(bool b) { Value v; v.type_ = Type::Bool; v.bool_ = b; return v; }
      static Value number(double d) { Value v; v.type_ = Type::Number; v.kind_ = NumberKind::Float; v.double_ = d; return v; }
      static Value integer(std::int64_t i);
      static Value signedInteger(std::int64_t i);
      static Value unsignedInteger(std::uint64_t u);
      static Value string(std::string s) { Value v; v.type_ = Type::String; v.string_ = std::move(s); return v; }
      static Value array() { Value v; v.type_ = Type::Array; return v; }
      static Value object() { Value v; v.type_ = Type::Object; return v; }

      Type type() const noexcept { return type_; }
      bool isNull() const noexcept { return type_ == Type::Null; }
      bool isBool() const noexcept { return type_ == Type::Bool; }
      bool isNumber() const noexcept { return type_ == Type::Number; }
      bool isString() const noexcept { return type_ == Type::String; }
      bool isArray() const noexcept { return type_ == Type::Array; }
      bool isObject() const noexcept { return type_ == Type::Object; }

      bool asBool() const noexcept { return bool_; }
      NumberKind numberKind() const noexcept { return kind_; }
      // Numeric value as double (exact for Float; for integers, the nearest double).
      double asDouble() const noexcept;
      std::int64_t asSigned() const noexcept { return int_; }
      std::uint64_t asUnsigned() const noexcept { return uint_; }
      // True if the number is an integer value (any kind) within [lo, hi].
      bool isIntegerIn(std::int64_t lo, std::int64_t hi) const noexcept;
      const std::string& asString() const noexcept { return string_; }

      // Arrays.
      const std::vector<Value>& items() const noexcept { return items_; }
      std::vector<Value>& items() noexcept { return items_; }
      void push(Value v) { items_.push_back(std::move(v)); }
      size_t size() const noexcept { return type_ == Type::Array ? items_.size() : members_.size(); }

      // Objects keep insertion order (as written in the file).
      const std::vector<Member>& members() const noexcept { return members_; }
      const Value* find(const std::string& key) const noexcept;
      Value* find(const std::string& key) noexcept;
      bool has(const std::string& key) const noexcept { return find(key) != nullptr; }
      // Sets or replaces a member (keeps the position of an existing key).
      void set(const std::string& key, Value v);
      bool erase(const std::string& key);

      bool operator==(const Value& other) const noexcept;
      bool operator!=(const Value& other) const noexcept { return !(*this == other); }

    private:
      friend class Parser;
      Type type_ = Type::Null;
      NumberKind kind_ = NumberKind::Float;
      bool bool_ = false;
      double double_ = 0.0;
      std::int64_t int_ = 0;
      std::uint64_t uint_ = 0;
      std::string string_;
      std::vector<Value> items_;
      std::vector<Member> members_;
  };

  struct ParseLimits {
    size_t max_depth = 64;
    size_t max_nodes = 2000000;
  };

  struct ParseError {
    std::string code;     // e.g. "json.syntax", "json.invalid_utf8", "json.number_overflow"
    std::string message;  // human-readable, includes the byte offset
    size_t offset = 0;
  };

  // Parses `size` bytes. On failure returns false and fills `error`. A UTF-8 byte
  // order mark is rejected (Vital never writes one; JSON forbids it on the wire).
  bool parse(const char* data, size_t size, Value& out, ParseError& error,
             const ParseLimits& limits = ParseLimits());

  // Canonical serialisation: object keys sorted by byte value, no whitespace,
  // shortest round-trip number formatting (floats always contain '.' or 'e' so the
  // number kind survives a round trip), minimal string escaping, raw UTF-8.
  std::string writeCanonical(const Value& value);

  // Formats a double the way writeCanonical does (exposed for tests).
  std::string formatDouble(double value);

  // JSON-pointer-like path helpers used in reports: "/settings/lfos/3/points".
  std::string childPath(const std::string& parent, const std::string& key);
  std::string childPath(const std::string& parent, size_t index);

} // namespace json
} // namespace vcompat
