#include "Persistence/Database.h"

#include "Persistence/Internal.h"
#include "Persistence/Schema.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include "sqlite3.h"

#include <filesystem>
#include <system_error>
#include <vector>

namespace equilorien::persistence {

namespace fs = std::filesystem;

const char* toString(DatabaseKind kind) noexcept
{
    switch (kind) {
    case DatabaseKind::Missing: return "missing";
    case DatabaseKind::Unreadable: return "unreadable";
    case DatabaseKind::Corrupted: return "corrupted";
    case DatabaseKind::Locked: return "locked";
    case DatabaseKind::UnrelatedSqlite: return "unrelated sqlite database";
    case DatabaseKind::OlderEquilorien: return "older Equilorien database";
    case DatabaseKind::CurrentEquilorien: return "current Equilorien database";
    case DatabaseKind::NewerEquilorien: return "newer Equilorien database";
    }
    return "unknown";
}

namespace {

// Classifies a failure that happened while reading the database header.
DatabaseKind classifyHeaderFailure(const Connection& connection, const core::Error& error)
{
    const int code = connection.errorCode() & 0xFF;
    if (code == SQLITE_BUSY || code == SQLITE_LOCKED) {
        return DatabaseKind::Locked;
    }
    if (code == SQLITE_NOTADB || code == SQLITE_CORRUPT) {
        return DatabaseKind::Corrupted;
    }
    if (error.code == core::ErrorCode::Io) {
        return DatabaseKind::Unreadable;
    }
    return DatabaseKind::Unreadable;
}

std::string timestampSuffix()
{
    return std::to_string(detail::toEpochSeconds(detail::now()));
}

core::Status applyMigrationSteps(Connection& connection, const std::vector<MigrationStep>& steps,
                                 int startVersion, int& endVersion)
{
    int current = startVersion;
    for (const auto& step : steps) {
        if (step.fromVersion != current) {
            continue;
        }
        auto transaction = Transaction::begin(connection, TransactionMode::Immediate);
        if (!transaction) {
            return transaction.error();
        }
        if (core::Status executed = connection.execute(step.sql); !executed) {
            return executed; // ~Transaction rolls back
        }
        if (core::Status recorded = connection.execute(
                "INSERT INTO schema_migrations(version, description) VALUES ("
                + std::to_string(step.toVersion) + ", '" + step.description + "')");
            !recorded) {
            return recorded;
        }
        if (core::Status versioned = connection.setUserVersion(step.toVersion); !versioned) {
            return versioned;
        }
        if (core::Status committed = transaction.value().commit(); !committed) {
            return committed;
        }
        current = step.toVersion;
    }
    endVersion = current;
    return core::Status{};
}

std::vector<MigrationStep> allSteps(const MigrationOptions& options)
{
    std::vector<MigrationStep> steps = schemaMigrations();
    steps.insert(steps.end(), options.extraSteps.begin(), options.extraSteps.end());
    return steps;
}

} // namespace

const std::vector<MigrationStep>& schemaMigrations()
{
    static const std::vector<MigrationStep> steps{
        MigrationStep{0, 1, "initial schema", schemaV1Sql()},
        MigrationStep{1, 2, "repository detail columns", schemaV2Sql()},
        MigrationStep{2, 3, "external calendar identity and attachment detail", schemaV3Sql()},
        MigrationStep{3, 4, "follow-up tracking", schemaV4Sql()},
        MigrationStep{4, 5, "coordination profiles and assignments", schemaV5Sql()},
        MigrationStep{5, 6, "appointments and deadlines", schemaV6Sql()},
    };
    return steps;
}

core::Result<DatabaseStatus> inspectDatabase(const std::string& path, int busyTimeoutMs)
{
    DatabaseStatus status;
    std::error_code ec;
    if (!fs::exists(detail::pathFromUtf8(path), ec) || ec) {
        status.kind = DatabaseKind::Missing;
        status.detail = "no database file at path";
        return status;
    }
    if (!fs::is_regular_file(detail::pathFromUtf8(path), ec)) {
        status.kind = DatabaseKind::Unreadable;
        status.detail = "path is not a regular file";
        return status;
    }

    ConnectionOptions options;
    options.busyTimeoutMs = busyTimeoutMs;
    options.useWal = false; // inspection must never change the file's journal mode
    auto connection = Connection::open(path, OpenMode::ReadOnly, options);
    if (!connection) {
        status.kind = DatabaseKind::Unreadable;
        status.detail = connection.error().describe();
        return status;
    }
    Connection& db = connection.value();

    auto applicationId = db.applicationId();
    if (!applicationId) {
        status.kind = classifyHeaderFailure(db, applicationId.error());
        status.detail = applicationId.error().describe();
        return status;
    }
    status.applicationId = applicationId.value();

    auto userVersion = db.userVersion();
    if (!userVersion) {
        status.kind = classifyHeaderFailure(db, userVersion.error());
        status.detail = userVersion.error().describe();
        return status;
    }
    status.userVersion = static_cast<int>(userVersion.value());

    auto quickCheck = db.quickCheck();
    if (quickCheck) {
        status.integrityChecked = true;
        status.integrityOk = quickCheck.value() == "ok";
        if (!status.integrityOk) {
            status.kind = DatabaseKind::Corrupted;
            status.detail = quickCheck.value();
            return status;
        }
    } else {
        status.kind = classifyHeaderFailure(db, quickCheck.error());
        status.detail = quickCheck.error().describe();
        return status;
    }

    if (status.applicationId != kApplicationId) {
        status.kind = DatabaseKind::UnrelatedSqlite;
        status.detail = "valid SQLite database without the Equilorien application id";
    } else if (status.userVersion < kCurrentSchemaVersion) {
        status.kind = DatabaseKind::OlderEquilorien;
        status.detail = "schema version " + std::to_string(status.userVersion) + " needs migration";
    } else if (status.userVersion == kCurrentSchemaVersion) {
        status.kind = DatabaseKind::CurrentEquilorien;
        status.detail = "up to date";
    } else {
        status.kind = DatabaseKind::NewerEquilorien;
        status.detail = "schema version " + std::to_string(status.userVersion)
            + " is newer than supported version " + std::to_string(kCurrentSchemaVersion);
    }
    return status;
}

core::Status createNewDatabase(const std::string& path, int busyTimeoutMs)
{
    std::error_code ec;
    if (fs::exists(detail::pathFromUtf8(path), ec)) {
        return core::makeError(core::ErrorCode::Conflict,
                               "a file already exists at this path; refusing to overwrite", path);
    }

    ConnectionOptions options;
    options.busyTimeoutMs = busyTimeoutMs;
    auto connection = Connection::open(path, OpenMode::Create, options);
    if (!connection) {
        return connection.error();
    }

    Connection& db = connection.value();
    auto fail = [&](core::Status status) -> core::Status {
        db.close();
        std::error_code ignored;
        fs::remove(detail::pathFromUtf8(path), ignored);
        return status;
    };

    if (core::Status set = db.setApplicationId(kApplicationId); !set) {
        return fail(set);
    }
    if (core::Status set = db.setUserVersion(0); !set) {
        return fail(set);
    }

    int version = 0;
    if (core::Status migrated = applyMigrationSteps(db, schemaMigrations(), 0, version); !migrated) {
        return fail(migrated);
    }
    if (version != kCurrentSchemaVersion) {
        return fail(core::makeError(core::ErrorCode::Internal, "schema did not reach the current version",
                                    path));
    }
    return core::Status{};
}

core::Result<std::optional<std::string>> migrateToLatest(const std::string& path,
                                                        const MigrationOptions& options)
{
    auto inspected = inspectDatabase(path, options.busyTimeoutMs);
    if (!inspected) {
        return inspected.error();
    }
    const DatabaseStatus& status = inspected.value();
    switch (status.kind) {
    case DatabaseKind::CurrentEquilorien:
        if (options.extraSteps.empty()) {
            return std::optional<std::string>{};
        }
        break; // extra steps (test-only) still run from the current version
    case DatabaseKind::OlderEquilorien:
        break;
    case DatabaseKind::NewerEquilorien:
        return core::makeError(core::ErrorCode::Unsupported,
                               "database was written by a newer version of Equilorien", path);
    case DatabaseKind::UnrelatedSqlite:
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "file is a SQLite database but not an Equilorien database; refusing to modify",
                               path);
    case DatabaseKind::Corrupted:
        return core::makeError(core::ErrorCode::Database, "database is corrupted: " + status.detail, path);
    case DatabaseKind::Locked:
        return core::makeError(core::ErrorCode::Conflict, "database is locked by another process", path);
    case DatabaseKind::Unreadable:
        return core::makeError(core::ErrorCode::Io, "database is unreadable: " + status.detail, path);
    case DatabaseKind::Missing:
        return core::makeError(core::ErrorCode::NotFound,
                               "no database file; use createNewDatabase for a new database", path);
    }

