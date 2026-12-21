#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace equilorien::scenarios {

enum class ValueKind {
    Absent,
    Boolean,
    Integer,
    Decimal,
    String,
    Duration,
    Date
};

// A scenario value is deliberately small and typed: a boolean is never read as
// an integer, and absence is distinct from zero or an empty string.
class Value {
public:
    using Storage =
        std::variant<std::monostate, bool, std::int64_t, double, std::string, core::Duration, core::LocalDate>;

    Value() = default;

    [[nodiscard]] static Value absent() { return Value{}; }
    [[nodiscard]] static Value boolean(bool value);
    [[nodiscard]] static Value integer(std::int64_t value);
    [[nodiscard]] static Value decimal(double value);
    [[nodiscard]] static Value text(std::string value);
    [[nodiscard]] static Value duration(core::Duration value);
    [[nodiscard]] static Value date(core::LocalDate value);

    [[nodiscard]] ValueKind kind() const noexcept;
    [[nodiscard]] bool isAbsent() const noexcept { return storage_.index() == 0; }
    [[nodiscard]] const Storage& storage() const noexcept { return storage_; }

    [[nodiscard]] std::optional<bool> asBoolean() const;
    [[nodiscard]] std::optional<std::int64_t> asInteger() const;
    [[nodiscard]] std::optional<double> asDecimal() const;
    // Integer and decimal values only; strings and booleans are not coerced.
    [[nodiscard]] std::optional<double> asNumber() const;
    [[nodiscard]] std::optional<std::string> asText() const;
    [[nodiscard]] std::optional<core::Duration> asDuration() const;
    [[nodiscard]] std::optional<core::LocalDate> asDate() const;

    [[nodiscard]] std::string describe() const;

    friend bool operator==(const Value&, const Value&) = default;

private:
    explicit Value(Storage storage) : storage_(std::move(storage)) {}

    Storage storage_;
};

} // namespace equilorien::scenarios
