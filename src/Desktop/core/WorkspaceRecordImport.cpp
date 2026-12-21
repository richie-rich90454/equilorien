#include "core/ApplicationWorkspaceFacade.h"

#include "Application/Workspace.h"
#include "Interoperability/Csv.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace equilorien::desktop {

namespace {

QString errorText(const core::Error &error)
{
    return QString::fromStdString(error.describe());
}

} // namespace

// --- record import and export ----------------------------------------------

#ifdef EQUILORIEN_HAS_INTEROP
namespace {

constexpr const char *kImportBatchPrefix = "import.batch.";
constexpr const char *kImportBatchIndex = "import.batches";

std::optional<interoperability::CsvRecordKind> recordKindFromText(const QString &kind)
{
    using Kind = interoperability::CsvRecordKind;
    for (const Kind candidate :
         {Kind::Responsibility, Kind::Participant, Kind::Availability, Kind::GradeRecord, Kind::Assessment,
          Kind::CalendarEntry, Kind::Resource, Kind::HistoricalSession}) {
        if (kind == QString::fromLatin1(interoperability::toString(candidate))) {
            return candidate;
        }
    }
    return std::nullopt;
}

interoperability::CsvMissingPolicy missingPolicyFromText(const QString &text)
{
    if (text == QLatin1String("empty")) {
        return interoperability::CsvMissingPolicy::Empty;
    }
    if (text == QLatin1String("literal")) {
        return interoperability::CsvMissingPolicy::Literal;
    }
    return interoperability::CsvMissingPolicy::Omit;
}

interoperability::CsvDuplicatePolicy duplicatePolicyFromText(const QString &text)
{
    if (text == QLatin1String("keep")) {
        return interoperability::CsvDuplicatePolicy::Keep;
    }
    if (text == QLatin1String("replace")) {
        return interoperability::CsvDuplicatePolicy::Replace;
    }
    return interoperability::CsvDuplicatePolicy::Skip;
}

QString isoInstantText(core::Instant instant)
{
    return QDateTime::fromSecsSinceEpoch(instant.time_since_epoch().count())
               .toUTC()
               .toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"))
        + QLatin1Char('Z');
}

std::optional<core::Instant> instantFromText(const QString &text)
{
    if (text.trimmed().isEmpty()) {
        return std::nullopt;
    }
    QDateTime dateTime = QDateTime::fromString(text, Qt::ISODate);
    if (!dateTime.isValid()) {
        return std::nullopt;
    }
    if (dateTime.timeSpec() == Qt::LocalTime) {
        dateTime = dateTime.toUTC();
    }
    return core::Instant(std::chrono::seconds(dateTime.toSecsSinceEpoch()));
}

QString fieldValue(const interoperability::CsvRecordFields &fields, const char *name)
{
    for (const auto &[key, value] : fields) {
        if (key == name) {
            return QString::fromStdString(value);
        }
    }
    return {};
}

std::string numberText(double value) { return QString::number(value, 'g', 17).toStdString(); }

std::string booleanText(bool value) { return value ? "true" : "false"; }

std::vector<interoperability::CsvRecordFields> storedRecordFields(application::Workspace &workspace,
                                                                  interoperability::CsvRecordKind kind)
{
    using Kind = interoperability::CsvRecordKind;
    std::vector<interoperability::CsvRecordFields> records;
    const core::Instant wideBegin(std::chrono::seconds(0));
    const core::Instant wideEnd(std::chrono::seconds(std::int64_t{4102444800})); // 2100-01-01
    switch (kind) {
    case Kind::Responsibility:
        if (const auto listed = workspace.listResponsibilities(100000)) {
            for (const auto &record : listed.value()) {
                interoperability::CsvRecordFields fields{
                    {"id", record.id.value()}, {"title", record.title},
                    {"status", responsibilities::toString(record.status)},
                    {"description", record.description}, {"notes", record.notes}};
                if (record.deadline) {
                    fields.emplace_back("deadline", isoInstantText(*record.deadline).toStdString());
                }
                records.push_back(std::move(fields));
            }
        }
        break;
    case Kind::Participant:
        if (const auto listed = workspace.listParticipants()) {
            for (const auto &record : listed.value()) {
                records.push_back({{"id", record.id}, {"name", record.name}, {"email", record.email},
                                   {"timeZone", record.timeZone}});
            }
        }
        break;
    case Kind::Availability:
        if (const auto listed = workspace.listAvailability(wideBegin, wideEnd)) {
            for (const auto &record : listed.value()) {
                records.push_back({{"id", record.id},
                                   {"participantId", record.participantId},
                                   {"startsAt", isoInstantText(record.startsAt).toStdString()},
                                   {"endsAt", isoInstantText(record.endsAt).toStdString()},
                                   {"status", record.status},
                                   {"source", record.source},
                                   {"privacy", record.privacy}});
            }
        }
        break;
    case Kind::GradeRecord:
        if (const auto courses = workspace.listCourses()) {
            for (const auto &course : courses.value()) {
                if (const auto grades = workspace.listGradeRecords(course.id)) {
                    for (const auto &record : grades.value()) {
                        interoperability::CsvRecordFields fields{
                            {"id", record.id},
                            {"courseId", record.courseId},
                            {"assessmentId", record.assessmentId.value_or("")},
                            {"pointsEarned", numberText(record.pointsEarned)},
                            {"pointsPossible", numberText(record.pointsPossible)},
                            {"letterGrade", record.letterGrade},
                            {"recordedAt", isoInstantText(record.recordedAt).toStdString()},
                            {"exempt", booleanText(record.exempt)},
                            {"extraCredit", booleanText(record.extraCredit)}};
                        if (record.percentage) {
                            fields.emplace_back("percentage", numberText(*record.percentage));
                        }
                        records.push_back(std::move(fields));
                    }
                }
            }
        }
        break;
    case Kind::Assessment:
        if (const auto courses = workspace.listCourses()) {
            for (const auto &course : courses.value()) {
                if (const auto assessments = workspace.listAssessments(course.id)) {
                    for (const auto &record : assessments.value()) {
                        interoperability::CsvRecordFields fields{
                            {"id", record.id},
                            {"courseId", record.courseId},
                            {"title", record.title},
                            {"kind", record.kind},
                            {"classification", record.classification},
                            {"category", record.category},
                            {"weight", numberText(record.weight)},
                            {"preparationMinutes", std::to_string(record.preparationMinutes)},
                            {"extraCredit", booleanText(record.extraCredit)}};
                        if (record.dueAt) {
                            fields.emplace_back("dueAt", isoInstantText(*record.dueAt).toStdString());
                        }
                        if (record.maxPoints) {
                            fields.emplace_back("maxPoints", numberText(*record.maxPoints));
                        }
                        if (record.preparedness) {
                            fields.emplace_back("preparedness", numberText(*record.preparedness));
                        }
                        if (record.expectedPercentage) {
                            fields.emplace_back("expectedPercentage", numberText(*record.expectedPercentage));
                        }
                        if (record.targetPercentage) {
                            fields.emplace_back("targetPercentage", numberText(*record.targetPercentage));
                        }
                        if (record.ceilingPercentage) {
                            fields.emplace_back("ceilingPercentage", numberText(*record.ceilingPercentage));
                        }
                        if (record.recordedScore) {
                            fields.emplace_back("recordedScore", numberText(*record.recordedScore));
                        }
                        records.push_back(std::move(fields));
                    }
                }
            }
        }
        break;
    case Kind::CalendarEntry:
        if (const auto events = workspace.listEvents(wideBegin, wideEnd, 100000)) {
            for (const auto &record : events.value()) {
                records.push_back({{"id", record.id},
                                   {"calendarId", record.calendarId},
                                   {"title", record.title},
                                   {"startsAt", isoInstantText(record.startsAt).toStdString()},
                                   {"endsAt", isoInstantText(record.endsAt).toStdString()},
                                   {"allDay", booleanText(record.allDay)},
                                   {"location", record.location},
                                   {"status", record.status}});
            }
        }
        break;
    case Kind::Resource:
        if (const auto listed = workspace.listResources()) {
            for (const auto &record : listed.value()) {
                records.push_back({{"id", record.id},
                                   {"name", record.name},
                                   {"capacity", std::to_string(record.capacity)},
                                   {"location", record.location},
                                   {"features", record.features},
                                   {"setupMinutes", std::to_string(record.setupMinutes)}});
            }
        }
        break;
    case Kind::HistoricalSession:
        if (const auto listed = workspace.listActualSessions(wideBegin, wideEnd)) {
            for (const auto &record : listed.value()) {
                interoperability::CsvRecordFields fields{
                    {"id", record.id},
                    {"responsibilityId", record.responsibilityId},
                    {"startedAt", isoInstantText(record.startedAt).toStdString()},
                    {"minutes", std::to_string(record.minutes)},
                    {"progressFraction", numberText(record.progressFraction)},
                    {"outcome", record.outcome}};
                if (record.endedAt) {
                    fields.emplace_back("endedAt", isoInstantText(*record.endedAt).toStdString());
                }
                records.push_back(std::move(fields));
            }
        }
        break;
    }
    return records;
}

interoperability::CsvRecordImportOptions recordImportOptions(
    application::Workspace &workspace, interoperability::CsvRecordKind kind,
    const QMap<QString, QString> &mapping, const std::vector<std::string> &headers,
    const QString &duplicatePolicy, const QString &missingPolicy)
{
    interoperability::CsvRecordImportOptions options;
    options.kind = kind;
    options.duplicatePolicy = duplicatePolicyFromText(duplicatePolicy);
    options.missingPolicy = missingPolicyFromText(missingPolicy);
    options.existing = storedRecordFields(workspace, kind);
    for (const auto &spec : interoperability::csvFieldsFor(kind)) {
        QString source = mapping.value(QString::fromStdString(spec.name));
        if (source.isEmpty()) {
            // Default mapping: the canonical name matched case-insensitively.
            for (const std::string &header : headers) {
                if (QString::fromStdString(header).trimmed().compare(QString::fromStdString(spec.name),
                                                                    Qt::CaseInsensitive) == 0) {
                    source = QString::fromStdString(header);
                    break;
                }
            }
        }
        if (source.isEmpty()) {
            continue;
        }
        interoperability::CsvFieldMapping field;
        field.targetField = spec.name;
        field.sourceHeader = source.toStdString();
        options.mapping.push_back(std::move(field));
    }
    return options;
}

responsibilities::LifecycleState lifecycleStateFromText(const QString &text)
{
    using State = responsibilities::LifecycleState;
    if (text == QLatin1String("active")) return State::Active;
    if (text == QLatin1String("scheduled")) return State::Planned;
    if (text == QLatin1String("in_progress")) return State::InProgress;
    if (text == QLatin1String("blocked")) return State::Blocked;
    if (text == QLatin1String("completed")) return State::Completed;
    if (text == QLatin1String("archived")) return State::Archived;
    return State::Inbox;
}

core::Result<QString> applyImportedRecord(application::Workspace &workspace,
                                          interoperability::CsvRecordKind kind,
                                          const interoperability::CsvRecordFields &fields)
{
    using Kind = interoperability::CsvRecordKind;
    switch (kind) {
    case Kind::Responsibility: {
        responsibilities::Responsibility responsibility;
        responsibility.title = fieldValue(fields, "title").toStdString();
        if (responsibility.title.empty()) {
            return core::makeError(core::ErrorCode::Validation, "a responsibility needs a title");
        }
        responsibility.status = lifecycleStateFromText(fieldValue(fields, "status"));
        responsibility.description = fieldValue(fields, "description").toStdString();
        responsibility.notes = fieldValue(fields, "notes").toStdString();
        if (const auto deadline = instantFromText(fieldValue(fields, "deadline"))) {
            responsibility.deadline = deadline;
        }
        const auto added = workspace.addResponsibility(responsibility);
        if (!added) {
            return added.error();
        }
        return QString::fromStdString(added.value().id.value());
    }
    case Kind::Participant: {
        const auto added = workspace.addParticipant(fieldValue(fields, "name").toStdString(),
                                                    fieldValue(fields, "timeZone").toStdString());
        if (!added) {
            return added.error();
        }
        return QString::fromStdString(added.value().id);
    }
    case Kind::Availability: {
        persistence::ParticipantAvailabilityRecord record;
        record.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        record.participantId = fieldValue(fields, "participantId").toStdString();
        record.startsAt = instantFromText(fieldValue(fields, "startsAt")).value_or(core::Instant{});
        record.endsAt = instantFromText(fieldValue(fields, "endsAt")).value_or(core::Instant{});
        record.status = fieldValue(fields, "status").isEmpty() ? "available"
                                                              : fieldValue(fields, "status").toStdString();
        record.source = fieldValue(fields, "source").isEmpty() ? "import"
                                                              : fieldValue(fields, "source").toStdString();
        record.privacy = fieldValue(fields, "privacy").isEmpty() ? "private"
                                                                : fieldValue(fields, "privacy").toStdString();
        if (const auto stored = workspace.addAvailability(record); !stored) {
            return stored.error();
        }
        return QString::fromStdString(record.id);
    }
    case Kind::GradeRecord: {
        persistence::GradeRecordRecord record;
        record.courseId = fieldValue(fields, "courseId").toStdString();
        if (const QString id = fieldValue(fields, "assessmentId"); !id.isEmpty()) {
            record.assessmentId = id.toStdString();
        }
        record.pointsEarned = fieldValue(fields, "pointsEarned").toDouble();
        record.pointsPossible = fieldValue(fields, "pointsPossible").toDouble();
        if (!fieldValue(fields, "percentage").isEmpty()) {
            record.percentage = fieldValue(fields, "percentage").toDouble();
        }
        record.letterGrade = fieldValue(fields, "letterGrade").toStdString();
        record.recordedAt = instantFromText(fieldValue(fields, "recordedAt")).value_or(core::Instant{});
        record.exempt = fieldValue(fields, "exempt") == QLatin1String("true");
        record.extraCredit = fieldValue(fields, "extraCredit") == QLatin1String("true");
        const auto added = workspace.addGradeRecord(record);
        if (!added) {
            return added.error();
        }
        return QString::fromStdString(added.value().id);
    }
    case Kind::Assessment: {
        persistence::AssessmentRecord record;
        record.courseId = fieldValue(fields, "courseId").toStdString();
        record.title = fieldValue(fields, "title").toStdString();
        if (!fieldValue(fields, "kind").isEmpty()) record.kind = fieldValue(fields, "kind").toStdString();
        record.classification = fieldValue(fields, "classification").toStdString();
        record.category = fieldValue(fields, "category").toStdString();
        if (const auto due = instantFromText(fieldValue(fields, "dueAt"))) record.dueAt = due;
        if (!fieldValue(fields, "maxPoints").isEmpty()) record.maxPoints = fieldValue(fields, "maxPoints").toDouble();
        record.weight = fieldValue(fields, "weight").toDouble();
        if (!fieldValue(fields, "preparedness").isEmpty()) record.preparedness = fieldValue(fields, "preparedness").toDouble();
        if (!fieldValue(fields, "expectedPercentage").isEmpty()) record.expectedPercentage = fieldValue(fields, "expectedPercentage").toDouble();
        if (!fieldValue(fields, "targetPercentage").isEmpty()) record.targetPercentage = fieldValue(fields, "targetPercentage").toDouble();
        if (!fieldValue(fields, "ceilingPercentage").isEmpty()) record.ceilingPercentage = fieldValue(fields, "ceilingPercentage").toDouble();
        record.preparationMinutes = fieldValue(fields, "preparationMinutes").toLongLong();
        record.extraCredit = fieldValue(fields, "extraCredit") == QLatin1String("true");
        if (!fieldValue(fields, "recordedScore").isEmpty()) record.recordedScore = fieldValue(fields, "recordedScore").toDouble();
        const auto added = workspace.addAssessment(record);
        if (!added) {
            return added.error();
        }
        return QString::fromStdString(added.value().id);
    }
    case Kind::CalendarEntry: {
        persistence::CalendarEventRecord record;
        record.title = fieldValue(fields, "title").toStdString();
        record.startsAt = instantFromText(fieldValue(fields, "startsAt")).value_or(core::Instant{});
        record.endsAt = instantFromText(fieldValue(fields, "endsAt")).value_or(record.startsAt);
        record.allDay = fieldValue(fields, "allDay") == QLatin1String("true");
        record.location = fieldValue(fields, "location").toStdString();
        if (!fieldValue(fields, "status").isEmpty()) record.status = fieldValue(fields, "status").toStdString();
        const auto added = workspace.addEvent(record);
        if (!added) {
            return added.error();
        }
        return QString::fromStdString(added.value().id);
    }
    case Kind::Resource: {
        persistence::ResourceRecord record;
        record.name = fieldValue(fields, "name").toStdString();
        record.capacity = std::max(1, fieldValue(fields, "capacity").toInt());
        record.location = fieldValue(fields, "location").toStdString();
        record.features = fieldValue(fields, "features").toStdString();
        record.setupMinutes = fieldValue(fields, "setupMinutes").toInt();
        const auto added = workspace.addResource(record);
        if (!added) {
            return added.error();
        }
        return QString::fromStdString(added.value().id);
    }
    case Kind::HistoricalSession: {
        const QString responsibilityId = fieldValue(fields, "responsibilityId");
        const auto startedAt = instantFromText(fieldValue(fields, "startedAt"));
        if (responsibilityId.isEmpty() || !startedAt) {
            return core::makeError(core::ErrorCode::Validation,
                                   "a historical session needs a responsibility and a start time");
        }
        const auto started = workspace.startActualSession(responsibilityId.toStdString(), std::nullopt, *startedAt);
        if (!started) {
            return started.error();
        }
        const int minutes = fieldValue(fields, "minutes").toInt();
        const auto endedAt = instantFromText(fieldValue(fields, "endedAt"))
            .value_or(*startedAt + std::chrono::minutes(std::max(0, minutes)));
        const auto finished = workspace.finishActualSession(
            started.value().id, endedAt, fieldValue(fields, "progressFraction").toDouble(),
            fieldValue(fields, "outcome").toStdString());
        if (!finished) {
            return finished.error();
        }
        return QString::fromStdString(started.value().id);
    }
    }
    return core::makeError(core::ErrorCode::Unsupported, "unknown record kind");
}

QString removeImportedRecord(application::Workspace &workspace, interoperability::CsvRecordKind kind,
                             const QString &id)
{
    using Kind = interoperability::CsvRecordKind;
    core::Status status;
    switch (kind) {
    case Kind::Responsibility: status = workspace.archiveResponsibility(id.toStdString()); break;
    case Kind::Participant: status = workspace.archiveParticipant(id.toStdString()); break;
    case Kind::Availability: status = workspace.removeAvailability(id.toStdString()); break;
    case Kind::GradeRecord: status = workspace.removeGradeRecord(id.toStdString()); break;
    case Kind::Assessment: status = workspace.removeAssessment(id.toStdString()); break;
    case Kind::CalendarEntry: status = workspace.removeEvent(id.toStdString()); break;
    case Kind::Resource: status = workspace.archiveResource(id.toStdString()); break;
    case Kind::HistoricalSession: status = workspace.removeActualSession(id.toStdString()); break;
    }
    return status ? QString() : errorText(status.error());
}

QString importBatchKey(const QString &importId)
{
    return QString::fromLatin1(kImportBatchPrefix) + importId;
}

QStringList importBatchIds(application::Workspace &workspace)
{
    const auto stored = workspace.preference(kImportBatchIndex, "");
    if (!stored || stored.value().empty()) {
        return {};
    }
    return QString::fromStdString(stored.value()).split(QLatin1Char(','), Qt::SkipEmptyParts);
}

} // namespace
#endif

