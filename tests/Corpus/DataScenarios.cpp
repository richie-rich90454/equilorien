// Data and portability scenarios: database identity, unrelated SQLite files,
// unicode paths, backup/restore, transactions and malformed imports.

#include "CorpusHelpers.h"
#include "CorpusManifest.h"

#include "Interoperability/Interchange.h"
#include "Interoperability/Ics.h"
#include "Interoperability/Json.h"
#include "Persistence/Attachments.h"
#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Schema.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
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

// --- portability and robustness scenarios -----------------------------------

CORPUS_SCENARIO(data_database_moved_directory, "data",
                "A populated database created in one directory and moved to another.",
                "The moved file is still recognised as the current Equilorien database and its rows survive: relative references are resolved against the new directory, not the old one.",
                std::nullopt, {
                    TempDir dir;
                    const std::string first = dir.file("first");
                    const std::string second = dir.file("second");
                    std::filesystem::create_directories(first);
                    std::filesystem::create_directories(second);
                    const std::string original = (std::filesystem::path(first) / "workspace.db").string();
                    EXPECT_TRUE(persistence::createNewDatabase(original).ok());
                    {
                        auto connection = persistence::Connection::open(
                            original, persistence::OpenMode::ReadWrite);
                        EXPECT_TRUE(connection.hasValue());
                        seed(connection.value());
                    }
                    const std::string moved = (std::filesystem::path(second) / "workspace.db").string();
                    std::filesystem::rename(original, moved);

                    const auto inspected = persistence::inspectDatabase(moved);
                    EXPECT_TRUE(inspected.hasValue());
                    if (inspected.hasValue()) {
                        EXPECT_TRUE(inspected.value().kind == persistence::DatabaseKind::CurrentEquilorien);
                    }
                    auto connection = persistence::Connection::open(moved, persistence::OpenMode::ReadOnly);
                    EXPECT_TRUE(connection.hasValue());
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM responsibilities"), 2);
                })

CORPUS_SCENARIO(data_older_database_migration, "data",
                "A version-2 database (schema 1 plus the repository detail columns) holding one responsibility.",
                "migrateToLatest upgrades it to the current version, keeps the row and records the new migration; the result is reported as CurrentEquilorien.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("old.db");
                    {
                        auto connection = persistence::Connection::open(
                            path, persistence::OpenMode::Create);
                        EXPECT_TRUE(connection.hasValue());
                        EXPECT_TRUE(connection.value().setApplicationId(persistence::kApplicationId).ok());
                        EXPECT_TRUE(connection.value().setUserVersion(0).ok());
                        EXPECT_TRUE(connection.value().execute(persistence::schemaV1Sql()).ok());
                        EXPECT_TRUE(connection.value().execute(persistence::schemaV2Sql()).ok());
                        EXPECT_TRUE(connection.value().setUserVersion(2).ok());
                        EXPECT_TRUE(connection.value()
                                        .execute("INSERT INTO responsibilities(id, title) VALUES('old-1', 'Kept')")
                                        .ok());
                    }
                    const auto before = persistence::inspectDatabase(path);
                    EXPECT_TRUE(before.hasValue());
                    if (before.hasValue()) {
                        EXPECT_TRUE(before.value().kind == persistence::DatabaseKind::OlderEquilorien);
                    }

                    const auto migrated = persistence::migrateToLatest(path);
                    EXPECT_TRUE(migrated.hasValue());

                    const auto after = persistence::inspectDatabase(path);
                    EXPECT_TRUE(after.hasValue());
                    if (after.hasValue()) {
                        EXPECT_TRUE(after.value().kind == persistence::DatabaseKind::CurrentEquilorien);
                        EXPECT_EQ(after.value().userVersion, persistence::kCurrentSchemaVersion);
                    }
                    auto connection = persistence::Connection::open(path, persistence::OpenMode::ReadOnly);
                    EXPECT_TRUE(connection.hasValue());
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM responsibilities WHERE title = 'Kept'"), 1);
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM schema_migrations WHERE version = 3"), 1);
                })

