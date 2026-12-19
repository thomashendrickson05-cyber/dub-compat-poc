// SPDX-License-Identifier: AGPL-3.0-only
#include "json_value.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <limits>
#include <system_error>
#include <stdexcept>
#include <unordered_set>

#include "float_bits.h"

namespace vcompat {
namespace json {

  // ------------------------------------------------------------------ Value

  Value Value::integer(std::int64_t i) {
    if (i >= 0)
      return unsignedInteger(static_cast<std::uint64_t>(i));
    return signedInteger(i);
  }

  Value Value::signedInteger(std::int64_t i) {
    Value v;
    v.type_ = Type::Number;
    v.kind_ = NumberKind::Signed;
    v.int_ = i;
    v.double_ = static_cast<double>(i);
    return v;
  }

  Value Value::unsignedInteger(std::uint64_t u) {
    Value v;
    v.type_ = Type::Number;
    v.kind_ = NumberKind::Unsigned;
    v.uint_ = u;
    v.int_ = u <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())
             ? static_cast<std::int64_t>(u) : std::numeric_limits<std::int64_t>::max();
    v.double_ = static_cast<double>(u);
    return v;
  }

  double Value::asDouble() const noexcept {
    return double_;
  }

  bool Value::isIntegerIn(std::int64_t lo, std::int64_t hi) const noexcept {
    if (type_ != Type::Number)
      return false;
    if (kind_ == NumberKind::Unsigned)
      return hi >= 0 && uint_ <= static_cast<std::uint64_t>(hi) && static_cast<std::int64_t>(uint_) >= lo;
    if (kind_ == NumberKind::Signed)
      return int_ >= lo && int_ <= hi;
    // Float literal (e.g. 3.0): accept only if finite, integral and in range.
    if (!bits::isFinite(double_))
      return false;
    if (double_ < static_cast<double>(lo) || double_ > static_cast<double>(hi))
      return false;
    // INT64_MAX rounds up to 2^63 in double; guard before converting.
    if (double_ < -9223372036854775808.0 || double_ >= 9223372036854775808.0)
      return false;
    auto integral = static_cast<std::int64_t>(double_);
    return integral >= lo && integral <= hi && static_cast<double>(integral) == double_;
  }

  const Value* Value::find(const std::string& key) const noexcept {
    if (type_ != Type::Object)
      return nullptr;
    for (const Member& m : members_) {
      if (m.first == key)
        return &m.second;
    }
    return nullptr;
  }

  Value* Value::find(const std::string& key) noexcept {
    return const_cast<Value*>(static_cast<const Value*>(this)->find(key));
  }

  void Value::set(const std::string& key, Value v) {
    if (type_ != Type::Object) {
      *this = object();
    }
    for (Member& m : members_) {
      if (m.first == key) {
        m.second = std::move(v);
        return;
      }
    }
    members_.emplace_back(key, std::move(v));
  }

  bool Value::erase(const std::string& key) {
    for (auto it = members_.begin(); it != members_.end(); ++it) {
      if (it->first == key) {
        members_.erase(it);
        return true;
      }
    }
    return false;
  }

  bool Value::operator==(const Value& other) const noexcept {
    if (type_ != other.type_)
      return false;
    switch (type_) {
      case Type::Null: return true;
      case Type::Bool: return bool_ == other.bool_;
      case Type::String: return string_ == other.string_;
      case Type::Number:
        if (kind_ != other.kind_)
          return false;
        if (kind_ == NumberKind::Unsigned) return uint_ == other.uint_;
        if (kind_ == NumberKind::Signed) return int_ == other.int_;
        return std::memcmp(&double_, &other.double_, sizeof(double)) == 0;
      case Type::Array:
        return items_ == other.items_;
      case Type::Object: {
        if (members_.size() != other.members_.size())
          return false;
        for (const Member& m : members_) {
          const Value* o = other.find(m.first);
          if (o == nullptr || !(m.second == *o))
            return false;
        }
        return true;
      }
    }
    return false;
  }

  // ----------------------------------------------------------------- Parser