CsvRecordPreviewView ApplicationWorkspaceFacade::previewRecordImport(
    const QString &path, const QString &kind, const QMap<QString, QString> &mapping,
    const QString &duplicatePolicy, const QString &missingPolicy) const
{
    CsvRecordPreviewView view;
    view.kind = kind;
#ifndef EQUILORIEN_HAS_INTEROP
    Q_UNUSED(path);
    Q_UNUSED(mapping);
    Q_UNUSED(duplicatePolicy);
    Q_UNUSED(missingPolicy);
    view.error = QObject::tr("Importing is not available in this build.");
    return view;
#else
    if (!m_workspace) {
        view.error = QObject::tr("No workspace is open.");
        return view;
    }
    const auto recordKind = recordKindFromText(kind);
    if (!recordKind) {
        view.error = QObject::tr("Unknown record kind.");
        return view;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        view.error = QObject::tr("The file could not be read.");
        return view;
    }
    const auto table = interoperability::parseCsv(file.readAll().toStdString());
    if (!table) {
        view.error = errorText(table.error());
        return view;
    }
    for (const std::string &header : table.value().header) {
        view.sourceHeaders << QString::fromStdString(header);
    }
    const auto options = recordImportOptions(*m_workspace, *recordKind, mapping, table.value().header,
                                             duplicatePolicy, missingPolicy);
    const auto preview = interoperability::previewRecords(table.value(), options, 50);
    if (!preview) {
        view.error = errorText(preview.error());
        return view;
    }
    view.available = true;
    for (const std::string &field : preview.value().targetFields) {
        view.targetFields << QString::fromStdString(field);
    }
    view.totalDataRows = static_cast<int>(preview.value().totalDataRows);
    view.invalidRows = static_cast<int>(preview.value().invalidRows);
    view.duplicateRows = static_cast<int>(preview.value().duplicateRows);
    for (const auto &row : preview.value().rows) {
        CsvRecordRowView rowView;
        rowView.rowNumber = static_cast<int>(row.rowNumber);
        rowView.duplicate = row.duplicate;
        QStringList values;
        for (const auto &[field, value] : row.fields) {
            values << QStringLiteral("%1=%2").arg(QString::fromStdString(field), QString::fromStdString(value));
        }
        rowView.values = values.join(QStringLiteral("; "));
        for (const auto &issue : row.issues) {
            rowView.issues << QStringLiteral("%1: %2 (%3)")
                                  .arg(QString::fromStdString(issue.field),
                                       QString::fromStdString(issue.message),
                                       issue.severity == interoperability::CsvRowIssue::Severity::Error
                                           ? QObject::tr("error")
                                           : QObject::tr("warning"));
        }
        view.rows.push_back(std::move(rowView));
    }
    return view;
#endif
}

