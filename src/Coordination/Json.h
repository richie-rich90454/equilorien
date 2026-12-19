#pragma once

#include "Core/Result.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace equilorien::coordination::detail {

// A deliberately small JSON value: enough for the availability package and
// nothing more. Objects are ordered so serialization is deterministic.
class JsonValue {
public:
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue>;

    enum class Type { Null, Bool, Number, String, Array, Object };

    JsonValue() = default;
    JsonValue(std::nullptr_t) {}
    JsonValue(bool value) : value_(value) {}
    JsonValue(int value) : value_(static_cast<double>(value)) {}
    JsonValue(double value) : value_(value) {}
    JsonValue(std::string value) : value_(std::move(value)) {}
    JsonValue(const char* value) : value_(std::string(value)) {}
    JsonValue(Array value) : value_(std::move(value)) {}
    JsonValue(Object value) : value_(std::move(value)) {}

    [[nodiscard]] Type type() const { return static_cast<Type>(value_.index()); }
    [[nodiscard]] bool isNull() const { return std::holds_alternative<std::nullptr_t>(value_); }
    [[nodiscard]] bool isBool() const { return std::holds_alternative<bool>(value_); }
    [[nodiscard]] bool isNumber() const { return std::holds_alternative<double>(value_); }
    [[nodiscard]] bool isString() const { return std::holds_alternative<std::string>(value_); }
    [[nodiscard]] bool isArray() const { return std::holds_alternative<Array>(value_); }
    [[nodiscard]] bool isObject() const { return std::holds_alternative<Object>(value_); }

    [[nodiscard]] bool asBool() const { return std::get<bool>(value_); }
    [[nodiscard]] double asNumber() const { return std::get<double>(value_); }
    [[nodiscard]] const std::string& asString() const { return std::get<std::string>(value_); }
    [[nodiscard]] const Array& asArray() const { return std::get<Array>(value_); }
    [[nodiscard]] const Object& asObject() const { return std::get<Object>(value_); }

    [[nodiscard]] const JsonValue* find(std::string_view key) const
    {
        if (!isObject()) {
            return nullptr;
        }
        const auto& object = asObject();
        const auto it = object.find(std::string(key));
        return it == object.end() ? nullptr : &it->second;
    }

    [[nodiscard]] std::string serialize() const;
    [[nodiscard]] static core::Result<JsonValue> parse(std::string_view text);

private:
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value_{nullptr};
};

} // namespace equilorien::coordination::detail