  class Parser {
    public:
      Parser(const char* data, size_t size, const ParseLimits& limits, ParseError& error)
          : p_(reinterpret_cast<const unsigned char*>(data)), begin_(p_), end_(p_ + size),
            limits_(limits), error_(error) { }

      bool run(Value& out) {
        if (end_ - p_ >= 3 && p_[0] == 0xEF && p_[1] == 0xBB && p_[2] == 0xBF)
          return fail("json.bom", "UTF-8 byte order mark is not allowed");
        skipWhitespace();
        if (!parseValue(out, 0))
          return false;
        skipWhitespace();
        if (p_ != end_)
          return fail("json.syntax", "unexpected data after the top-level value");
        return true;
      }

    private:
      bool fail(const char* code, const std::string& message) {
        error_.code = code;
        error_.offset = static_cast<size_t>(p_ - begin_);
        error_.message = message + " (byte offset " + std::to_string(error_.offset) + ")";
        return false;
      }

      void skipWhitespace() {
        while (p_ < end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\n' || *p_ == '\r'))
          ++p_;
      }

      bool countNode() {
        if (++nodes_ > limits_.max_nodes)
          return fail("json.too_many_values", "document has more than " +
                      std::to_string(limits_.max_nodes) + " values");
        return true;
      }

      bool literal(const char* word) {
        size_t n = std::strlen(word);
        if (static_cast<size_t>(end_ - p_) < n || std::memcmp(p_, word, n) != 0)
          return fail("json.syntax", "invalid literal");
        p_ += n;
        return true;
      }

      bool parseValue(Value& out, size_t depth) {
        if (depth > limits_.max_depth)
          return fail("json.too_deep", "nesting deeper than " + std::to_string(limits_.max_depth));
        if (!countNode())
          return false;
        if (p_ >= end_)
          return fail("json.syntax", "unexpected end of input");

        switch (*p_) {
          case '{': return parseObject(out, depth);
          case '[': return parseArray(out, depth);
          case '"': {
            std::string s;
            if (!parseString(s))
              return false;
            out = Value::string(std::move(s));
            return true;
          }
          case 't': if (!literal("true")) return false; out = Value::boolean(true); return true;
          case 'f': if (!literal("false")) return false; out = Value::boolean(false); return true;
          case 'n': if (!literal("null")) return false; out = Value::null(); return true;
          case 'N': case 'I':
            return fail("json.non_finite_literal", "NaN/Infinity literals are not JSON");
          default:
            if (*p_ == '-' || (*p_ >= '0' && *p_ <= '9'))
              return parseNumber(out);
            return fail("json.syntax", "unexpected character");
        }
      }

      bool parseObject(Value& out, size_t depth) {
        ++p_;  // {
        out = Value::object();
        std::unordered_set<std::string> keys;
        skipWhitespace();
        if (p_ < end_ && *p_ == '}') {
          ++p_;
          return true;
        }
        while (true) {
          skipWhitespace();
          if (p_ >= end_ || *p_ != '"')
            return fail("json.syntax", "expected a string key");
          std::string key;
          if (!parseString(key))
            return false;
          if (!keys.insert(key).second)
            return fail("json.duplicate_key", "duplicate key \"" + key + "\"");
          skipWhitespace();
          if (p_ >= end_ || *p_ != ':')
            return fail("json.syntax", "expected ':'");
          ++p_;
          skipWhitespace();
          Value child;
          if (!parseValue(child, depth + 1))
            return false;
          out.members_.emplace_back(std::move(key), std::move(child));
          skipWhitespace();
          if (p_ >= end_)
            return fail("json.syntax", "unexpected end of input in object");
          if (*p_ == ',') { ++p_; continue; }
          if (*p_ == '}') { ++p_; return true; }
          return fail("json.syntax", "expected ',' or '}'");
        }
      }

      bool parseArray(Value& out, size_t depth) {
        ++p_;  // [
        out = Value::array();
        skipWhitespace();
        if (p_ < end_ && *p_ == ']') {
          ++p_;
          return true;
        }
        while (true) {
          skipWhitespace();
          Value child;
          if (!parseValue(child, depth + 1))
            return false;
          out.items_.push_back(std::move(child));
          skipWhitespace();
          if (p_ >= end_)
            return fail("json.syntax", "unexpected end of input in array");
          if (*p_ == ',') { ++p_; continue; }
          if (*p_ == ']') { ++p_; return true; }
          return fail("json.syntax", "expected ',' or ']'");
        }
      }

      static int hexValue(unsigned char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
      }

      bool readHex4(unsigned& code) {
        if (end_ - p_ < 4)
          return fail("json.syntax", "truncated \\u escape");
        code = 0;
        for (int i = 0; i < 4; ++i) {
          int h = hexValue(p_[i]);
          if (h < 0)
            return fail("json.syntax", "invalid hex digit in \\u escape");
          code = (code << 4) | static_cast<unsigned>(h);
        }
        p_ += 4;
        return true;
      }

      static void appendUtf8(std::string& s, unsigned cp) {
        if (cp < 0x80) {
          s += static_cast<char>(cp);
        }
        else if (cp < 0x800) {
          s += static_cast<char>(0xC0 | (cp >> 6));
          s += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000) {
          s += static_cast<char>(0xE0 | (cp >> 12));
          s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
          s += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else {
          s += static_cast<char>(0xF0 | (cp >> 18));
          s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
          s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
          s += static_cast<char>(0x80 | (cp & 0x3F));
        }
      }

      // Validates one UTF-8 sequence starting at p_ and appends it. Rejects overlong
      // forms, surrogates and code points above U+10FFFF.
      bool copyUtf8(std::string& s) {
        unsigned char c = *p_;
        int len = 0;
        unsigned cp = 0;
        if (c < 0x80) { s += static_cast<char>(c); ++p_; return true; }
        else if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
        else return fail("json.invalid_utf8", "invalid UTF-8 lead byte");
        if (end_ - p_ < len)
          return fail("json.invalid_utf8", "truncated UTF-8 sequence");
        for (int i = 1; i < len; ++i) {
          unsigned char cc = p_[i];
          if ((cc & 0xC0) != 0x80)
            return fail("json.invalid_utf8", "invalid UTF-8 continuation byte");
          cp = (cp << 6) | (cc & 0x3F);
        }
        if ((len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF))
          return fail("json.invalid_utf8", "overlong, surrogate or out-of-range UTF-8 sequence");
        s.append(reinterpret_cast<const char*>(p_), static_cast<size_t>(len));
        p_ += len;
        return true;
      }

      bool parseString(std::string& s) {
        ++p_;  // opening quote
        while (true) {
          if (p_ >= end_)
            return fail("json.syntax", "unterminated string");
          unsigned char c = *p_;
          if (c == '"') { ++p_; return true; }
          if (c < 0x20)
            return fail("json.syntax", "control character in string");
          if (c != '\\') {
            if (!copyUtf8(s))
              return false;
            continue;
          }
          ++p_;
          if (p_ >= end_)
            return fail("json.syntax", "truncated escape");
          char e = static_cast<char>(*p_++);
          switch (e) {
            case '"': s += '"'; break;
            case '\\': s += '\\'; break;
            case '/': s += '/'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case 'n': s += '\n'; break;
            case 'r': s += '\r'; break;
            case 't': s += '\t'; break;
            case 'u': {
              unsigned cp = 0;
              if (!readHex4(cp))
                return false;
              if (cp >= 0xDC00 && cp <= 0xDFFF)
                return fail("json.invalid_utf8", "unpaired low surrogate in \\u escape");
              if (cp >= 0xD800 && cp <= 0xDBFF) {
                if (end_ - p_ < 2 || p_[0] != '\\' || p_[1] != 'u')
                  return fail("json.invalid_utf8", "unpaired high surrogate in \\u escape");
                p_ += 2;
                unsigned low = 0;
                if (!readHex4(low))
                  return false;
                if (low < 0xDC00 || low > 0xDFFF)
                  return fail("json.invalid_utf8", "invalid low surrogate in \\u escape");
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
              }
              appendUtf8(s, cp);
              break;
            }
            default:
              return fail("json.syntax", "invalid escape character");
          }
        }
      }

      bool parseNumber(Value& out) {
        const unsigned char* start = p_;
        bool negative = false;
        if (*p_ == '-') { negative = true; ++p_; }
        if (p_ >= end_ || !(*p_ >= '0' && *p_ <= '9'))
          return fail("json.syntax", "invalid number");
        const unsigned char* int_begin = p_;
        if (*p_ == '0') {
          ++p_;
          if (p_ < end_ && *p_ >= '0' && *p_ <= '9')
            return fail("json.syntax", "leading zeros are not allowed");
        }
        else {
          while (p_ < end_ && *p_ >= '0' && *p_ <= '9') ++p_;
        }
        const unsigned char* int_end = p_;
        bool is_float = false;
        const unsigned char* frac_begin = p_;
        const unsigned char* frac_end = p_;
        long long exp_value = 0;
        if (p_ < end_ && *p_ == '.') {
          is_float = true;
          ++p_;
          frac_begin = p_;
          if (p_ >= end_ || !(*p_ >= '0' && *p_ <= '9'))
            return fail("json.syntax", "digit expected after '.'");
          while (p_ < end_ && *p_ >= '0' && *p_ <= '9') ++p_;
          frac_end = p_;
        }
        if (p_ < end_ && (*p_ == 'e' || *p_ == 'E')) {
          is_float = true;
          ++p_;
          bool exp_negative = false;
          if (p_ < end_ && (*p_ == '+' || *p_ == '-')) { exp_negative = *p_ == '-'; ++p_; }
          if (p_ >= end_ || !(*p_ >= '0' && *p_ <= '9'))
            return fail("json.syntax", "digit expected in exponent");
          while (p_ < end_ && *p_ >= '0' && *p_ <= '9') {
            if (exp_value < 100000000)
              exp_value = exp_value * 10 + (*p_ - '0');
            ++p_;
          }
          if (exp_negative)
            exp_value = -exp_value;
        }

        if (!is_float) {
          // Integer literal: same storage rules as nlohmann/json 3.1.2.
          bool overflow = false;
          std::uint64_t magnitude = 0;
          for (const unsigned char* d = int_begin; d < int_end; ++d) {
            std::uint64_t digit = static_cast<std::uint64_t>(*d - '0');
            if (magnitude > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
              overflow = true;
              break;
            }
            magnitude = magnitude * 10 + digit;
          }
          if (!overflow && !negative) {
            out = Value::unsignedInteger(magnitude);
            return true;
          }
          if (!overflow && negative) {
            const std::uint64_t limit = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1u;
            if (magnitude <= limit) {
              std::int64_t v = magnitude == limit ? std::numeric_limits<std::int64_t>::min()
                                                  : -static_cast<std::int64_t>(magnitude);
              Value result;
              result.type_ = Type::Number;
              result.kind_ = NumberKind::Signed;  // "-0" included: nlohmann stores it as number_integer
              result.int_ = v;
              result.double_ = static_cast<double>(v);
              out = result;
              return true;
            }
          }
          // Too large for a 64-bit integer: nlohmann falls back to double.
        }

        double value = 0.0;
        const char* first = reinterpret_cast<const char*>(start);
        const char* last = reinterpret_cast<const char*>(p_);
        std::from_chars_result r = std::from_chars(first, last, value, std::chars_format::general);
        if (r.ec == std::errc::result_out_of_range) {
          // Decide overflow vs. underflow from the decimal exponent of the first
          // non-zero digit.
          long long position = -1;
          long long index = 0;
          for (const unsigned char* d = int_begin; d < int_end && position < 0; ++d, ++index)
            if (*d != '0') position = index;
          for (const unsigned char* d = frac_begin; d < frac_end && position < 0; ++d, ++index)
            if (*d != '0') position = index;
          long long int_len = static_cast<long long>(int_end - int_begin);
          long long decimal_exponent = position < 0 ? 0 : (int_len - position - 1) + exp_value;
          if (decimal_exponent > 0)
            return failAt(start, "json.number_overflow", "number is too large for a double");
          value = negative ? -0.0 : 0.0;  // underflow: the value is zero for every practical purpose
          underflows_++;
        }
        else if (r.ec != std::errc() || r.ptr != last) {
          return failAt(start, "json.syntax", "invalid number");
        }
        if (!bits::isFinite(value))
          return failAt(start, "json.number_overflow", "number is not finite");
        out = Value::number(value);
        return true;
      }

      bool failAt(const unsigned char* where, const char* code, const std::string& message) {
        p_ = where;
        return fail(code, message);
      }

      const unsigned char* p_;
      const unsigned char* begin_;
      const unsigned char* end_;
      const ParseLimits& limits_;
      ParseError& error_;
      size_t nodes_ = 0;
      size_t underflows_ = 0;
  };

  bool parse(const char* data, size_t size, Value& out, ParseError& error, const ParseLimits& limits) {
    if (!data) {
      if (size) { error = {"json.syntax", "null input buffer", 0}; return false; }
      data = "";
    }
    Parser parser(data, size, limits, error);
    Value result;
    if (!parser.run(result))
      return false;
    out = std::move(result);
    return true;
  }

  // ----------------------------------------------------------------- Writer

  std::string formatDouble(double value) {
    if (!bits::isFinite(value)) throw std::invalid_argument("cannot serialize a non-finite JSON number");
    char buffer[64];
    std::to_chars_result r = std::to_chars(buffer, buffer + sizeof(buffer), value);
    std::string s(buffer, r.ptr);
    if (s.find_first_of(".eEn") == std::string::npos)
      s += ".0";
    return s;
  }

  namespace {
    void writeString(std::string& out, const std::string& s) {
      static const char kHex[] = "0123456789abcdef";
      out += '"';
      for (unsigned char c : s) {
        switch (c) {
          case '"': out += "\\\""; break;
          case '\\': out += "\\\\"; break;
          case '\b': out += "\\b"; break;
          case '\f': out += "\\f"; break;
          case '\n': out += "\\n"; break;
          case '\r': out += "\\r"; break;
          case '\t': out += "\\t"; break;
          default:
            if (c < 0x20) {
              out += "\\u00";
              out += kHex[c >> 4];
              out += kHex[c & 0xF];
            }
            else {
              out += static_cast<char>(c);
            }
        }
      }
      out += '"';
    }

    void write(std::string& out, const Value& v) {
      switch (v.type()) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += v.asBool() ? "true" : "false"; break;
        case Type::String: writeString(out, v.asString()); break;
        case Type::Number:
          if (v.numberKind() == NumberKind::Unsigned) out += std::to_string(v.asUnsigned());
          else if (v.numberKind() == NumberKind::Signed) out += std::to_string(v.asSigned());
          else out += formatDouble(v.asDouble());
          break;
        case Type::Array: {
          out += '[';
          bool first = true;
          for (const Value& item : v.items()) {
            if (!first) out += ',';
            first = false;
            write(out, item);
          }
          out += ']';
          break;
        }
        case Type::Object: {
          std::vector<const Value::Member*> sorted;
          sorted.reserve(v.members().size());
          for (const Value::Member& m : v.members())
            sorted.push_back(&m);
          std::sort(sorted.begin(), sorted.end(),
                    [](const Value::Member* a, const Value::Member* b) { return a->first < b->first; });
          out += '{';
          bool first = true;
          for (const Value::Member* m : sorted) {
            if (!first) out += ',';
            first = false;
            writeString(out, m->first);
            out += ':';
            write(out, m->second);
          }
          out += '}';
          break;
        }
      }
    }
  } // namespace

  std::string writeCanonical(const Value& value) {
    std::string out;
    write(out, value);
    return out;
  }

  // ------------------------------------------------------------------ Paths

  namespace {
    // RFC 6901 escaping: "~" -> "~0", "/" -> "~1".
    std::string escapePointer(const std::string& key) {
      std::string out;
      for (char c : key) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out += c;
      }
      return out;
    }
  }

  std::string childPath(const std::string& parent, const std::string& key) {
    return parent + "/" + escapePointer(key);
  }

  std::string childPath(const std::string& parent, size_t index) {
    return parent + "/" + std::to_string(index);
  }

} // namespace json
} // namespace vcompat
