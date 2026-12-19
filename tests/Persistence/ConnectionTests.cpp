#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <cstdint>
#include <fstream>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

std::int64_t scalar(Connection& connection, const std::string& sql)
{
    auto value = connection.queryInt64(sql);
    return value ? value.value() : -1;
}

} // namespace

TEST(connectionCreatesAndReopens)
{
    testing::TempDir dir;
    const std::string path = dir.file("main.db");

    EXPECT_TRUE(createNewDatabase(path).ok());
    {
        auto inspected = inspectDatabase(path);
        EXPECT_TRUE(inspected.hasValue());
        EXPECT_TRUE(inspected.value().kind == DatabaseKind::CurrentEquilorien);
        EXPECT_TRUE(inspected.value().integrityOk);
        EXPECT_EQ(inspected.value().applicationId, kApplicationId);
        EXPECT_EQ(inspected.value().userVersion, kCurrentSchemaVersion);
    }

    {
        auto connection = Connection::open(path, OpenMode::ReadWrite);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().isOpen());
        EXPECT_FALSE(connection.value().isReadOnly());
        EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('theme', 'dark')").ok());
    }

    {
        auto connection = Connection::open(path, OpenMode::ReadWrite);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);
    }
}

TEST(preparedStatementBindsTypedParameters)
{
    testing::TempDir dir;
    const std::string path = dir.file("bind.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    auto insert = connection.value().prepare("INSERT INTO preferences(key, value, updated_at) VALUES(?, ?, ?)");
    EXPECT_TRUE(insert.hasValue());
    EXPECT_TRUE(insert.value().bind(1, std::string("k1")).ok());
    EXPECT_TRUE(insert.value().bind(2, std::string("value with 'quotes' and \xC3\xBC")).ok());
    EXPECT_TRUE(insert.value().bind(3, std::int64_t{123456}).ok());
    auto done = insert.value().step();
    EXPECT_TRUE(done.hasValue());
    EXPECT_TRUE(done.value() == StepResult::Done);

    auto select = connection.value().prepare("SELECT key, value, updated_at FROM preferences WHERE key = ?");
    EXPECT_TRUE(select.hasValue());
    EXPECT_TRUE(select.value().bind(1, std::string("k1")).ok());
    auto row = select.value().step();
    EXPECT_TRUE(row.hasValue());
    EXPECT_TRUE(row.value() == StepResult::Row);
    EXPECT_EQ(select.value().columnText(0), std::string("k1"));
    EXPECT_EQ(select.value().columnText(1), std::string("value with 'quotes' and \xC3\xBC"));
    EXPECT_EQ(select.value().columnInt64(2), std::int64_t{123456});
    EXPECT_FALSE(select.value().columnIsNull(1));

    auto nullInsert = connection.value().prepare("INSERT INTO preferences(key, value) VALUES(?, ?)");
    EXPECT_TRUE(nullInsert.hasValue());
    EXPECT_TRUE(nullInsert.value().bind(1, std::string("k2")).ok());
    EXPECT_TRUE(nullInsert.value().bindNull(2).ok());
    // value is NOT NULL: binding NULL must fail at the constraint boundary.
    auto nullStep = nullInsert.value().step();
    EXPECT_FALSE(nullStep.hasValue());
}

TEST(transactionRollsBackAndCommits)
{
    testing::TempDir dir;
    const std::string path = dir.file("tx.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    {
        auto transaction = Transaction::begin(connection.value(), TransactionMode::Immediate);
        EXPECT_TRUE(transaction.hasValue());
        EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('rolled', 'back')").ok());
        EXPECT_TRUE(transaction.value().rollback().ok());
    }
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 0);

    {
        auto transaction = Transaction::begin(connection.value());
        EXPECT_TRUE(transaction.hasValue());
        EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('kept', 'yes')").ok());
        EXPECT_TRUE(transaction.value().commit().ok());
    }
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);

    // Destruction without commit rolls back.
    {
        auto transaction = Transaction::begin(connection.value());
        EXPECT_TRUE(transaction.hasValue());
        EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('gone', 'x')").ok());
    }
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);
}

