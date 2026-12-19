#include "Persistence/Internal.h"

#include "sqlite3.h"

namespace equilorien::persistence::detail {

core::Error sqliteError(int code, sqlite3* db, std::string context)
{
    std::string message = db != nullptr ? sqlite3_errmsg(db) : sqlite3_errstr(code);
    core::ErrorCode mapped = core::ErrorCode::Database;
    switch (code & 0xFF) {
    case SQLITE_BUSY:
    case SQLITE_LOCKED:
        mapped = core::ErrorCode::Conflict;
        break;
    case SQLITE_READONLY:
    case SQLITE_PERM:
    case SQLITE_AUTH:
        mapped = core::ErrorCode::Unsupported;
        break;
    case SQLITE_CANTOPEN:
    case SQLITE_IOERR:
    case SQLITE_FULL:
        mapped = core::ErrorCode::Io;
        break;
    case SQLITE_CONSTRAINT:
        mapped = (code == SQLITE_CONSTRAINT_UNIQUE || code == SQLITE_CONSTRAINT_PRIMARYKEY)
                     ? core::ErrorCode::Conflict
                     : core::ErrorCode::Validation;
        break;
    case SQLITE_MISUSE:
    case SQLITE_RANGE:
        mapped = core::ErrorCode::InvalidArgument;
        break;
    case SQLITE_NOTADB:
    case SQLITE_CORRUPT:
    default:
        mapped = core::ErrorCode::Database;
        break;
    }
    return core::Error{mapped, std::move(message), std::move(context)};
}

std::int64_t toEpochSeconds(core::Instant instant)
{
    return static_cast<std::int64_t>(instant.time_since_epoch().count());
}

core::Instant fromEpochSeconds(std::int64_t seconds)
{
    return core::Instant{std::chrono::seconds{seconds}};
}

core::Instant now()
{
    return std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now());
}

} // namespace equilorien::persistence::detail
