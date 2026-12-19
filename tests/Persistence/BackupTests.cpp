#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Statement.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <filesystem>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

std::int64_t count(Connection& connection, const std::string& table)
{
    auto value = connection.queryInt64("SELECT COUNT(*) FROM " + table);
    return value ? value.value() : -1;
}

void seed(Connection& connection)
{
    EXPECT_TRUE(connection
                    .execute("INSERT INTO responsibilities(id, title) VALUES('r1', 'First task'), "
                             "('r2', 'Second task')")
                    .ok());
    EXPECT_TRUE(connection
                    .execute("INSERT INTO preferences(key, value) VALUES('language', 'en'), ('theme', 'dark')")
                    .ok());
}

} // namespace

TEST(backupProducesEquivalentDatabase)
{
    testing::TempDir dir;
    const std::string source = dir.file("source.db");
    const std::string backup = dir.file("backup.db");
    EXPECT_TRUE(createNewDatabase(source).ok());
    {
        auto connection = Connection::open(source, OpenMode::ReadWrite);
        EXPECT_TRUE(connection.hasValue());
        seed(connection.value());
    }

    EXPECT_TRUE(backupDatabase(source, backup).ok());

    auto sourceStatus = inspectDatabase(source);
    auto backupStatus = inspectDatabase(backup);
    EXPECT_TRUE(sourceStatus.hasValue());
    EXPECT_TRUE(backupStatus.hasValue());
    EXPECT_TRUE(sourceStatus.value().kind == DatabaseKind::CurrentEquilorien);
    EXPECT_TRUE(backupStatus.value().kind == DatabaseKind::CurrentEquilorien);
    EXPECT_TRUE(backupStatus.value().integrityOk);

    auto sourceConnection = Connection::open(source, OpenMode::ReadOnly);
    auto backupConnection = Connection::open(backup, OpenMode::ReadOnly);
    EXPECT_TRUE(sourceConnection.hasValue());
    EXPECT_TRUE(backupConnection.hasValue());
    EXPECT_EQ(count(sourceConnection.value(), "responsibilities"),
              count(backupConnection.value(), "responsibilities"));
    EXPECT_EQ(count(sourceConnection.value(), "preferences"), count(backupConnection.value(), "preferences"));
    auto theme = backupConnection.value().prepare("SELECT value FROM preferences WHERE key = 'theme'");
    EXPECT_TRUE(theme.hasValue());
    auto row = theme.value().step();
    EXPECT_TRUE(row.hasValue());
    EXPECT_TRUE(row.value() == StepResult::Row);
    EXPECT_EQ(theme.value().columnText(0), std::string("dark"));
}

TEST(backupRefusesToOverwriteExistingFile)
{
    testing::TempDir dir;
    const std::string source = dir.file("source.db");
    const std::string backup = dir.file("backup.db");
    EXPECT_TRUE(createNewDatabase(source).ok());
    EXPECT_TRUE(createNewDatabase(backup).ok());

    auto result = backupDatabase(source, backup);
    EXPECT_FALSE(result.ok());
    EXPECT_TRUE(result.error().code == core::ErrorCode::Conflict);
}

TEST(restorePreviewAndRestoreToNewLocation)
{
    testing::TempDir dir;
    const std::string source = dir.file("source.db");
    const std::string backup = dir.file("backup.db");
    const std::string restored = dir.file("restored.db");
    EXPECT_TRUE(createNewDatabase(source).ok());
    {
        auto connection = Connection::open(source, OpenMode::ReadWrite);
        EXPECT_TRUE(connection.hasValue());
        seed(connection.value());
    }
    EXPECT_TRUE(backupDatabase(source, backup).ok());

    auto preview = previewRestore(backup);
    EXPECT_TRUE(preview.hasValue());
    EXPECT_TRUE(preview.value().kind == DatabaseKind::CurrentEquilorien);
    EXPECT_TRUE(preview.value().integrityOk);

    EXPECT_TRUE(restoreToNewLocation(backup, restored).ok());
    auto restoredStatus = inspectDatabase(restored);
    EXPECT_TRUE(restoredStatus.hasValue());
    EXPECT_TRUE(restoredStatus.value().kind == DatabaseKind::CurrentEquilorien);
    {
        auto connection = Connection::open(restored, OpenMode::ReadOnly);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_EQ(count(connection.value(), "responsibilities"), 2);
        auto theme = connection.value().prepare("SELECT value FROM preferences WHERE key = 'theme'");
        EXPECT_TRUE(theme.hasValue());
        auto row = theme.value().step();
        EXPECT_TRUE(row.hasValue());
        EXPECT_TRUE(row.value() == StepResult::Row);
        EXPECT_EQ(theme.value().columnText(0), std::string("dark"));
    }

    // Restoring over a populated database is refused.
    auto overwrite = restoreToNewLocation(backup, source);
    EXPECT_FALSE(overwrite.ok());
    EXPECT_TRUE(overwrite.error().code == core::ErrorCode::Conflict);
}

TEST(walCheckpointTransferCopiesUncheckpointedData)
{
    testing::TempDir dir;
    const std::string source = dir.file("wal-source.db");
    const std::string destination = dir.file("transfer.db");
    EXPECT_TRUE(createNewDatabase(source).ok());

    auto writer = Connection::open(source, OpenMode::ReadWrite);
    EXPECT_TRUE(writer.hasValue());
    EXPECT_TRUE(writer.value().execute("INSERT INTO preferences(key, value) VALUES('pending', 'in-wal')").ok());
    EXPECT_TRUE(writer.value().hasPendingWalFrames());

    auto transfer = prepareForTransfer(source, destination);
    EXPECT_TRUE(transfer.hasValue());
    EXPECT_TRUE(transfer.value().status.kind == DatabaseKind::CurrentEquilorien);
    EXPECT_TRUE(transfer.value().status.integrityOk);

    {
        auto connection = Connection::open(destination, OpenMode::ReadOnly);
        EXPECT_TRUE(connection.hasValue());
        auto statement = connection.value().prepare("SELECT value FROM preferences WHERE key = 'pending'");
        EXPECT_TRUE(statement.hasValue());
        auto row = statement.value().step();
        EXPECT_TRUE(row.hasValue());
        EXPECT_TRUE(row.value() == StepResult::Row);
        EXPECT_EQ(statement.value().columnText(0), std::string("in-wal"));
    }

    // Transfer never overwrites an existing destination.
    EXPECT_TRUE(createNewDatabase(dir.file("occupied.db")).ok());
    auto again = prepareForTransfer(source, dir.file("occupied.db"));
    EXPECT_FALSE(again.hasValue());
}

TEST(integrityCheckReportsHealthyDatabase)
{
    testing::TempDir dir;
    const std::string path = dir.file("healthy.db");
    EXPECT_TRUE(createNewDatabase(path).ok());

    auto report = integrityCheck(path);
    EXPECT_TRUE(report.hasValue());
    EXPECT_EQ(report.value(), std::string("ok"));
}
