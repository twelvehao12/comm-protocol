#pragma once
#include "commcodec/types.hpp"
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace protoengine {
struct Value {
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value>;
    using Storage = std::variant<std::monostate, bool, std::int64_t, std::uint64_t,
                                 double, std::string, commcodec::Bytes, Array, Object>;
    Storage data;
    Value() = default;
    Value(bool v) : data(v) {}
    Value(int v) : data(static_cast<std::int64_t>(v)) {}
    Value(unsigned int v) : data(static_cast<std::uint64_t>(v)) {}
    Value(std::int8_t v) : data(static_cast<std::int64_t>(v)) {}
    Value(std::int16_t v) : data(static_cast<std::int64_t>(v)) {}
    Value(std::int64_t v) : data(v) {}
    Value(std::uint8_t v) : data(static_cast<std::uint64_t>(v)) {}
    Value(std::uint16_t v) : data(static_cast<std::uint64_t>(v)) {}
    Value(std::uint64_t v) : data(v) {}
    Value(double v) : data(v) {}
    Value(const char* v) : data(std::string(v)) {}
    Value(std::string v) : data(std::move(v)) {}
    Value(commcodec::Bytes v) : data(std::move(v)) {}
    Value(Array v) : data(std::move(v)) {}
    Value(Object v) : data(std::move(v)) {}

    bool isNull() const { return std::holds_alternative<std::monostate>(data); }
    bool isObject() const { return std::holds_alternative<Object>(data); }
    bool isArray() const { return std::holds_alternative<Array>(data); }
    const Object* object() const { return std::get_if<Object>(&data); }
    Object* object() { return std::get_if<Object>(&data); }
    bool operator==(const Value& other) const { return data == other.data; }
    bool operator!=(const Value& other) const { return !(*this == other); }
};
using FieldMap = Value::Object;
}
