#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Schema.h"
#include "Persistence/Statement.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <filesystem>
#include <vector>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

bool tableExists(Connection& connection, const std::string& name)
{
    auto statement =
        connection.prepare("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name = ?");
    if (!statement) {
        return false;
    }
    if (!statement.value().bind(1, name).ok()) {
        return false;
    }
    auto row = statement.value().step();
    return row.hasValue() && row.value() == StepResult::Row && statement.value().columnInt64(0) == 1;
}

std::vector<std::string> preMigrationBackups(const std::filesystem::path& directory)
{
    std::vector<std::string> result;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const std::string name = entry.path().filename().string();
        if (name.find(".pre-migration-") != std::string::npos) {
            result.push_back(entry.path().string());
        }
    }
    return result;
}

} // namespace

TEST(migratesVersionZeroToCurrentSchema)
{
    testing::TempDir dir;
    const std::string path = dir.file("v0.db");
    {
        auto connection = Connection::open(path, OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().setApplicationId(kApplicationId).ok());
        EXPECT_TRUE(connection.value().setUserVersion(0).ok());
    }

    auto migrated = migrateToLatest(path);
    EXPECT_TRUE(migrated.hasValue());
    EXPECT_TRUE(migrated.value().has_value()); // a backup was taken
    EXPECT_TRUE(std::filesystem::exists(migrated.value().value()));

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::CurrentEquilorien);

    auto connection = Connection::open(path, OpenMode::ReadOnly);
    EXPECT_TRUE(connection.hasValue());
    EXPECT_TRUE(tableExists(connection.value(), "responsibilities"));
    EXPECT_TRUE(tableExists(connection.value(), "courses"));
    EXPECT_TRUE(tableExists(connection.value(), "calendar_events"));
    EXPECT_TRUE(tableExists(connection.value(), "preferences"));
    EXPECT_TRUE(tableExists(connection.value(), "schema_migrations"));

    auto recorded = connection.value().queryInt64("SELECT COUNT(*) FROM schema_migrations WHERE version = 1");
    EXPECT_TRUE(recorded.hasValue());
    EXPECT_EQ(recorded.value(), std::int64_t{1});
}

TEST(failedMigrationRollsBackAndKeepsOriginalDatabase)
{
    testing::TempDir dir;
    const std::string path = dir.file("failing.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    {
        auto connection = Connection::open(path, OpenMode::ReadWrite);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('keep', 'me')").ok());
    }

    MigrationOptions options;
    options.extraSteps.push_back(MigrationStep{
        kCurrentSchemaVersion, kCurrentSchemaVersion + 1, "partially broken",
        "ALTER TABLE preferences ADD COLUMN extra TEXT; CREATE TABLE broken (this is not valid sql"});

    auto migrated = migrateToLatest(path, options);
    EXPECT_FALSE(migrated.hasValue());

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::CurrentEquilorien);
    EXPECT_EQ(inspected.value().userVersion, kCurrentSchemaVersion);

    auto connection = Connection::open(path, OpenMode::ReadOnly);
    EXPECT_TRUE(connection.hasValue());
    // The first statement of the failed step was rolled back too.
    auto extraColumn = connection.value().prepare("SELECT extra FROM preferences");
    EXPECT_FALSE(extraColumn.hasValue());
    auto kept = connection.value().queryInt64("SELECT COUNT(*) FROM preferences WHERE key = 'keep'");
    EXPECT_TRUE(kept.hasValue());
    EXPECT_EQ(kept.value(), std::int64_t{1});

    // A pre-migration backup exists next to the database.
    EXPECT_EQ(preMigrationBackups(dir.path()).size(), std::size_t{1});

    // The database is still fully usable afterwards.
    EXPECT_TRUE(connection.value().prepare("SELECT COUNT(*) FROM responsibilities").hasValue());
}

TEST(successfulCustomMigrationUpdatesVersion)
{
    testing::TempDir dir;
    const std::string path = dir.file("custom.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    MigrationOptions options;
    options.extraSteps.push_back(MigrationStep{
        kCurrentSchemaVersion, kCurrentSchemaVersion + 1, "add scratch table",
        "CREATE TABLE scratch (id TEXT PRIMARY KEY) STRICT"});

    auto migrated = migrateToLatest(path, options);
    EXPECT_TRUE(migrated.hasValue());

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    // The extra version is newer than this build supports, and that is reported honestly.
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::NewerEquilorien);
    EXPECT_EQ(inspected.value().userVersion, kCurrentSchemaVersion + 1);
}

