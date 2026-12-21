#include "Scenarios/Value.h"

#include <iomanip>
#include <sstream>
#include <utility>

namespace equilorien::scenarios {

Value Value::boolean(bool value)
{
    return Value(Storage{value});
}

Value Value::integer(std::int64_t value)
{
    return Value(Storage{value});
}

Value Value::decimal(double value)
{
    return Value(Storage{value});
}

Value Value::text(std::string value)
{
    return Value(Storage{std::move(value)});
}

Value Value::duration(core::Duration value)
{
    return Value(Storage{value});
}

Value Value::date(core::LocalDate value)
{
    return Value(Storage{value});
}

ValueKind Value::kind() const noexcept
{
    switch (storage_.index()) {
    case 0:
        return ValueKind::Absent;
    case 1:
        return ValueKind::Boolean;
    case 2:
        return ValueKind::Integer;
    case 3:
        return ValueKind::Decimal;
    case 4:
        return ValueKind::String;
    case 5:
        return ValueKind::Duration;
    case 6:
        return ValueKind::Date;
    default:
        return ValueKind::Absent;
    }
}

std::optional<bool> Value::asBoolean() const
{
    if (const auto* value = std::get_if<bool>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<std::int64_t> Value::asInteger() const
{
    if (const auto* value = std::get_if<std::int64_t>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<double> Value::asDecimal() const
{
    if (const auto* value = std::get_if<double>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<double> Value::asNumber() const
{
    if (const auto integer = asInteger()) {
        return static_cast<double>(*integer);
    }
    return asDecimal();
}

std::optional<std::string> Value::asText() const
{
    if (const auto* value = std::get_if<std::string>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<core::Duration> Value::asDuration() const
{
    if (const auto* value = std::get_if<core::Duration>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<core::LocalDate> Value::asDate() const
{
    if (const auto* value = std::get_if<core::LocalDate>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::string Value::describe() const
{
    if (isAbsent()) {
        return "absent";
    }
    if (const auto boolean = asBoolean()) {
        return *boolean ? "true" : "false";
    }
    if (const auto integer = asInteger()) {
        return std::to_string(*integer);
    }
    if (const auto decimal = asDecimal()) {
        std::ostringstream stream;
        stream << std::setprecision(15) << *decimal;
        return stream.str();
    }
    if (const auto text = asText()) {
        return *text;
    }
    if (const auto duration = asDuration()) {
        return std::to_string(duration->seconds()) + "s";
    }
    if (const auto date = asDate()) {
        return date->toIsoString();
    }
    return "absent";
}

} // namespace equilorien::scenarios