QString ApplicationWorkspaceFacade::applyRecordImport(const QString &path, const QString &kind,
                                                      const QMap<QString, QString> &mapping,
                                                      const QString &duplicatePolicy,
                                                      const QString &missingPolicy, QString *importId)
{
    if (importId != nullptr) {
        importId->clear();
    }
#ifndef EQUILORIEN_HAS_INTEROP
    Q_UNUSED(path);
    Q_UNUSED(kind);
    Q_UNUSED(mapping);
    Q_UNUSED(duplicatePolicy);
    Q_UNUSED(missingPolicy);
    return QObject::tr("Importing is not available in this build.");
#else
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    const auto recordKind = recordKindFromText(kind);
    if (!recordKind) {
        return QObject::tr("Unknown record kind.");
    }
    if (duplicatePolicy == QLatin1String("replace")) {
        return QObject::tr("Replacing duplicates is not supported for these records; choose skip or keep.");
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QObject::tr("The file could not be read.");
    }
    const auto table = interoperability::parseCsv(file.readAll().toStdString());
    if (!table) {
        return errorText(table.error());
    }
    const auto options = recordImportOptions(*m_workspace, *recordKind, mapping, table.value().header,
                                             duplicatePolicy, missingPolicy);
    const auto preview =
        interoperability::previewRecords(table.value(), options, table.value().rows.size());
    if (!preview) {
        return errorText(preview.error());
    }
    if (preview.value().invalidRows > 0) {
        return QObject::tr("%1 row(s) are invalid; nothing was imported. Fix the errors in the preview first.")
            .arg(preview.value().invalidRows);
    }

    const QString batchId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QStringList created;
    QStringList failures;
    int skipped = 0;
    for (const auto &row : preview.value().rows) {
        if (row.duplicate && options.duplicatePolicy == interoperability::CsvDuplicatePolicy::Skip) {
            ++skipped;
            continue;
        }
        const auto applied = applyImportedRecord(*m_workspace, *recordKind, row.fields);
        if (!applied) {
            failures << QObject::tr("Row %1: %2")
                            .arg(row.rowNumber)
                            .arg(QString::fromStdString(applied.error().describe()));
            continue;
        }
        created << applied.value();
    }

    if (!failures.isEmpty()) {
        // All or nothing: the rows already written are removed again, so a
        // failed import leaves no partial batch behind.
        for (const QString &id : created) {
            removeImportedRecord(*m_workspace, *recordKind, id);
        }
        return QObject::tr("The import was rolled back because these rows failed: %1")
            .arg(failures.join(QStringLiteral("; ")));
    }

    if (!created.isEmpty()) {
        QJsonObject batch;
        batch.insert(QStringLiteral("kind"), kind);
        QJsonArray ids;
        for (const QString &id : created) {
            ids.append(id);
        }
        batch.insert(QStringLiteral("created"), ids);
        const auto stored = m_workspace->setPreference(
            importBatchKey(batchId).toStdString(),
            QString::fromUtf8(QJsonDocument(batch).toJson(QJsonDocument::Compact)).toStdString());
        if (!stored) {
            return errorText(stored.error());
        }
        QStringList batches = importBatchIds(*m_workspace);
        batches.prepend(batchId);
        const auto indexed = m_workspace->setPreference(kImportBatchIndex,
                                                        batches.join(QLatin1Char(',')).toStdString());
        if (!indexed) {
            return errorText(indexed.error());
        }
        if (importId != nullptr) {
            *importId = batchId;
        }
    }
    Q_UNUSED(skipped)
    return {};
#endif
}

