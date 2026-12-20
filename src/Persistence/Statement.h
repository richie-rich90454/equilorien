#pragma once

#include "Core/Result.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace equilorien::persistence {

class Connection;

enum class StepResult { Row, Done };

// RAII wrapper over a prepared statement. Parameters are 1-based, columns are
// 0-based, exactly like the SQLite C API.
class Statement {
public:
    Statement() = default;
    ~Statement();

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    Statement(Statement&& other) noexcept;
    Statement& operator=(Statement&& other) noexcept;

    [[nodiscard]] bool isValid() const noexcept { return stmt_ != nullptr; }
    [[nodiscard]] sqlite3_stmt* handle() const noexcept { return stmt_; }

    core::Status finalize();
    void reset();
    void clearBindings();

    // --- binding -----------------------------------------------------------
    core::Status bind(int index, std::int64_t value);
    core::Status bind(int index, int value);
    core::Status bind(int index, double value);
    core::Status bind(int index, bool value);
    core::Status bind(int index, const std::string& value);
    core::Status bind(int index, std::string_view value);
    core::Status bind(int index, const char* value);
    core::Status bind(int index, const std::optional<std::string>& value);
    core::Status bind(int index, const std::optional<std::int64_t>& value);
    // Binary-safe: the bytes are copied by SQLite (SQLITE_TRANSIENT).
    core::Status bindBlob(int index, const void* data, int size);
    core::Status bindNull(int index);
    template <typename T>
    core::Status bindOptional(int index, const std::optional<T>& value)
    {
        return value ? bind(index, *value) : bindNull(index);
    }

    // --- execution ---------------------------------------------------------
    core::Result<StepResult> step();

    // --- column access -----------------------------------------------------
    [[nodiscard]] int columnCount() const;
    [[nodiscard]] std::string columnName(int index) const;
    [[nodiscard]] bool columnIsNull(int index) const;
    [[nodiscard]] std::int64_t columnInt64(int index) const;
    [[nodiscard]] double columnDouble(int index) const;
    [[nodiscard]] std::string columnText(int index) const;
    [[nodiscard]] std::optional<std::string> columnTextOptional(int index) const;
    [[nodiscard]] std::optional<std::int64_t> columnInt64Optional(int index) const;
    // Binary-safe column text (BLOB columns included). Empty on NULL.
    [[nodiscard]] std::string columnBlob(int index) const;

    [[nodiscard]] int parameterCount() const;

private:
    friend class Connection;
    Statement(sqlite3* db, sqlite3_stmt* stmt);

    sqlite3* db_{nullptr};
    sqlite3_stmt* stmt_{nullptr};
};

} // namespace equilorien::persistence