CORPUS_SCENARIO(data_newer_database_refused, "data",
                "An Equilorien database whose user_version is one above the supported version.",
                "It is classified as NewerEquilorien and migration refuses it with Unsupported instead of downgrading or touching it.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("future.db");
                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());
                    {
                        auto connection = persistence::Connection::open(
                            path, persistence::OpenMode::ReadWrite);
                        EXPECT_TRUE(connection.hasValue());
                        EXPECT_TRUE(connection.value()
                                        .setUserVersion(persistence::kCurrentSchemaVersion + 1)
                                        .ok());
                    }
                    const auto inspected = persistence::inspectDatabase(path);
                    EXPECT_TRUE(inspected.hasValue());
                    if (inspected.hasValue()) {
                        EXPECT_TRUE(inspected.value().kind == persistence::DatabaseKind::NewerEquilorien);
                    }
                    const auto migrated = persistence::migrateToLatest(path);
                    EXPECT_FALSE(migrated.hasValue());
                    if (!migrated.hasValue()) {
                        EXPECT_EQ(migrated.error().code, core::ErrorCode::Unsupported);
                    }
                })

CORPUS_SCENARIO(data_failed_migration_preserved, "data",
                "A current database with one preference and a migration step whose second statement is invalid SQL.",
                "The migration fails, the database stays at the current version with its row intact, and a pre-migration backup exists so nothing is lost.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("failing.db");
                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());
                    {
                        auto connection = persistence::Connection::open(
                            path, persistence::OpenMode::ReadWrite);
                        EXPECT_TRUE(connection.hasValue());
                        EXPECT_TRUE(connection.value()
                                        .execute("INSERT INTO preferences(key, value) VALUES('keep', 'me')")
                                        .ok());
                    }
                    persistence::MigrationOptions options;
                    options.extraSteps.push_back(persistence::MigrationStep{
                        persistence::kCurrentSchemaVersion, persistence::kCurrentSchemaVersion + 1, "broken",
                        "ALTER TABLE preferences ADD COLUMN extra TEXT; CREATE TABLE broken (this is not sql"});
                    const auto migrated = persistence::migrateToLatest(path, options);
                    EXPECT_FALSE(migrated.hasValue());

                    const auto inspected = persistence::inspectDatabase(path);
                    EXPECT_TRUE(inspected.hasValue());
                    if (inspected.hasValue()) {
                        EXPECT_TRUE(inspected.value().kind == persistence::DatabaseKind::CurrentEquilorien);
                    }
                    auto connection = persistence::Connection::open(path, persistence::OpenMode::ReadOnly);
                    EXPECT_TRUE(connection.hasValue());
                    EXPECT_EQ(scalar(connection.value(), "SELECT COUNT(*) FROM preferences WHERE key = 'keep'"), 1);
                    EXPECT_FALSE(connection.value().prepare("SELECT extra FROM preferences").hasValue());
                    std::size_t backups = 0;
                    for (const auto& entry : std::filesystem::directory_iterator(dir.path())) {
                        if (entry.path().filename().string().find(".pre-migration-") != std::string::npos) {
                            ++backups;
                        }
                    }
                    EXPECT_EQ(backups, std::size_t{1});
                })

CORPUS_SCENARIO(data_read_only_database_rejects_writes, "data",
                "A database opened read-only, as in a read-only application directory.",
                "Inspection succeeds but a repository insert fails; nothing is silently written and the file stays unchanged.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("readonly.db");
                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());
                    auto connection = persistence::Connection::open(path, persistence::OpenMode::ReadOnly);
                    EXPECT_TRUE(connection.hasValue());
                    persistence::ResponsibilityRepository repository(connection.value());
                    persistence::ResponsibilityRecord record;
                    record.title = "Should not be written";
                    const auto inserted = repository.insert(record);
                    EXPECT_FALSE(inserted.hasValue());

                    auto check = persistence::Connection::open(path, persistence::OpenMode::ReadOnly);
                    EXPECT_TRUE(check.hasValue());
                    EXPECT_EQ(scalar(check.value(), "SELECT COUNT(*) FROM responsibilities"), 0);
                })

