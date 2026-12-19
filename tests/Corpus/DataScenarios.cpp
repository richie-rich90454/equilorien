// Data and portability scenarios: database identity, unrelated SQLite files,
// unicode paths, backup/restore, transactions and malformed imports.

#include "CorpusHelpers.h"
#include "CorpusManifest.h"

#include "Interoperability/Interchange.h"
#include "Interoperability/Json.h"
#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include <algorithm>
#include <cstdint>
#include <string>

using namespace equilorien;
using namespace equilorien::corpus;
namespace persistence = equilorien::persistence;
namespace interoperability = equilorien::interoperability;
namespace core = equilorien::core;

namespace {

std::int64_t scalar(persistence::Connection& connection, const std::string& sql)
{
    const auto value = connection.queryInt64(sql);
    return value ? value.value() : -1;
}

void seed(persistence::Connection& connection)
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

CORPUS_SCENARIO(data_new_database_creation, "data",
                "A fresh path under a scratch directory.",
                "The file is reported as CurrentEquilorien with the Equilorien application id, the current "
                "schema version and a passing integrity check; creating it again is refused with Conflict "
                "instead of overwriting.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("main.db");
                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());

                    const auto inspected = persistence::inspectDatabase(path);
                    EXPECT_TRUE(inspected.hasValue());
                    if (inspected.hasValue()) {
                        EXPECT_TRUE(inspected.value().kind == persistence::DatabaseKind::CurrentEquilorien);
                        EXPECT_EQ(inspected.value().applicationId, persistence::kApplicationId);
                        EXPECT_EQ(inspected.value().userVersion, persistence::kCurrentSchemaVersion);
                        EXPECT_TRUE(inspected.value().integrityOk);
                    }

                    const auto again = persistence::createNewDatabase(path);
                    EXPECT_FALSE(again.ok());
                    EXPECT_EQ(again.error().code, core::ErrorCode::Conflict);
                })

CORPUS_SCENARIO(data_unrelated_sqlite_rejection, "data",
                "A valid SQLite file that the user created for something else.",
                "It is reported as UnrelatedSqlite and never adopted or initialised: migrateToLatest refuses it.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("notes.db");
                    {
                        auto connection = persistence::Connection::open(
                            path, persistence::OpenMode::Create);
                        EXPECT_TRUE(connection.hasValue());
                        EXPECT_TRUE(connection.value()
                                        .execute("CREATE TABLE notes(id INTEGER PRIMARY KEY, body TEXT)")
                                        .ok());
                        EXPECT_TRUE(connection.value()
                                        .execute("INSERT INTO notes(body) VALUES('keep me')")
                                        .ok());
                    }

                    const auto inspected = persistence::inspectDatabase(path);
                    EXPECT_TRUE(inspected.hasValue());
                    if (inspected.hasValue()) {
                        EXPECT_TRUE(inspected.value().kind == persistence::DatabaseKind::UnrelatedSqlite);
                        EXPECT_FALSE(inspected.value().isEquilorien());
                    }

                    const auto migrated = persistence::migrateToLatest(path);
                    EXPECT_FALSE(migrated.hasValue());

                    // The user's data is still there and untouched.
                    auto connection = persistence::Connection::open(
                        path, persistence::OpenMode::ReadOnly);
                    EXPECT_TRUE(connection.hasValue());
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM notes"), 1);
                })

CORPUS_SCENARIO(data_unicode_path, "data",
                "A database path containing a German umlaut and Chinese characters.",
                "Creation, inspection and a write/read round trip all succeed on the unicode path.",
                std::nullopt, {
                    TempDir dir;
                    const std::string name =
                        std::string("unicode-") + "\xC3\xBC" + "-" + "\xE6\x95\xB0\xE6\x8D\xAE" + ".db";
                    const std::string path = dir.file(name);

                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());
                    const auto inspected = persistence::inspectDatabase(path);
                    EXPECT_TRUE(inspected.hasValue());
                    if (inspected.hasValue()) {
                        EXPECT_TRUE(inspected.value().kind == persistence::DatabaseKind::CurrentEquilorien);
                    }

                    auto connection = persistence::Connection::open(
                        path, persistence::OpenMode::ReadWrite);
                    EXPECT_TRUE(connection.hasValue());
                    EXPECT_TRUE(connection.value()
                                    .execute("INSERT INTO preferences(key, value) VALUES('k', 'v')")
                                    .ok());
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);
                })

