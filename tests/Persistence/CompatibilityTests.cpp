#include "Persistence/Connection.h"
#include "Persistence/Database.h"

#include "TestHarness.h"
#include "TestSupport.h"

using namespace equilorien;
using namespace equilorien::persistence;

TEST(unrelatedSqliteDatabaseIsRejectedAndLeftUntouched)
{
    testing::TempDir dir;
    const std::string path = dir.file("someone-elses.db");

    {
        auto connection = Connection::open(path, OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value()
                        .execute("CREATE TABLE somebody_elses (id INTEGER PRIMARY KEY, name TEXT NOT NULL)")
                        .ok());
        EXPECT_TRUE(connection.value().execute("INSERT INTO somebody_elses(name) VALUES('keep me')").ok());
    }

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::UnrelatedSqlite);
    EXPECT_TRUE(inspected.value().applicationId != kApplicationId);

    auto migrated = migrateToLatest(path);
    EXPECT_FALSE(migrated.hasValue());
    EXPECT_TRUE(migrated.error().code == core::ErrorCode::InvalidArgument);

    auto connection = Connection::open(path, OpenMode::ReadOnly);
    EXPECT_TRUE(connection.hasValue());
    auto rows = connection.value().queryInt64("SELECT COUNT(*) FROM somebody_elses");
    EXPECT_TRUE(rows.hasValue());
    EXPECT_EQ(rows.value(), std::int64_t{1});
    auto equilorienTables =
        connection.value().queryInt64("SELECT COUNT(*) FROM sqlite_master WHERE name = 'responsibilities'");
    EXPECT_TRUE(equilorienTables.hasValue());
    EXPECT_EQ(equilorienTables.value(), std::int64_t{0});
}

TEST(olderDatabaseIsRecognized)
{
    testing::TempDir dir;
    const std::string path = dir.file("older.db");
    {
        auto connection = Connection::open(path, OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().setApplicationId(kApplicationId).ok());
        EXPECT_TRUE(connection.value().setUserVersion(0).ok());
    }

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::OlderEquilorien);
    EXPECT_TRUE(inspected.value().isEquilorien());
    EXPECT_FALSE(inspected.value().isUsableCurrent());
}

TEST(newerDatabaseIsRefused)
{
    testing::TempDir dir;
    const std::string path = dir.file("newer.db");
    {
        auto connection = Connection::open(path, OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().setApplicationId(kApplicationId).ok());
        EXPECT_TRUE(connection.value().setUserVersion(kCurrentSchemaVersion + 7).ok());
    }

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::NewerEquilorien);

    auto migrated = migrateToLatest(path);
    EXPECT_FALSE(migrated.hasValue());
    EXPECT_TRUE(migrated.error().code == core::ErrorCode::Unsupported);
}

TEST(currentDatabaseIsRecognized)
{
    testing::TempDir dir;
    const std::string path = dir.file("current.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::CurrentEquilorien);
    EXPECT_TRUE(inspected.value().isUsableCurrent());

    // Migrating an up-to-date database is a no-op without a backup.
    auto migrated = migrateToLatest(path);
    EXPECT_TRUE(migrated.hasValue());
    EXPECT_FALSE(migrated.value().has_value());
}

TEST(createNewDatabaseNeverOverwrites)
{
    testing::TempDir dir;
    const std::string path = dir.file("existing.db");

    EXPECT_TRUE(createNewDatabase(path).ok());
    auto again = createNewDatabase(path);
    EXPECT_FALSE(again.ok());
    EXPECT_TRUE(again.error().code == core::ErrorCode::Conflict);

    // The original database is still intact.
    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::CurrentEquilorien);
}
