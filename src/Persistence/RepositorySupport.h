#pragma once

// Helpers shared by the repository implementation files. Header-only so each
// translation unit can use them without linking a new library.

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Uuid.h"
#include "Persistence/Connection.h"
#include "Persistence/Internal.h"
#include "Persistence/Statement.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace equilorien::persistence::detail {

inline core::Instant ensureTimestamp(core::Instant value)
{
    return value.time_since_epoch().count() == 0 ? now() : value;
}

inline std::optional<std::int64_t> optionalSeconds(const std::optional<core::Instant>& value)
{
    if (!value) {
        return std::nullopt;
    }
    return toEpochSeconds(*value);
}

inline std::optional<core::Instant> optionalInstant(const std::optional<std::int64_t>& value)
{
    if (!value) {
        return std::nullopt;
    }
    return fromEpochSeconds(*value);
}

// NULL and 0.0 are different answers; keep them apart.
inline std::optional<double> optionalDouble(const Statement& statement, int index)
{
    if (statement.columnIsNull(index)) {
        return std::nullopt;
    }
    return statement.columnDouble(index);
}

inline std::string generatedId(std::string id)
{
    return id.empty() ? core::generateUuidV4() : std::move(id);
}

inline core::Status validateUuid(const std::string& id, const char* table)
{
    if (!core::isUuid(id)) {
        return core::makeError(core::ErrorCode::InvalidArgument, "identifier is not a UUID", table);
    }
    return core::Status{};
}

// Used by tables without a revision column: an update that matched no row is a
// missing row, not a silent success.
inline core::Status requireChanged(const Connection& connection, const char* what, const std::string& id)
{
    if (connection.changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, std::string("no such ") + what, id);
    }
    return core::Status{};
}

// Sequential, 1-based parameter binding that reports the first failure.
class Binder {
public:
    explicit Binder(Statement& statement) : statement_(&statement) {}

    Binder& operator()(const std::string& value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(const char* value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(std::int64_t value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(int value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(double value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(bool value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(const std::optional<std::string>& value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(const std::optional<std::int64_t>& value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(const std::optional<core::Instant>& value)
    {
        forward(statement_->bind(index_++, optionalSeconds(value)));
        return *this;
    }
    Binder& operator()(const std::optional<double>& value)
    {
        forward(value ? statement_->bind(index_++, *value) : statement_->bindNull(index_++));
        return *this;
    }

    [[nodiscard]] bool ok() const { return error_.has_value() == false; }
    [[nodiscard]] const core::Error& error() const { return *error_; }

private:
    void forward(core::Status status)
    {
        if (!status && !error_) {
            error_ = status.error();
        }
    }

    Statement* statement_;
    int index_{1};
    std::optional<core::Error> error_;
};

} // namespace equilorien::persistence::detail