CORPUS_SCENARIO(data_backup_restore, "data",
                "A populated database backed up to a second file and restored into a new location.",
                "The backup previews as a healthy Equilorien database, the restored copy has the same row counts "
                "and the same preference value, and restoring over an existing database is refused with "
                "Conflict.",
                std::nullopt, {
                    TempDir dir;
                    const std::string source = dir.file("source.db");
                    const std::string backup = dir.file("backup.db");
                    const std::string restored = dir.file("restored.db");
                    EXPECT_TRUE(persistence::createNewDatabase(source).ok());
                    {
                        auto connection = persistence::Connection::open(
                            source, persistence::OpenMode::ReadWrite);
                        EXPECT_TRUE(connection.hasValue());
                        seed(connection.value());
                    }

                    EXPECT_TRUE(persistence::backupDatabase(source, backup).ok());
                    const auto preview = persistence::previewRestore(backup);
                    EXPECT_TRUE(preview.hasValue());
                    if (preview.hasValue()) {
                        EXPECT_TRUE(preview.value().kind == persistence::DatabaseKind::CurrentEquilorien);
                        EXPECT_TRUE(preview.value().integrityOk);
                    }

                    EXPECT_TRUE(persistence::restoreToNewLocation(backup, restored).ok());
                    {
                        auto connection = persistence::Connection::open(
                            restored, persistence::OpenMode::ReadOnly);
                        EXPECT_TRUE(connection.hasValue());
                        EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM responsibilities"), 2);
                        EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 2);

                        auto theme = connection.value().prepare(
                            "SELECT value FROM preferences WHERE key = 'theme'");
                        EXPECT_TRUE(theme.hasValue());
                        const auto row = theme.value().step();
                        EXPECT_TRUE(row.hasValue());
                        EXPECT_TRUE(row.value() == persistence::StepResult::Row);
                        EXPECT_EQ(theme.value().columnText(0), std::string("dark"));
                    }

                    const auto overwrite = persistence::restoreToNewLocation(backup, source);
                    EXPECT_FALSE(overwrite.ok());
                    EXPECT_EQ(overwrite.error().code, core::ErrorCode::Conflict);
                })

CORPUS_SCENARIO(data_transaction_rollback, "data",
                "Three write blocks: an explicit rollback, an explicit commit, and a transaction destroyed "
                "without committing.",
                "Rolled-back rows are absent, committed rows persist, and a transaction that goes out of scope "
                "uncommitted rolls back: counts are 0, then 1, then 1.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("tx.db");
                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());
                    auto connection = persistence::Connection::open(
                        path, persistence::OpenMode::ReadWrite);
                    EXPECT_TRUE(connection.hasValue());

                    {
                        auto transaction = persistence::Transaction::begin(connection.value());
                        EXPECT_TRUE(transaction.hasValue());
                        EXPECT_TRUE(connection.value()
                                        .execute("INSERT INTO preferences(key, value) VALUES('rolled', 'back')")
                                        .ok());
                        EXPECT_TRUE(transaction.value().rollback().ok());
                    }
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 0);

                    {
                        auto transaction = persistence::Transaction::begin(connection.value());
                        EXPECT_TRUE(transaction.hasValue());
                        EXPECT_TRUE(connection.value()
                                        .execute("INSERT INTO preferences(key, value) VALUES('kept', 'yes')")
                                        .ok());
                        EXPECT_TRUE(transaction.value().commit().ok());
                    }
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);

                    {
                        auto transaction = persistence::Transaction::begin(connection.value());
                        EXPECT_TRUE(transaction.hasValue());
                        EXPECT_TRUE(connection.value()
                                        .execute("INSERT INTO preferences(key, value) VALUES('gone', 'x')")
                                        .ok());
                    }
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences"), 1);
                })

CORPUS_SCENARIO(data_malformed_import_rejected, "data",
                "A truncated JSON document, a scenario document with an unsupported schema version, and one "
                "missing its required name.",
                "Malformed JSON is rejected with a Parse error, the future schema version with Unsupported, and "
                "the missing required field with Validation; nothing is silently defaulted.",
                std::nullopt, {
                    const auto truncated = interoperability::parseJson("{\"name\": ");
                    EXPECT_FALSE(truncated.hasValue());
                    if (!truncated.hasValue()) {
                        EXPECT_EQ(truncated.error().code, core::ErrorCode::Parse);
                    }

                    interoperability::ScenarioDocument scenario;
                    scenario.name = "Exam crunch";
                    scenario.timeZone = "Europe/Berlin";
                    interoperability::JsonValue json = scenario.toJson();
                    json.set("schemaVersion", 2);
                    const auto future = interoperability::ScenarioDocument::fromJson(json);
                    EXPECT_FALSE(future.hasValue());
                    if (!future.hasValue()) {
                        EXPECT_EQ(future.error().code, core::ErrorCode::Unsupported);
                    }

                    interoperability::JsonValue missingName = scenario.toJson();
                    if (auto* object = missingName.asObject()) {
                        object->erase(std::remove_if(object->begin(), object->end(),
                                                     [](const auto& field) {
                                                         return field.first == "name";
                                                     }),
                                      object->end());
                    }
                    const auto incomplete = interoperability::ScenarioDocument::fromJson(missingName);
                    EXPECT_FALSE(incomplete.hasValue());
                    if (!incomplete.hasValue()) {
                        EXPECT_EQ(incomplete.error().code, core::ErrorCode::Validation);
                    }
                })
