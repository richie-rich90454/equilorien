#pragma once

#include "Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace equilorien::interoperability {

// A JSON value (RFC 8259). Objects keep insertion order. The parser rejects
// duplicate keys by default and enforces explicit size/depth limits, because
// every document this module reads may come from an untrusted file.
class JsonValue {
public:
    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;

    enum class Type { Null, Boolean, Number, String, Array, Object };

    JsonValue() = default;
    JsonValue(std::nullptr_t) {} // NOLINT(google-explicit-constructor)
    JsonValue(bool value) : data_(value) {} // NOLINT(google-explicit-constructor)
    JsonValue(double value) : data_(value) {} // NOLINT(google-explicit-constructor)
    JsonValue(int value) : data_(static_cast<double>(value)) {} // NOLINT(google-explicit-constructor)
    JsonValue(std::int64_t value) : data_(static_cast<double>(value)) {} // NOLINT(google-explicit-constructor)
    JsonValue(std::string value) : data_(std::move(value)) {} // NOLINT(google-explicit-constructor)
    JsonValue(const char* value) : data_(std::string(value)) {} // NOLINT(google-explicit-constructor)
    JsonValue(Array value) : data_(std::move(value)) {} // NOLINT(google-explicit-constructor)
    JsonValue(Object value) : data_(std::move(value)) {} // NOLINT(google-explicit-constructor)

    [[nodiscard]] static JsonValue null() { return JsonValue(); }
    [[nodiscard]] static JsonValue array() { return JsonValue(Array{}); }
    [[nodiscard]] static JsonValue object() { return JsonValue(Object{}); }

    [[nodiscard]] Type type() const noexcept;
    [[nodiscard]] bool isNull() const noexcept { return std::holds_alternative<std::nullptr_t>(data_); }
    [[nodiscard]] bool isBoolean() const noexcept { return std::holds_alternative<bool>(data_); }
    [[nodiscard]] bool isNumber() const noexcept { return std::holds_alternative<double>(data_); }
    [[nodiscard]] bool isString() const noexcept { return std::holds_alternative<std::string>(data_); }
    [[nodiscard]] bool isArray() const noexcept { return std::holds_alternative<Array>(data_); }
    [[nodiscard]] bool isObject() const noexcept { return std::holds_alternative<Object>(data_); }

    [[nodiscard]] std::optional<bool> asBoolean() const;
    [[nodiscard]] std::optional<double> asNumber() const;
    // Only when the number is integral and exactly representable as int64.
    [[nodiscard]] std::optional<std::int64_t> asInteger() const;
    [[nodiscard]] const std::string* asString() const { return std::get_if<std::string>(&data_); }
    [[nodiscard]] const Array* asArray() const { return std::get_if<Array>(&data_); }
    [[nodiscard]] Array* asArray() { return std::get_if<Array>(&data_); }
    [[nodiscard]] const Object* asObject() const { return std::get_if<Object>(&data_); }
    [[nodiscard]] Object* asObject() { return std::get_if<Object>(&data_); }

    // First occurrence of a key, or nullptr. The reference lives as long as
    // this value is not mutated.
    [[nodiscard]] const JsonValue* find(std::string_view key) const;

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }

    // Builder helpers; convert this value to an object/array if needed and
    // return *this so calls can be chained.
    JsonValue& set(std::string key, JsonValue value);
    JsonValue& push(JsonValue value);

    friend bool operator==(const JsonValue&, const JsonValue&) = default;

private:
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data_{nullptr};
};

// Limits applied while parsing. Defaults are tuned for interchange documents,
// not for arbitrary multi-gigabyte data.
struct JsonLimits {
    std::size_t maxBytes = 8u * 1024u * 1024u;
    std::size_t maxDepth = 64;
    std::size_t maxStringBytes = 1024u * 1024u;
    std::size_t maxNodes = 1'000'000;
    bool allowDuplicateKeys = false;
};

// Parses exactly one JSON value. Errors carry a line/column context.
[[nodiscard]] core::Result<JsonValue> parseJson(std::string_view text, const JsonLimits& limits = {});

// Serializes a value. Non-finite numbers cannot be represented in JSON and are
// written as null (callers should not produce them).
[[nodiscard]] std::string serializeJson(const JsonValue& value, bool pretty = false);

} // namespace equilorien::interoperability
