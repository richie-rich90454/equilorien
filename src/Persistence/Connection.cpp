#include "Persistence/Connection.h"

#include "Persistence/Internal.h"
#include "Persistence/Statement.h"

#include "sqlite3.h"

#include <filesystem>
#include <utility>

namespace equilorien::persistence {

namespace {

int openFlags(OpenMode mode)
{
    switch (mode) {
    case OpenMode::ReadOnly:
        return SQLITE_OPEN_READONLY;
    case OpenMode::ReadWrite:
        return SQLITE_OPEN_READWRITE;
    case OpenMode::Create:
        return SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    }
    return SQLITE_OPEN_READWRITE;
}

const char* synchronousName(Synchronous level)
{
    switch (level) {
    case Synchronous::Off: return "OFF";
    case Synchronous::Normal: return "NORMAL";
    case Synchronous::Full: return "FULL";
    case Synchronous::Extra: return "EXTRA";
    }
    return "NORMAL";
}

} // namespace

Connection::~Connection()
{
    close();
}

Connection::Connection(Connection&& other) noexcept
    : db_(std::exchange(other.db_, nullptr)), path_(std::move(other.path_))
{
}

Connection& Connection::operator=(Connection&& other) noexcept
{
    if (this != &other) {
        close();
        db_ = std::exchange(other.db_, nullptr);
        path_ = std::move(other.path_);
    }
    return *this;
}

core::Result<Connection> Connection::open(const std::string& path, OpenMode mode,
                                          const ConnectionOptions& options)
{
    sqlite3* db = nullptr;
    const int rc = sqlite3_open_v2(path.c_str(), &db, openFlags(mode), nullptr);
    if (rc != SQLITE_OK) {
        core::Error error = detail::sqliteError(rc, db, "open database");
        if (db != nullptr) {
            sqlite3_close(db);
        }
        return error;
    }

    Connection connection;
    connection.db_ = db;
    connection.path_ = path;

    auto apply = [&](core::Status status) -> core::Status {
        if (!status) {
            connection.close();
        }
        return status;
    };

    if (core::Status status = apply(connection.setBusyTimeout(options.busyTimeoutMs)); !status) {
        return status.error();
    }
    if (options.foreignKeys) {
        if (core::Status status = apply(connection.setForeignKeys(true)); !status) {
            return status.error();
        }
    }
    if (!connection.isReadOnly()) {
        if (core::Status status = apply(connection.setSynchronous(options.synchronous)); !status) {
            return status.error();
        }
        if (options.useWal) {
            if (core::Status status = apply(connection.setJournalModeWal(true)); !status) {
                return status.error();
            }
        }
    }
    return connection;
}

void Connection::close()
{
    if (db_ != nullptr) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

bool Connection::isReadOnly() const noexcept
{
    return db_ != nullptr && sqlite3_db_readonly(db_, "main") == 1;
}

core::Result<Statement> Connection::prepare(const std::string& sql) const
{
    if (db_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "connection is closed", "prepare");
    }
    sqlite3_stmt* stmt = nullptr;
    const int rc = sqlite3_prepare_v2(db_, sql.c_str(), static_cast<int>(sql.size()), &stmt, nullptr);
    if (rc != SQLITE_OK) {
        return detail::sqliteError(rc, db_, "prepare statement");
    }
    return Statement(db_, stmt);
}

core::Status Connection::execute(const std::string& sql) const
{
    if (db_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "connection is closed", "execute");
    }
    char* message = nullptr;
    const int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &message);
    if (rc != SQLITE_OK) {
        core::Error error = detail::sqliteError(rc, db_, "execute");
        if (message != nullptr) {
            error.message = message;
            sqlite3_free(message);
        }
        return error;
    }
    return core::Status{};
}

core::Result<std::int64_t> Connection::queryInt64(const std::string& sql) const
{
    auto statement = prepare(sql);
    if (!statement) {
        return statement.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::NotFound, "query returned no rows", sql);
    }
    return statement.value().columnInt64(0);
}

std::int64_t Connection::lastInsertRowId() const
{
    return db_ != nullptr ? sqlite3_last_insert_rowid(db_) : 0;
}

int Connection::changes() const
{
    return db_ != nullptr ? sqlite3_changes(db_) : 0;
}

int Connection::totalChanges() const
{
    return db_ != nullptr ? sqlite3_total_changes(db_) : 0;
}