    ConnectionOptions connectionOptions;
    connectionOptions.busyTimeoutMs = options.busyTimeoutMs;
    auto connection = Connection::open(path, OpenMode::ReadWrite, connectionOptions);
    if (!connection) {
        return connection.error();
    }
    Connection& db = connection.value();

    // A backup before migrating: even a rollback bug then cannot lose data.
    const fs::path databasePath = detail::pathFromUtf8(path);
    const std::string backupDirectory = options.backupDirectory.empty()
        ? detail::pathToUtf8(databasePath.parent_path())
        : options.backupDirectory;
    const fs::path backupPath = detail::pathFromUtf8(backupDirectory)
        / (detail::pathToUtf8(databasePath.filename()) + ".pre-migration-v" + std::to_string(status.userVersion)
           + "-" + timestampSuffix() + ".db");
    if (core::Status backedUp = backupDatabase(path, detail::pathToUtf8(backupPath)); !backedUp) {
        return backedUp.error();
    }

    int version = status.userVersion;
    if (core::Status migrated = applyMigrationSteps(db, allSteps(options), version, version); !migrated) {
        return migrated.error();
    }
    if (version < kCurrentSchemaVersion) {
        return core::makeError(core::ErrorCode::Internal, "no migration path to the current schema version",
                               path);
    }
    return std::optional<std::string>{backupPath.string()};
}