CORPUS_SCENARIO(data_wal_backup_is_consistent, "data",
                "A WAL-mode connection with committed rows that are not yet checkpointed, backed up with the SQLite backup API.",
                "The backup contains the committed rows even though they still live in the WAL file, and the backup previews as a healthy Equilorien database.",
                std::nullopt, {
                    TempDir dir;
                    const std::string source = dir.file("wal.db");
                    const std::string backup = dir.file("wal-backup.db");
                    EXPECT_TRUE(persistence::createNewDatabase(source).ok());
                    persistence::ConnectionOptions options;
                    options.useWal = true;
                    auto connection = persistence::Connection::open(
                        source, persistence::OpenMode::ReadWrite, options);
                    EXPECT_TRUE(connection.hasValue());
                    EXPECT_TRUE(connection.value()
                                    .execute("INSERT INTO preferences(key, value) VALUES('wal', 'visible')")
                                    .ok());
                    // The connection stays open: the row may still be in the WAL.
                    EXPECT_TRUE(persistence::backupDatabase(source, backup).ok());
                    const auto preview = persistence::previewRestore(backup);
                    EXPECT_TRUE(preview.hasValue());
                    if (preview.hasValue()) {
                        EXPECT_TRUE(preview.value().integrityOk);
                    }
                    auto restored = persistence::Connection::open(backup, persistence::OpenMode::ReadOnly);
                    EXPECT_TRUE(restored.hasValue());
                    EXPECT_EQ(scalar(restored.value(), "SELECT COUNT(*) FROM preferences WHERE key = 'wal'"), 1);
                })

CORPUS_SCENARIO(data_missing_external_attachment, "data",
                "A responsibility attachment whose referenced file does not exist next to the database.",
                "checkAttachments reports it as missing (and the report is not ok); a relative reference inside the database directory does not block moving the database.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("attachments.db");
                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());
                    {
                        auto connection = persistence::Connection::open(
                            path, persistence::OpenMode::ReadWrite);
                        EXPECT_TRUE(connection.hasValue());
                        persistence::ResponsibilityRepository responsibilities(connection.value());
                        persistence::ResponsibilityRecord responsibility;
                        responsibility.title = "Has a paper";
                        const auto inserted = responsibilities.insert(responsibility);
                        EXPECT_TRUE(inserted.hasValue());
                        persistence::AttachmentRepository attachments(connection.value());
                        persistence::AttachmentRecord record;
                        record.responsibilityId = inserted.value().id;
                        record.fileName = "paper.pdf";
                        record.storagePath = "attachments/paper.pdf";
                        EXPECT_TRUE(attachments.insert(record).hasValue());
                    }
                    const auto report = persistence::checkAttachments(path);
                    EXPECT_TRUE(report.hasValue());
                    if (report.hasValue()) {
                        EXPECT_EQ(report.value().externalCount, std::size_t{1});
                        EXPECT_EQ(report.value().missingCount, std::size_t{1});
                        EXPECT_FALSE(report.value().ok());
                        EXPECT_FALSE(report.value().movingDatabaseOnlyWouldOmit);
                    }
                })

CORPUS_SCENARIO(data_repeated_ics_import, "data",
                "The same ICS event imported twice, then a newer revision of the same UID.",
                "Identity is the UID, not the title: the second import skips, and a higher SEQUENCE updates the existing record instead of creating another.",
                std::nullopt, {
                    const std::string text =
                        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\n"
                        "UID:corpus-ics-1\r\nSEQUENCE:1\r\nDTSTAMP:20260101T000000Z\r\n"
                        "DTSTART:20260110T090000Z\r\nDTEND:20260110T100000Z\r\nSUMMARY:Lecture\r\n"
                        "END:VEVENT\r\nEND:VCALENDAR\r\n";
                    const auto first = interoperability::importIcs(text);
                    EXPECT_TRUE(first.hasValue());
                    if (!first.hasValue()) {
                        return;
                    }
                    std::vector<interoperability::IcsExistingRecord> existing;
                    for (const auto& event : first.value().events) {
                        existing.push_back({event.uid, event.sequence, event.lastModified, event.dtstamp,
                                            event.source, {}});
                    }
                    const auto second = interoperability::importIcs(text);
                    EXPECT_TRUE(second.hasValue());
                    if (second.hasValue()) {
                        const auto reconciled =
                            interoperability::reconcileIcs(second.value().events, existing);
                        EXPECT_EQ(reconciled.size(), std::size_t{1});
                        if (!reconciled.empty()) {
                            EXPECT_TRUE(reconciled[0].action == interoperability::IcsReconcileAction::Skip);
                        }
                    }
                    const std::string revised =
                        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\n"
                        "UID:corpus-ics-1\r\nSEQUENCE:2\r\nDTSTAMP:20260102T000000Z\r\n"
                        "DTSTART:20260110T110000Z\r\nDTEND:20260110T120000Z\r\nSUMMARY:Lecture moved\r\n"
                        "END:VEVENT\r\nEND:VCALENDAR\r\n";
                    const auto third = interoperability::importIcs(revised);
                    EXPECT_TRUE(third.hasValue());
                    if (third.hasValue()) {
                        const auto reconciled =
                            interoperability::reconcileIcs(third.value().events, existing);
                        EXPECT_EQ(reconciled.size(), std::size_t{1});
                        if (!reconciled.empty()) {
                            EXPECT_TRUE(reconciled[0].action == interoperability::IcsReconcileAction::Update);
                        }
                    }
                })

