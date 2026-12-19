#pragma once

#include "Core/Result.h"

#include <cstdint>
#include <memory>
#include <string>

struct sqlite3;

namespace equilorien::persistence {

class Statement;

enum class OpenMode {
    ReadOnly,
    ReadWrite, // file must already exist
    Create     // create the file when it does not exist
};

enum class Synchronous { Off, Normal, Full, Extra };

enum class CheckpointMode { Passive, Full, Restart, Truncate };

struct ConnectionOptions {
    int busyTimeoutMs{5000};
    bool foreignKeys{true};
    // WAL is only requested for read-write connections. Read-only connections
    // inherit whatever the file already uses.
    bool useWal{true};
    Synchronous synchronous{Synchronous::Normal};
};

// RAII owner of one sqlite3 connection. Move-only: a connection is never
// shared between threads and never copied.
class Connection {
public:
    Connection() = default;
    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&& other) noexcept;
    Connection& operator=(Connection&& other) noexcept;

    static core::Result<Connection> open(const std::string& path, OpenMode mode,
                                         const ConnectionOptions& options = {});

    [[nodiscard]] bool isOpen() const noexcept { return db_ != nullptr; }
    [[nodiscard]] bool isReadOnly() const noexcept;
    [[nodiscard]] sqlite3* handle() const noexcept { return db_; }
    void close();

    [[nodiscard]] const std::string& path() const noexcept { return path_; }

    // --- statement helpers -------------------------------------------------
    core::Result<Statement> prepare(const std::string& sql) const;
    // Runs one or more statements without result rows.
    core::Status execute(const std::string& sql) const;
    core::Result<std::int64_t> queryInt64(const std::string& sql) const;

    [[nodiscard]] std::int64_t lastInsertRowId() const;
    [[nodiscard]] int changes() const;
    [[nodiscard]] int totalChanges() const;

    [[nodiscard]] int errorCode() const;
    [[nodiscard]] std::string errorMessage() const;
    [[nodiscard]] std::string describeError(int code = -1) const;

    // --- policy ------------------------------------------------------------
    core::Status setBusyTimeout(int milliseconds);
    core::Status setForeignKeys(bool enabled);
    core::Status setJournalModeWal(bool enabled);
    core::Status setSynchronous(Synchronous level);
    core::Status setApplicationId(std::uint32_t applicationId);
    core::Result<std::uint32_t> applicationId() const;
    core::Status setUserVersion(int version);
    core::Result<int> userVersion() const;

    // Returns true when PRAGMA integrity_check reports "ok".
    core::Result<std::string> integrityCheck() const;
    core::Result<std::string> quickCheck() const;

    // Checkpoints the WAL into the main database file.
    core::Status checkpoint(CheckpointMode mode = CheckpointMode::Truncate) const;
    [[nodiscard]] bool hasPendingWalFrames() const;

    // Online backup through the SQLite backup API (never a file copy).
    core::Status backupTo(Connection& destination) const;

private:
    sqlite3* db_{nullptr};
    std::string path_;
};

} // namespace equilorien::persistence
