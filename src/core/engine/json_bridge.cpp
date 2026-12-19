// SPDX-License-Identifier: AGPL-3.0-only
#include "json_bridge.h"
namespace vcompat {
EngineJson toEngineJson(const json::Value& v) {
  switch (v.type()) {
    case json::Type::Null: return nullptr;
    case json::Type::Bool: return v.asBool();
    case json::Type::String: return v.asString();
    case json::Type::Number:
      if (v.numberKind() == json::NumberKind::Unsigned) return v.asUnsigned();
      if (v.numberKind() == json::NumberKind::Signed) return v.asSigned();
      return v.asDouble();
    case json::Type::Array: {
      auto out = EngineJson::array();
      for (const auto& item : v.items()) out.push_back(toEngineJson(item));
      return out;
    }
    case json::Type::Object: {
      auto out = EngineJson::object();
      for (const auto& m : v.members()) out[m.first] = toEngineJson(m.second);
      return out;
    }
  }
  return nullptr;
}
json::Value fromEngineJson(const EngineJson& v) {
  using json::Value;
  if (v.is_null()) return Value::null();
  if (v.is_boolean()) return Value::boolean(v.get<bool>());
  if (v.is_string()) return Value::string(v.get<std::string>());
  if (v.is_number_unsigned()) return Value::unsignedInteger(v.get<std::uint64_t>());
  if (v.is_number_integer()) return Value::signedInteger(v.get<std::int64_t>());
  if (v.is_number_float()) return Value::number(v.get<double>());
  auto out = v.is_array() ? Value::array() : Value::object();
  for (auto it = v.begin(); it != v.end(); ++it) {
    if (v.is_array()) out.push(fromEngineJson(it.value()));
    else out.set(it.key(), fromEngineJson(it.value()));
  }
  return out;
}
}
