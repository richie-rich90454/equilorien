#include "Persistence/Statement.h"

#include "Persistence/Internal.h"

#include "sqlite3.h"

#include <utility>

namespace equilorien::persistence {

Statement::Statement(sqlite3* db, sqlite3_stmt* stmt) : db_(db), stmt_(stmt) {}

Statement::~Statement()
{
    if (stmt_ != nullptr) {
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
    }
}

Statement::Statement(Statement&& other) noexcept
    : db_(std::exchange(other.db_, nullptr)), stmt_(std::exchange(other.stmt_, nullptr))
{
}

Statement& Statement::operator=(Statement&& other) noexcept
{
    if (this != &other) {
        if (stmt_ != nullptr) {
            sqlite3_finalize(stmt_);
        }
        db_ = std::exchange(other.db_, nullptr);
        stmt_ = std::exchange(other.stmt_, nullptr);
    }
    return *this;
}

core::Status Statement::finalize()
{
    if (stmt_ == nullptr) {
        return core::Status{};
    }
    const int rc = sqlite3_finalize(stmt_);
    stmt_ = nullptr;
    if (rc != SQLITE_OK) {
        return detail::sqliteError(rc, db_, "finalize statement");
    }
    return core::Status{};
}

void Statement::reset()
{
    if (stmt_ != nullptr) {
        sqlite3_reset(stmt_);
    }
}

void Statement::clearBindings()
{
    if (stmt_ != nullptr) {
        sqlite3_clear_bindings(stmt_);
    }
}

core::Status Statement::bind(int index, std::int64_t value)
{
    if (stmt_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "statement is not valid", "bind");
    }
    const int rc = sqlite3_bind_int64(stmt_, index, value);
    return rc == SQLITE_OK ? core::Status{} : detail::sqliteError(rc, db_, "bind integer");
}

core::Status Statement::bind(int index, int value)
{
    return bind(index, static_cast<std::int64_t>(value));
}

core::Status Statement::bind(int index, double value)
{
    if (stmt_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "statement is not valid", "bind");
    }
    const int rc = sqlite3_bind_double(stmt_, index, value);
    return rc == SQLITE_OK ? core::Status{} : detail::sqliteError(rc, db_, "bind double");
}

core::Status Statement::bind(int index, bool value)
{
    return bind(index, static_cast<std::int64_t>(value ? 1 : 0));
}

core::Status Statement::bind(int index, const std::string& value)
{
    return bind(index, std::string_view{value});
}

core::Status Statement::bind(int index, std::string_view value)
{
    if (stmt_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "statement is not valid", "bind");
    }
    const int rc = sqlite3_bind_text(stmt_, index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
    return rc == SQLITE_OK ? core::Status{} : detail::sqliteError(rc, db_, "bind text");
}

core::Status Statement::bind(int index, const char* value)
{
    return value != nullptr ? bind(index, std::string_view{value}) : bindNull(index);
}

core::Status Statement::bind(int index, const std::optional<std::string>& value)
{
    return value ? bind(index, *value) : bindNull(index);
}

core::Status Statement::bind(int index, const std::optional<std::int64_t>& value)
{
    return value ? bind(index, *value) : bindNull(index);
}

core::Status Statement::bindBlob(int index, const void* data, int size)
{
    if (stmt_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "statement is not valid", "bind");
    }
    const int rc = sqlite3_bind_blob(stmt_, index, data, size, SQLITE_TRANSIENT);
    return rc == SQLITE_OK ? core::Status{} : detail::sqliteError(rc, db_, "bind blob");
}

core::Status Statement::bindNull(int index)
{
    if (stmt_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "statement is not valid", "bind");
    }
    const int rc = sqlite3_bind_null(stmt_, index);
    return rc == SQLITE_OK ? core::Status{} : detail::sqliteError(rc, db_, "bind null");
}

core::Result<StepResult> Statement::step()
{
    if (stmt_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "statement is not valid", "step");
    }
    const int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) {
        return StepResult::Row;
    }
    if (rc == SQLITE_DONE) {
        return StepResult::Done;
    }
    return detail::sqliteError(rc, db_, "step");
}

int Statement::columnCount() const
{
    return stmt_ != nullptr ? sqlite3_column_count(stmt_) : 0;
}

std::string Statement::columnName(int index) const
{
    if (stmt_ == nullptr) {
        return {};
    }
    const char* name = sqlite3_column_name(stmt_, index);
    return name != nullptr ? name : std::string{};
}

bool Statement::columnIsNull(int index) const
{
    return stmt_ == nullptr || sqlite3_column_type(stmt_, index) == SQLITE_NULL;
}

std::int64_t Statement::columnInt64(int index) const
{
    return stmt_ != nullptr ? sqlite3_column_int64(stmt_, index) : 0;
}

double Statement::columnDouble(int index) const
{
    return stmt_ != nullptr ? sqlite3_column_double(stmt_, index) : 0.0;
}

std::string Statement::columnText(int index) const
{
    if (stmt_ == nullptr) {
        return {};
    }
    const auto* text = sqlite3_column_text(stmt_, index);
    const int bytes = sqlite3_column_bytes(stmt_, index);
    if (text == nullptr) {
        return {};
    }
    return std::string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes));
}

std::optional<std::string> Statement::columnTextOptional(int index) const
{
    if (columnIsNull(index)) {
        return std::nullopt;
    }
    return columnText(index);
}

std::optional<std::int64_t> Statement::columnInt64Optional(int index) const
{
    if (columnIsNull(index)) {
        return std::nullopt;
    }
    return columnInt64(index);
}

std::string Statement::columnBlob(int index) const
{
    if (stmt_ == nullptr) {
        return {};
    }
    const auto* data = static_cast<const char*>(sqlite3_column_blob(stmt_, index));
    const int bytes = sqlite3_column_bytes(stmt_, index);
    if (data == nullptr || bytes <= 0) {
        return {};
    }
    return std::string(data, static_cast<std::size_t>(bytes));
}

int Statement::parameterCount() const
{
    return stmt_ != nullptr ? sqlite3_bind_parameter_count(stmt_) : 0;
}

} // namespace equilorien::persistence
