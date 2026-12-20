#pragma once

#include "Core/Result.h"
#include "Persistence/Connection.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::persistence {

// Stable identity written into PRAGMA application_id. 'EQLR' in ASCII.
inline constexpr std::uint32_t kApplicationId = 0x45514C52u;
inline constexpr int kCurrentSchemaVersion = 3;

// What a file on disk actually is. Never initialize or overwrite a database
// merely because it ends in .db: unrelated files are reported, not adopted.
enum class DatabaseKind {
    Missing,            // no file at the path
    Unreadable,         // exists but cannot be opened (permissions, not a file, ...)
    Corrupted,          // SQLite header present but not a usable database
    Locked,             // another process holds a conflicting lock
    UnrelatedSqlite,    // valid SQLite, but not an Equilorien database
    OlderEquilorien,    // application_id matches, user_version < current
    CurrentEquilorien,  // application_id matches, user_version == current
    NewerEquilorien     // application_id matches, user_version > current
};

[[nodiscard]] const char* toString(DatabaseKind kind) noexcept;

struct DatabaseStatus {
    DatabaseKind kind{DatabaseKind::Missing};
    std::uint32_t applicationId{0};
    int userVersion{0};
    bool integrityChecked{false};
    bool integrityOk{false};
    std::string detail;

    [[nodiscard]] bool isEquilorien() const noexcept
    {
        return kind == DatabaseKind::OlderEquilorien || kind == DatabaseKind::CurrentEquilorien
            || kind == DatabaseKind::NewerEquilorien;
    }
    [[nodiscard]] bool isUsableCurrent() const noexcept { return kind == DatabaseKind::CurrentEquilorien; }
};

// Inspects a file without modifying it. Opens read-only.
core::Result<DatabaseStatus> inspectDatabase(const std::string& path, int busyTimeoutMs = 2000);

// --- creation and migration -------------------------------------------------

struct MigrationStep {
    int fromVersion;
    int toVersion;
    std::string description;
    std::string sql; // one or more statements; runs inside one transaction
};

// Ordered schema migrations shipped with the application.
[[nodiscard]] const std::vector<MigrationStep>& schemaMigrations();

struct MigrationOptions {
    int busyTimeoutMs{5000};
    // Directory for the pre-migration backup. Empty means "next to the file".
    std::string backupDirectory;
    // Additional steps appended after the built-in ones (used by tests to
    // exercise failure handling).
    std::vector<MigrationStep> extraSteps;
};

// Creates a brand-new database at `path`. Fails if anything already exists
// there; never overwrites.
core::Status createNewDatabase(const std::string& path, int busyTimeoutMs = 5000);

// Migrates an existing Equilorien database to the current schema version.
// Refuses unrelated, newer, corrupted or missing files. Takes a backup first.
// Returns the (possibly empty) path of the backup taken.
core::Result<std::optional<std::string>> migrateToLatest(const std::string& path,
                                                        const MigrationOptions& options = {});

// --- backup / transfer / restore --------------------------------------------

// Consistent online backup through the SQLite backup API.
core::Status backupDatabase(const std::string& sourcePath, const std::string& destinationPath);

struct TransferPackage {
    std::string path;
    DatabaseStatus status;
};

// Checkpoints the WAL, makes a consistent copy and verifies integrity of the
// copy. The source database is not modified apart from checkpointing.
core::Result<TransferPackage> prepareForTransfer(const std::string& sourcePath,
                                                 const std::string& destinationPath);

// Read-only description of what a restore would produce.
core::Result<DatabaseStatus> previewRestore(const std::string& backupPath);

// Restores a backup into a location that does not exist yet (or is empty).
// Never overwrites an existing database.
core::Status restoreToNewLocation(const std::string& backupPath, const std::string& targetPath);

// Full integrity check; returns the SQLite report ("ok" when healthy).
core::Result<std::string> integrityCheck(const std::string& path);

} // namespace equilorien::persistence