QStringList ApplicationWorkspaceFacade::importBatches() const
{
#ifndef EQUILORIEN_HAS_INTEROP
    return {};
#else
    if (!m_workspace) {
        return {};
    }
    return importBatchIds(*m_workspace);
#endif
}

QString ApplicationWorkspaceFacade::revertImport(const QString &importId)
{
#ifndef EQUILORIEN_HAS_INTEROP
    Q_UNUSED(importId);
    return QObject::tr("Reverting is not available in this build.");
#else
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    const auto stored = m_workspace->preference(importBatchKey(importId).toStdString(), "");
    if (!stored || stored.value().empty()) {
        return QObject::tr("The import no longer exists.");
    }
    const QJsonObject batch = QJsonDocument::fromJson(QByteArray::fromStdString(stored.value())).object();
    const auto recordKind = recordKindFromText(batch.value(QStringLiteral("kind")).toString());
    if (!recordKind) {
        return QObject::tr("The import batch is damaged.");
    }
    QStringList failures;
    for (const auto &value : batch.value(QStringLiteral("created")).toArray()) {
        const QString error = removeImportedRecord(*m_workspace, *recordKind, value.toString());
        if (!error.isEmpty()) {
            failures << error;
        }
    }
    if (!failures.isEmpty()) {
        return QObject::tr("Some imported records could not be reverted: %1").arg(failures.join(QStringLiteral("; ")));
    }
    QStringList batches = importBatchIds(*m_workspace);
    batches.removeAll(importId);
    const auto indexed = m_workspace->setPreference(kImportBatchIndex,
                                                    batches.join(QLatin1Char(',')).toStdString());
    if (!indexed) {
        return errorText(indexed.error());
    }
    const auto cleared = m_workspace->setPreference(importBatchKey(importId).toStdString(), "");
    return cleared ? QString() : errorText(cleared.error());
#endif
}

QString ApplicationWorkspaceFacade::exportRecordsToFile(const QString &kind, const QString &path) const
{
#ifndef EQUILORIEN_HAS_INTEROP
    Q_UNUSED(kind);
    Q_UNUSED(path);
    return QObject::tr("Exporting is not available in this build.");
#else
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto recordKind = recordKindFromText(kind);
    if (!recordKind) {
        return QObject::tr("Unknown record kind.");
    }
    const QString content = QString::fromStdString(
        interoperability::exportRecords(*recordKind, storedRecordFields(*m_workspace, *recordKind)));
    QFile file(path);
    // Not QIODevice::Text: the CSV writer already emits CRLF and a text-mode
    // translation would turn it into CRCRLF, which parses as empty rows.
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return QObject::tr("Could not write %1.").arg(path);
    }
    file.write(content.toUtf8());
    return {};
#endif
}

} // namespace equilorien::desktop