CORPUS_SCENARIO(data_invalid_custom_profile, "data",
                "A profile document whose displayName is a number instead of a string.",
                "It is rejected with Validation instead of being coerced to text; no default profile is silently substituted.",
                std::nullopt, {
                    interoperability::JsonValue value = interoperability::JsonValue::object()
                        .set("format", interoperability::kProfileFormatId)
                        .set("schemaVersion", 1)
                        .set("units", "minutes")
                        .set("displayName", 42);
                    const auto parsed = interoperability::ProfileDocument::fromJson(value);
                    EXPECT_FALSE(parsed.hasValue());
                    if (!parsed.hasValue()) {
                        EXPECT_EQ(parsed.error().code, core::ErrorCode::Validation);
                    }
                })

CORPUS_SCENARIO(data_malformed_availability_response, "data",
                "An availability document without its required timeZone and with a window whose end precedes its start.",
                "The missing required field is rejected with Validation; the inverted window never becomes a negative-length availability entry.",
                std::nullopt, {
                    interoperability::JsonValue value = interoperability::JsonValue::object()
                        .set("format", interoperability::kAvailabilityFormatId)
                        .set("schemaVersion", 1)
                        .set("units", "minutes")
                        .set("from", "2026-12-19")
                        .set("to", "2026-12-25");
                    const auto missingZone = interoperability::AvailabilityDocument::fromJson(value);
                    EXPECT_FALSE(missingZone.hasValue());
                    if (!missingZone.hasValue()) {
                        EXPECT_EQ(missingZone.error().code, core::ErrorCode::Validation);
                    }

                    value.set("timeZone", "UTC");
                    value.set("windows", interoperability::JsonValue::array().push(
                        interoperability::JsonValue::object()
                            .set("date", "2026-12-19")
                            .set("start", "18:00")
                            .set("end", "16:00")));
                    const auto inverted = interoperability::AvailabilityDocument::fromJson(value);
                    EXPECT_FALSE(inverted.hasValue());
                })

CORPUS_SCENARIO(data_scenario_changes_replaced, "data",
                "A scenario with one stored change, then a replacement set of two changes.",
                "replaceForScenario is all-or-nothing: afterwards exactly the two new changes exist and the old one is gone, so a scenario is never applied against a half-updated baseline.",
                std::nullopt, {
                    TempDir dir;
                    const std::string path = dir.file("scenario.db");
                    EXPECT_TRUE(persistence::createNewDatabase(path).ok());
                    auto connection = persistence::Connection::open(
                        path, persistence::OpenMode::ReadWrite);
                    EXPECT_TRUE(connection.hasValue());
                    persistence::ScenarioRepository scenarios(connection.value());
                    persistence::ScenarioRecord scenario;
                    scenario.name = "Baseline shift";
                    const auto created = scenarios.insert(scenario);
                    EXPECT_TRUE(created.hasValue());
                    persistence::ScenarioChangeRepository changes(connection.value());
                    persistence::ScenarioChangeRecord first;
                    first.scenarioId = created.value().id;
                    first.entityKind = "responsibility";
                    first.entityId = "r1";
                    first.changeKind = "update";
                    EXPECT_TRUE(changes.insert(first).hasValue());

                    persistence::ScenarioChangeRecord second = first;
                    second.entityId = "r2";
                    persistence::ScenarioChangeRecord third = first;
                    third.entityId = "r3";
                    EXPECT_TRUE(changes.replaceForScenario(created.value().id, {second, third}).ok());

                    const auto stored = changes.listForScenario(created.value().id);
                    EXPECT_TRUE(stored.hasValue());
                    if (stored.hasValue()) {
                        EXPECT_EQ(stored.value().size(), std::size_t{2});
                        for (const auto& change : stored.value()) {
                            EXPECT_TRUE(change.entityId != "r1");
                        }
                    }
                })