TEST(readOnlyConnectionRejectsWrites)
{
    testing::TempDir dir;
    const std::string path = dir.file("readonly.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto reader = Connection::open(path, OpenMode::ReadOnly);
    EXPECT_TRUE(reader.hasValue());
    EXPECT_TRUE(reader.value().isReadOnly());
    auto write = reader.value().execute("INSERT INTO preferences(key, value) VALUES('nope', 'nope')");
    EXPECT_FALSE(write.ok());
    EXPECT_TRUE(write.error().code == core::ErrorCode::Unsupported
                || write.error().code == core::ErrorCode::Database);
}

TEST(foreignKeysAreEnforcedByDefault)
{
    testing::TempDir dir;
    const std::string path = dir.file("fk.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());
    EXPECT_EQ(scalar(connection.value(), "PRAGMA foreign_keys"), 1);

    auto violation =
        connection.value().execute("INSERT INTO responsibilities(id, title, parent_id) VALUES('x', 't', 'missing')");
    EXPECT_FALSE(violation.ok());

    EXPECT_TRUE(connection.value()
                    .execute("INSERT INTO responsibilities(id, title) VALUES('parent', 'parent task')")
                    .ok());
    EXPECT_TRUE(connection.value()
                    .execute("INSERT INTO responsibilities(id, title, parent_id) VALUES('child', 'child', 'parent')")
                    .ok());
}

TEST(secondConnectionWaitsThenReportsBusy)
{
    testing::TempDir dir;
    const std::string path = dir.file("busy.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    ConnectionOptions patient;
    patient.busyTimeoutMs = 5000;
    ConnectionOptions impatient;
    impatient.busyTimeoutMs = 100;

    auto first = Connection::open(path, OpenMode::ReadWrite, patient);
    auto second = Connection::open(path, OpenMode::ReadWrite, impatient);
    EXPECT_TRUE(first.hasValue());
    EXPECT_TRUE(second.hasValue());

    auto transaction = Transaction::begin(first.value(), TransactionMode::Immediate);
    EXPECT_TRUE(transaction.hasValue());
    EXPECT_TRUE(first.value().execute("INSERT INTO preferences(key, value) VALUES('writer', 'one')").ok());

    auto blocked = second.value().execute("INSERT INTO preferences(key, value) VALUES('writer', 'two')");
    EXPECT_FALSE(blocked.ok());
    EXPECT_TRUE(blocked.error().code == core::ErrorCode::Conflict);

    EXPECT_TRUE(transaction.value().rollback().ok());
    auto retried = second.value().execute("INSERT INTO preferences(key, value) VALUES('writer', 'two')");
    EXPECT_TRUE(retried.ok());
}

TEST(unicodePathRoundTrips)
{
    testing::TempDir dir;
    const std::string name = std::string("unicode-") + "\xC3\xBC" + "-" + "\xE6\x95\xB0\xE6\x8D\xAE" + ".db";
    const std::string path = dir.file(name);

    EXPECT_TRUE(createNewDatabase(path).ok());
    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::CurrentEquilorien);

    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());
    EXPECT_TRUE(connection.value().execute("INSERT INTO preferences(key, value) VALUES('k', 'v')").ok());
    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);
}

TEST(corruptedFileIsDetected)
{
    testing::TempDir dir;
    const std::string path = dir.file("corrupt.db");
    {
        std::ofstream out(path, std::ios::binary);
        out << "this is not a sqlite database, it only pretends to be one with a .db extension";
    }

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::Corrupted);

    auto migrated = migrateToLatest(path);
    EXPECT_FALSE(migrated.hasValue());
}

TEST(lockedDatabaseIsDetected)
{
    testing::TempDir dir;
    const std::string path = dir.file("locked.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto holder = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(holder.hasValue());
    EXPECT_TRUE(holder.value().execute("PRAGMA journal_mode = DELETE").ok());

    auto transaction = Transaction::begin(holder.value(), TransactionMode::Exclusive);
    EXPECT_TRUE(transaction.hasValue());
    EXPECT_TRUE(holder.value().execute("INSERT INTO preferences(key, value) VALUES('locked', 'row')").ok());

    auto inspected = inspectDatabase(path, 100);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::Locked);

    EXPECT_TRUE(transaction.value().rollback().ok());
    auto after = inspectDatabase(path, 100);
    EXPECT_TRUE(after.hasValue());
    EXPECT_TRUE(after.value().kind == DatabaseKind::CurrentEquilorien);
}

TEST(connectionPolicyIsApplied)
{
    testing::TempDir dir;
    const std::string path = dir.file("policy.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());
    auto& db = connection.value();
    EXPECT_EQ(db.applicationId().value(), kApplicationId);
    EXPECT_EQ(db.userVersion().value(), kCurrentSchemaVersion);
    EXPECT_TRUE(db.setBusyTimeout(250).ok());
    EXPECT_TRUE(db.setForeignKeys(true).ok());
    EXPECT_TRUE(db.setSynchronous(Synchronous::Full).ok());
    auto check = db.integrityCheck();
    EXPECT_TRUE(check.hasValue());
    EXPECT_EQ(check.value(), std::string("ok"));
}

TEST(missingFileIsReported)
{
    testing::TempDir dir;
    const std::string path = dir.file("does-not-exist.db");

    auto inspected = inspectDatabase(path);
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::Missing);

    auto migrated = migrateToLatest(path);
    EXPECT_FALSE(migrated.hasValue());
}

TEST(unreadablePathIsReported)
{
    testing::TempDir dir;
    // A directory is not a database file and must not be treated as one.
    auto inspected = inspectDatabase(dir.path().string());
    EXPECT_TRUE(inspected.hasValue());
    EXPECT_TRUE(inspected.value().kind == DatabaseKind::Unreadable);
}