int Connection::errorCode() const
{
    return db_ != nullptr ? sqlite3_extended_errcode(db_) : SQLITE_MISUSE;
}

std::string Connection::errorMessage() const
{
    return db_ != nullptr ? sqlite3_errmsg(db_) : "connection is closed";
}

std::string Connection::describeError(int code) const
{
    const int actual = code < 0 ? errorCode() : code;
    return std::string(sqlite3_errstr(actual)) + ": " + errorMessage();
}

core::Status Connection::setBusyTimeout(int milliseconds)
{
    if (db_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "connection is closed", "busy timeout");
    }
    sqlite3_busy_timeout(db_, milliseconds);
    return core::Status{};
}

core::Status Connection::setForeignKeys(bool enabled)
{
    return execute(enabled ? "PRAGMA foreign_keys = ON" : "PRAGMA foreign_keys = OFF");
}

core::Status Connection::setJournalModeWal(bool enabled)
{
    if (isReadOnly()) {
        return core::Status{};
    }
    const std::string sql = enabled ? "PRAGMA journal_mode = WAL" : "PRAGMA journal_mode = DELETE";
    auto statement = prepare(sql);
    if (!statement) {
        return statement.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return core::Status{};
}

core::Status Connection::setSynchronous(Synchronous level)
{
    return execute(std::string("PRAGMA synchronous = ") + synchronousName(level));
}

core::Status Connection::setApplicationId(std::uint32_t applicationId)
{
    return execute("PRAGMA application_id = " + std::to_string(applicationId));
}

core::Result<std::uint32_t> Connection::applicationId() const
{
    auto value = queryInt64("PRAGMA application_id");
    if (!value) {
        return value.error();
    }
    return static_cast<std::uint32_t>(value.value());
}

core::Status Connection::setUserVersion(int version)
{
    return execute("PRAGMA user_version = " + std::to_string(version));
}

core::Result<int> Connection::userVersion() const
{
    auto value = queryInt64("PRAGMA user_version");
    if (!value) {
        return value.error();
    }
    return static_cast<int>(value.value());
}

core::Result<std::string> Connection::integrityCheck() const
{
    auto statement = prepare("PRAGMA integrity_check");
    if (!statement) {
        return statement.error();
    }
    std::string report;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        if (!report.empty()) {
            report += '\n';
        }
        report += statement.value().columnText(0);
    }
    return report;
}

core::Result<std::string> Connection::quickCheck() const
{
    auto statement = prepare("PRAGMA quick_check");
    if (!statement) {
        return statement.error();
    }
    std::string report;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        if (!report.empty()) {
            report += '\n';
        }
        report += statement.value().columnText(0);
    }
    return report;
}

core::Status Connection::checkpoint(CheckpointMode mode) const
{
    if (db_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "connection is closed", "checkpoint");
    }
    int logFrames = 0;
    int checkpointed = 0;
    const int rc = sqlite3_wal_checkpoint_v2(db_, nullptr, static_cast<int>(mode), &logFrames, &checkpointed);
    if (rc != SQLITE_OK) {
        return detail::sqliteError(rc, db_, "wal checkpoint");
    }
    return core::Status{};
}

bool Connection::hasPendingWalFrames() const
{
    if (path_.empty()) {
        return false;
    }
    std::error_code ec;
    const auto size = std::filesystem::file_size(detail::pathFromUtf8(path_ + "-wal"), ec);
    return !ec && size > 0;
}

core::Status Connection::backupTo(Connection& destination) const
{
    if (db_ == nullptr || destination.db_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "connection is closed", "backup");
    }
    sqlite3_backup* backup = sqlite3_backup_init(destination.db_, "main", db_, "main");
    if (backup == nullptr) {
        return detail::sqliteError(sqlite3_extended_errcode(destination.db_), destination.db_, "backup init");
    }
    int rc = SQLITE_OK;
    do {
        rc = sqlite3_backup_step(backup, -1);
        if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED) {
            sqlite3_sleep(20);
        }
    } while (rc == SQLITE_OK || rc == SQLITE_BUSY || rc == SQLITE_LOCKED);
    const int finishRc = sqlite3_backup_finish(backup);
    if (rc == SQLITE_DONE) {
        rc = finishRc;
    }
    if (rc != SQLITE_OK && rc != SQLITE_DONE) {
        return detail::sqliteError(rc, destination.db_, "backup");
    }
    return core::Status{};
}

} // namespace equilorien::persistence