core::Status backupDatabase(const std::string& sourcePath, const std::string& destinationPath)
{
    std::error_code ec;
    if (fs::exists(detail::pathFromUtf8(destinationPath), ec)) {
        return core::makeError(core::ErrorCode::Conflict,
                               "backup destination already exists; refusing to overwrite", destinationPath);
    }

    ConnectionOptions readOptions;
    readOptions.useWal = false;
    auto source = Connection::open(sourcePath, OpenMode::ReadOnly, readOptions);
    if (!source) {
        return source.error();
    }

    ConnectionOptions writeOptions;
    writeOptions.useWal = false;
    auto destination = Connection::open(destinationPath, OpenMode::Create, writeOptions);
    if (!destination) {
        return destination.error();
    }

    if (core::Status copied = source.value().backupTo(destination.value()); !copied) {
        destination.value().close();
        fs::remove(detail::pathFromUtf8(destinationPath), ec);
        return copied;
    }
    return core::Status{};
}

core::Result<TransferPackage> prepareForTransfer(const std::string& sourcePath,
                                                 const std::string& destinationPath)
{
    ConnectionOptions options;
    auto source = Connection::open(sourcePath, OpenMode::ReadWrite, options);
    if (!source) {
        return source.error();
    }
    // Fold the WAL into the main file so the copy is complete on its own.
    if (core::Status checkpointed = source.value().checkpoint(CheckpointMode::Truncate); !checkpointed) {
        return checkpointed.error();
    }

    if (core::Status backedUp = backupDatabase(sourcePath, destinationPath); !backedUp) {
        return backedUp.error();
    }

    auto inspected = inspectDatabase(destinationPath);
    if (!inspected) {
        return inspected.error();
    }
    if (!inspected.value().integrityOk) {
        return core::makeError(core::ErrorCode::Database, "transfer copy failed its integrity check",
                               destinationPath);
    }
    return TransferPackage{destinationPath, inspected.value()};
}

core::Result<DatabaseStatus> previewRestore(const std::string& backupPath)
{
    auto inspected = inspectDatabase(backupPath);
    if (!inspected) {
        return inspected.error();
    }
    if (inspected.value().kind == DatabaseKind::Corrupted) {
        return core::makeError(core::ErrorCode::Database, "backup is corrupted: " + inspected.value().detail,
                               backupPath);
    }
    return inspected.value();
}

core::Status restoreToNewLocation(const std::string& backupPath, const std::string& targetPath)
{
    std::error_code ec;
    if (fs::exists(detail::pathFromUtf8(targetPath), ec)) {
        const auto size = fs::file_size(detail::pathFromUtf8(targetPath), ec);
        if (ec || size != 0) {
            return core::makeError(core::ErrorCode::Conflict,
                                   "restore target already contains data; refusing to overwrite", targetPath);
        }
    }

    ConnectionOptions readOptions;
    readOptions.useWal = false;
    auto source = Connection::open(backupPath, OpenMode::ReadOnly, readOptions);
    if (!source) {
        return source.error();
    }
    ConnectionOptions writeOptions;
    writeOptions.useWal = false;
    auto destination = Connection::open(targetPath, OpenMode::Create, writeOptions);
    if (!destination) {
        return destination.error();
    }
    if (core::Status copied = source.value().backupTo(destination.value()); !copied) {
        destination.value().close();
        fs::remove(detail::pathFromUtf8(targetPath), ec);
        return copied;
    }
    auto check = destination.value().integrityCheck();
    if (!check) {
        destination.value().close();
        fs::remove(detail::pathFromUtf8(targetPath), ec);
        return check.error();
    }
    if (check.value() != "ok") {
        destination.value().close();
        fs::remove(detail::pathFromUtf8(targetPath), ec);
        return core::makeError(core::ErrorCode::Database, "restored database failed integrity check: "
                                                              + check.value(),
                               targetPath);
    }
    return core::Status{};
}

core::Result<std::string> integrityCheck(const std::string& path)
{
    ConnectionOptions options;
    options.useWal = false;
    auto connection = Connection::open(path, OpenMode::ReadOnly, options);
    if (!connection) {
        return connection.error();
    }
    return connection.value().integrityCheck();
}

} // namespace equilorien::persistence
