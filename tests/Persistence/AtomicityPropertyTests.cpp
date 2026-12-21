// Transaction atomicity and migration preservation properties.
//
// A transaction must never leave partial state behind, whether it is rolled
// back explicitly, destroyed, or interrupted by an exception or a failed
// statement. A schema migration must keep every existing row.

#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Schema.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <cstdint>
#include <stdexcept>
#include <string>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

std::int64_t scalar(Connection& connection, const std::string& sql)
{
    auto value = connection.queryInt64(sql);
    return value ? value.value() : -1;
}

void insertPreferences(Connection& connection, int count, const std::string& prefix)
{
    for (int i = 0; i < count; ++i) {
        const std::string key = prefix + std::to_string(i);
        EXPECT_TRUE(connection.execute("INSERT INTO preferences(key, value) VALUES('" + key + "', 'x')").ok());
    }
}

} // namespace

TEST(destroyed_transaction_leaves_no_partial_state)
{
    testing::TempDir dir;
    const std::string path = dir.file("destroy.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    {
        auto transaction = Transaction::begin(connection.value());
        EXPECT_TRUE(transaction.hasValue());
        insertPreferences(connection.value(), 100, "gone-");
    }
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 0);

    // An explicitly committed transaction keeps everything.
    {
        auto transaction = Transaction::begin(connection.value());
        EXPECT_TRUE(transaction.hasValue());
        insertPreferences(connection.value(), 100, "kept-");
        EXPECT_TRUE(transaction.value().commit().ok());
    }
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 100);
}

TEST(exception_inside_transaction_rolls_everything_back)
{
    testing::TempDir dir;
    const std::string path = dir.file("exception.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    bool caught = false;
    try {
        auto transaction = Transaction::begin(connection.value());
        EXPECT_TRUE(transaction.hasValue());
        insertPreferences(connection.value(), 50, "half-");
        throw std::runtime_error("induced failure");
    } catch (const std::runtime_error&) {
        caught = true;
    }
    EXPECT_TRUE(caught);
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 0);
}

TEST(failed_statement_does_not_commit_earlier_writes)
{
    testing::TempDir dir;
    const std::string path = dir.file("failed.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    {
        auto transaction = Transaction::begin(connection.value());
        EXPECT_TRUE(transaction.hasValue());
        insertPreferences(connection.value(), 10, "before-");
        // A constraint violation: preferences.key is a primary key.
        const auto duplicate =
            connection.value().execute("INSERT INTO preferences(key, value) VALUES('before-0', 'again')");
        EXPECT_FALSE(duplicate.ok());
    }
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 0);

    // The connection is still usable after the rolled-back failure.
    EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('after', 'ok')").ok());
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);
}

TEST(migration_from_every_older_version_preserves_rows)
{
    const char* schemas[] = {schemaV1Sql(), schemaV2Sql(), schemaV3Sql(), schemaV4Sql(), schemaV5Sql()};
    for (int version = 1; version < kCurrentSchemaVersion; ++version) {
        testing::TempDir dir;
        const std::string path = dir.file("v" + std::to_string(version) + ".db");
        {
            auto connection = Connection::open(path, OpenMode::Create);
            EXPECT_TRUE(connection.hasValue());
            EXPECT_TRUE(connection.value().setApplicationId(kApplicationId).ok());
            for (int applied = 0; applied < version; ++applied) {
                EXPECT_TRUE(connection.value().execute(schemas[applied]).ok());
            }
            EXPECT_TRUE(connection.value().setUserVersion(version).ok());
            EXPECT_TRUE(connection.value()
                            .execute("INSERT INTO preferences(key, value) VALUES('kept', 'across migration')")
                            .ok());
            EXPECT_TRUE(connection.value()
                            .execute("INSERT INTO responsibilities(id, title) VALUES('r1', 'kept row')")
                            .ok());
        }

        const auto migrated = migrateToLatest(path);
        EXPECT_TRUE(migrated.hasValue());
        if (!migrated.hasValue()) {
            continue;
        }
        auto inspected = inspectDatabase(path);
        EXPECT_TRUE(inspected.hasValue());
        if (inspected.hasValue()) {
            EXPECT_TRUE(inspected.value().kind == DatabaseKind::CurrentEquilorien);
        }

        auto connection = Connection::open(path, OpenMode::ReadOnly);
        EXPECT_TRUE(connection.hasValue());
        if (!connection.hasValue()) {
            continue;
        }
        EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences WHERE key = 'kept'"), 1);
        EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM responsibilities WHERE id = 'r1'"), 1);
    }
}
