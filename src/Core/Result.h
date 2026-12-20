#pragma once

#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace equilorien::core {

enum class ErrorCode {
    InvalidArgument,
    NotFound,
    Conflict,
    Unsupported,
    Database,
    Io,
    Parse,
    Validation,
    Cancelled,
    StaleResult,
    Infeasible,
    ResourceExhausted,
    Internal
};

struct Error {
    ErrorCode code = ErrorCode::Internal;
    std::string message;
    std::string context;

    [[nodiscard]] std::string describe() const
    {
        if (context.empty()) {
            return message;
        }
        return context + ": " + message;
    }
};

template <typename T>
class Result {
public:
    Result(T value) : value_(std::move(value)) {}     // NOLINT(google-explicit-constructor)
    Result(Error error) : value_(std::move(error)) {} // NOLINT(google-explicit-constructor)

    [[nodiscard]] bool hasValue() const noexcept { return std::holds_alternative<T>(value_); }
    [[nodiscard]] explicit operator bool() const noexcept { return hasValue(); }

    [[nodiscard]] const T& value() const { return std::get<T>(value_); }
    [[nodiscard]] T& value() { return std::get<T>(value_); }
    [[nodiscard]] T take() { return std::move(std::get<T>(value_)); }

    [[nodiscard]] const Error& error() const { return std::get<Error>(value_); }

private:
    std::variant<T, Error> value_;
};

// Result<void> replacement for operations that only report success or failure.
class Status {
public:
    Status() = default;
    Status(Error error) : error_(std::move(error)) {} // NOLINT(google-explicit-constructor)

    [[nodiscard]] bool ok() const noexcept { return !error_.has_value(); }
    [[nodiscard]] explicit operator bool() const noexcept { return ok(); }
    [[nodiscard]] const Error& error() const { return *error_; }

private:
    std::optional<Error> error_;
};

inline Error makeError(ErrorCode code, std::string message, std::string context = {})
{
    return Error{code, std::move(message), std::move(context)};
}

} // namespace equilorien::core