TEST(migratesVersionTwoToCurrentAdditively)
{
    testing::TempDir dir;
    const std::string path = dir.file("v2.db");
    {
        auto connection = Connection::open(path, OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().setApplicationId(kApplicationId).ok());
        EXPECT_TRUE(connection.value().setUserVersion(0).ok());
        EXPECT_TRUE(connection.value().execute(schemaV1Sql()).ok());
        EXPECT_TRUE(connection.value().execute(schemaV2Sql()).ok());
        EXPECT_TRUE(connection.value().setUserVersion(2).ok());
        EXPECT_TRUE(connection.value()
                        .execute("INSERT INTO preferences(key, value) VALUES('kept', 'across migration')")
                        .ok());
        EXPECT_TRUE(connection.value()
                        .execute("INSERT INTO calendars(id, name, is_default) VALUES('cal-1', 'Default', 1)")
                        .ok());
        EXPECT_TRUE(connection.value()
                        .execute("INSERT INTO calendar_events(id, calendar_id, title, starts_at, ends_at) "
                                 "VALUES('event-1', 'cal-1', 'Existing event', 100, 200)")
                        .ok());
    }

    const auto migrated = migrateToLatest(path);
    EXPECT_TRUE(migrated.hasValue());

    auto connection = Connection::open(path, OpenMode::ReadOnly);
    EXPECT_TRUE(connection.hasValue());
    EXPECT_EQ(connection.value().userVersion().value(), std::int64_t{kCurrentSchemaVersion});

    // Existing rows survive untouched.
    auto preference = connection.value().queryInt64("SELECT COUNT(*) FROM preferences WHERE key = 'kept'");
    EXPECT_TRUE(preference.hasValue());
    EXPECT_EQ(preference.value(), std::int64_t{1});
    auto event = connection.value().queryInt64("SELECT COUNT(*) FROM calendar_events WHERE title = 'Existing event'");
    EXPECT_TRUE(event.hasValue());
    EXPECT_EQ(event.value(), std::int64_t{1});

    // New identity columns exist and default to "no external identity".
    EXPECT_TRUE(connection.value().prepare("SELECT external_uid, external_recurrence_id, external_sequence, "
                                           "external_last_modified, external_dtstamp, external_source "
                                           "FROM calendar_events")
                    .hasValue());
    auto identity = connection.value().queryInt64(
        "SELECT COUNT(*) FROM calendar_events WHERE external_uid = '' AND external_sequence = 0");
    EXPECT_TRUE(identity.hasValue());
    EXPECT_EQ(identity.value(), std::int64_t{1});

    // Attachment detail columns exist.
    EXPECT_TRUE(connection.value().prepare("SELECT content_kind, embedded_content, updated_at, revision "
                                           "FROM responsibility_attachments")
                    .hasValue());
    auto recorded = connection.value().queryInt64("SELECT COUNT(*) FROM schema_migrations WHERE version = 3");
    EXPECT_TRUE(recorded.hasValue());
    EXPECT_EQ(recorded.value(), std::int64_t{1});
}

TEST(migratesVersionFiveToCurrentAdditively)
{
    testing::TempDir dir;
    const std::string path = dir.file("v5.db");
    {
        auto connection = Connection::open(path, OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().setApplicationId(kApplicationId).ok());
        EXPECT_TRUE(connection.value().setUserVersion(0).ok());
        EXPECT_TRUE(connection.value().execute(schemaV1Sql()).ok());
        EXPECT_TRUE(connection.value().execute(schemaV2Sql()).ok());
        EXPECT_TRUE(connection.value().execute(schemaV3Sql()).ok());
        EXPECT_TRUE(connection.value().execute(schemaV4Sql()).ok());
        EXPECT_TRUE(connection.value().execute(schemaV5Sql()).ok());
        EXPECT_TRUE(connection.value().setUserVersion(5).ok());
        EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('kept', 'v5')").ok());
    }

    const auto migrated = migrateToLatest(path);
    EXPECT_TRUE(migrated.hasValue());

    auto connection = Connection::open(path, OpenMode::ReadOnly);
    EXPECT_TRUE(connection.hasValue());
    EXPECT_EQ(connection.value().userVersion().value(), std::int64_t{kCurrentSchemaVersion});
    // The new entities exist and the old data survived.
    EXPECT_TRUE(tableExists(connection.value(), "appointments"));
    EXPECT_TRUE(tableExists(connection.value(), "appointment_participants"));
    EXPECT_TRUE(tableExists(connection.value(), "deadlines"));
    auto kept = connection.value().queryInt64("SELECT COUNT(*) FROM preferences WHERE key = 'kept'");
    EXPECT_TRUE(kept.hasValue());
    EXPECT_EQ(kept.value(), std::int64_t{1});
}
