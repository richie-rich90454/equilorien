#include "core/ApplicationWorkspaceFacade.h"

#include "Academics/Grading.h"
#include "Application/AcademicConfiguration.h"
#include "Application/AcademicPlanner.h"
#include "Application/Counterfactual.h"
#include "Application/DemoWorkspace.h"
#include "Application/FollowUps.h"
#include "Application/JobRunner.h"
#include "Application/PlanningPipeline.h"
#include "Application/RecurrenceSeries.h"
#include "Application/Workspace.h"
#include "Coordination/AvailabilityPackage.h"
#include "Coordination/ClubGroups.h"
#include "Coordination/Fairness.h"
#include "Coordination/OfflineForm.h"
#include "Coordination/Ingestion.h"
#include "Coordination/Meeting.h"
#include "Coordination/Participant.h"
#include "Coordination/Reconciliation.h"
#include "Coordination/Rooms.h"
#include "Coordination/Tutoring.h"
#include "Coordination/World.h"
#include "Core/Log.h"
#include "Core/Time.h"
#include "Decisions/Confidence.h"
#include "Decisions/DecisionEngine.h"
#include "Decisions/MarginalBenefit.h"
#include "Explanations/Renderer.h"
#include "Decisions/Models.h"
#include "Insights/CalibrationProposal.h"
#include "Persistence/Database.h"
#include "Responsibilities/Registry.h"
#include "Responsibilities/Responsibility.h"
#include "Scenarios/Comparison.h"
#include "Scenarios/Dependencies.h"
#include "Scenarios/Overlay.h"
#include "Scenarios/Templates.h"

#ifdef EQUILORIEN_HAS_INTEROP
#include "Interoperability/Csv.h"
#include "Interoperability/Ics.h"
#endif

#include <QByteArray>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSet>
#include <QTime>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace equilorien::desktop {

namespace {

using responsibilities::LifecycleState;

QString translated(const char *text)
{
    // Same context as the responsibilities page so filter values match exactly.
    return QCoreApplication::translate("ResponsibilitiesPage", text);
}

core::Instant instantAtEndOfDay(const QDate &date)
{
    const QDateTime dateTime(date, QTime(23, 59, 0));
    return core::Instant(std::chrono::seconds(dateTime.toSecsSinceEpoch()));
}

core::Instant instantAtStartOfDay(const QDate &date)
{
    const QDateTime dateTime(date, QTime(0, 0, 0));
    return core::Instant(std::chrono::seconds(dateTime.toSecsSinceEpoch()));
}

QDate dateOf(const std::optional<core::Instant> &instant)
{
    if (!instant) {
        return {};
    }
    return QDateTime::fromSecsSinceEpoch(instant->time_since_epoch().count()).date();
}

// The responsibilities page currently exposes four status labels. Domain
// states are mapped onto them without claiming more precision than the UI has.
QString displayStatus(LifecycleState state)
{
    switch (state) {
    case LifecycleState::Inbox:
    case LifecycleState::Active:
    case LifecycleState::Planned:
        return translated("Not started");
    case LifecycleState::InProgress:
    case LifecycleState::Paused:
    case LifecycleState::AwaitingOther:
    case LifecycleState::Submitted:
    case LifecycleState::AwaitingEvaluation:
        return translated("In progress");
    case LifecycleState::Blocked:
        return translated("Blocked");
    case LifecycleState::Completed:
    case LifecycleState::Cancelled:
    case LifecycleState::Expired:
    case LifecycleState::Archived:
        return translated("Done");
    }
    return translated("Not started");
}

LifecycleState domainStatus(const QString &text)
{
    if (text == translated("Not started")) {
        return LifecycleState::Inbox;
    }
    if (text == translated("In progress")) {
        return LifecycleState::InProgress;
    }
    if (text == translated("Blocked")) {
        return LifecycleState::Blocked;
    }
    if (text == translated("Done")) {
        return LifecycleState::Completed;
    }
    return LifecycleState::Inbox;
}

QString errorText(const core::Error &error)
{
    return QString::fromStdString(error.describe());
}

core::Status statusFromText(const QString &text)
{
    if (text.isEmpty()) {
        return {};
    }
    return core::Status{core::makeError(core::ErrorCode::Database, text.toStdString(), "workspace")};
}

// Loads the series beside one event, applies `edit` to it and stores it again.
template <typename Edit>
QString editOccurrence(application::Workspace &workspace, const QString &eventId, Edit &&edit)
{
    auto loaded = application::loadRecurrenceSeries(workspace, eventId.toStdString());
    if (!loaded) {
        return QString::fromStdString(loaded.error().describe());
    }
    if (!loaded.value()) {
        return QObject::tr("This entry has no recurrence series.");
    }
    application::RecurrenceSeries series = *loaded.value();
    const auto edited = edit(series);
    if (!edited) {
        return QString::fromStdString(edited.error().describe());
    }
    const auto stored = application::saveRecurrenceSeries(workspace, series);
    return stored ? QString() : QString::fromStdString(stored.error().describe());
}

int minutesBetween(const core::Instant &from, const core::Instant &to)
{
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(to - from).count();
    return static_cast<int>(std::max<std::int64_t>(0, seconds / 60));
}

core::Instant nowInstant()
{
    return core::Instant(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()));
}

core::Instant instantAt(const QDate &date, const QTime &time)
{
    return core::Instant(std::chrono::seconds(QDateTime(date, time).toSecsSinceEpoch()));
}

QDateTime dateTimeOf(core::Instant instant)
{
    return QDateTime::fromSecsSinceEpoch(instant.time_since_epoch().count());
}

QStringList lockedEventIds(application::Workspace &workspace)
{
    const auto stored = workspace.preference("calendar/locked", "");
    if (!stored) {
        return {};
    }
    return QString::fromStdString(stored.value()).split(QLatin1Char(','), Qt::SkipEmptyParts);
}

QString setEventLocked(application::Workspace &workspace, const QString &id, bool locked)
{
    QStringList ids = lockedEventIds(workspace);
    if (locked && !ids.contains(id)) {
        ids << id;
    } else if (!locked) {
        ids.removeAll(id);
    }
    const auto stored =
        workspace.setPreference("calendar/locked", ids.join(QLatin1Char(',')).toStdString());
    return stored ? QString() : errorText(stored.error());
}

std::optional<persistence::CalendarEventRecord> findEvent(application::Workspace &workspace, const QString &id)
{
    const auto events = workspace.listEvents(
        core::Instant(std::chrono::seconds(0)), core::Instant(std::chrono::seconds(4102444800LL)), 100000);
    if (!events) {
        return std::nullopt;
    }
    const std::string wanted = id.toStdString();
    for (const auto &event : events.value()) {
        if (event.id == wanted) {
            return event;
        }
    }
    return std::nullopt;
}

std::optional<application::Workspace::ReminderRecord> findReminder(
    application::Workspace &workspace, const QString &id)
{
    const auto listed = workspace.listReminders(
        core::Instant(std::chrono::seconds(0)), core::Instant(std::chrono::seconds(4102444800LL)));
    if (!listed) {
        return std::nullopt;
    }
    const std::string wanted = id.toStdString();
    for (const auto &record : listed.value()) {
        if (record.id == wanted) {
            return record;
        }
    }
    return std::nullopt;
}

// Optimistic concurrency: a stored record carries a revision that advances on
// every write. Re-applying an old snapshot must therefore take the current
// revision, not the one the snapshot was taken with.
core::Status applyEvent(application::Workspace &workspace, const persistence::CalendarEventRecord &target)
{
    const auto current = findEvent(workspace, QString::fromStdString(target.id));
    if (!current) {
        return core::makeError(core::ErrorCode::NotFound, "the event no longer exists", target.id);
    }
    persistence::CalendarEventRecord record = target;
    record.revision = current->revision;
    return workspace.updateEvent(record);
}

core::Status applyPlannedSession(
    application::Workspace &workspace, const persistence::PlannedSessionRecord &target)
{
    const auto current = workspace.plannedSession(target.id);
    if (!current) {
        return current.error();
    }
    if (!current.value()) {
        return core::makeError(core::ErrorCode::NotFound, "the planned session no longer exists", target.id);
    }
    persistence::PlannedSessionRecord record = target;
    record.revision = current.value()->revision;
    return workspace.updatePlannedSession(record);
}

struct GradebookSnapshot {
    academics::CourseGradebook book;
    bool hasPolicy = false;
};

// Reconstructs the stored grading policy and recorded results into the shape
// the grading engine evaluates. Nothing is invented: a missing score stays
// Ungraded and a missing policy leaves hasPolicy false.
GradebookSnapshot buildGradebook(application::Workspace &workspace, const std::string &courseId)
{
    GradebookSnapshot snapshot;
    snapshot.book.courseId = academics::CourseId{courseId};

    const auto categories = workspace.listGradingCategories(courseId);
    const auto policyType = workspace.gradingPolicyType(courseId);
    const bool hasCategories = categories && !categories.value().empty();
    snapshot.hasPolicy = hasCategories || (policyType && !policyType.value().empty());

    const std::string type = policyType ? policyType.value() : std::string{};
    if (type == "total_points") {
        snapshot.book.policy.kind = academics::GradingKind::TotalPoints;
    } else if (type == "equal_weight") {
        snapshot.book.policy.kind = academics::GradingKind::EqualWeight;
    } else if (type == "major_minor") {
        snapshot.book.policy.kind = academics::GradingKind::MajorMinor;
    } else if (type == "weighted" || hasCategories) {
        snapshot.book.policy.kind = academics::GradingKind::WeightedCategories;
    } else {
        snapshot.book.policy.kind = academics::GradingKind::TotalPoints;
    }

    QSet<QString> categoryNames;
    if (hasCategories) {
        for (const auto &category : categories.value()) {
            academics::CategoryNode node;
            node.name = category.name;
            node.weight = core::Weight(category.weight);
            if (category.dropLowest && *category.dropLowest > 0) {
                node.dropLowest = *category.dropLowest;
            }
            snapshot.book.policy.categories.push_back(std::move(node));
            categoryNames.insert(QString::fromStdString(category.name));
        }
    }

    const auto assessments = workspace.listAssessments(courseId);
    const auto gradeRecords = workspace.listGradeRecords(courseId);
    std::map<std::string, persistence::GradeRecordRecord> recordsByAssessment;
    std::vector<persistence::GradeRecordRecord> freeRecords;
    if (gradeRecords) {
        for (const auto &record : gradeRecords.value()) {
            if (record.assessmentId) {
                recordsByAssessment[*record.assessmentId] = record;
            } else {
                freeRecords.push_back(record);
            }
        }
    }

    if (assessments) {
        for (const auto &assessment : assessments.value()) {
            academics::GradeEntry entry;
            entry.assessmentId = academics::AssessmentId{assessment.id};
            entry.title = assessment.title;
            if (!assessment.category.empty()
                && categoryNames.contains(QString::fromStdString(assessment.category))) {
                entry.categoryPath = {assessment.category};
            }
            entry.dueAt = assessment.dueAt;
            entry.extraCredit = assessment.extraCredit;
            entry.maxScore = assessment.maxPoints.value_or(100.0);
            if (entry.maxScore <= 0.0) {
                entry.maxScore = 100.0;
            }
            entry.weight = core::Weight(assessment.weight > 0.0 ? assessment.weight : 1.0);
            entry.expectedPercent = assessment.expectedPercentage;
            entry.ceilingPercent = assessment.ceilingPercentage;
            entry.targetPercent = assessment.targetPercentage;

            const auto record = recordsByAssessment.find(assessment.id);
            if (record != recordsByAssessment.end()) {
                entry.score = record->second.pointsEarned;
                if (record->second.pointsPossible > 0.0) {
                    entry.maxScore = record->second.pointsPossible;
                }
                entry.status = record->second.exempt ? academics::ScoreStatus::Exempt
                                                     : academics::ScoreStatus::Graded;
            } else if (assessment.recordedScore) {
                entry.score = *assessment.recordedScore;
                entry.status = academics::ScoreStatus::Graded;
            } else {
                entry.status = academics::ScoreStatus::Ungraded;
            }
            snapshot.book.entries.push_back(std::move(entry));
        }
    }

    for (const auto &record : freeRecords) {
        academics::GradeEntry entry;
        entry.assessmentId = academics::AssessmentId{record.id};
        entry.title = record.letterGrade.empty() ? record.id : record.letterGrade;
        entry.score = record.pointsEarned;
        entry.maxScore = record.pointsPossible > 0.0 ? record.pointsPossible : 100.0;
        entry.weight = core::Weight(record.pointsPossible > 0.0 ? record.pointsPossible : 1.0);
        entry.status = record.exempt ? academics::ScoreStatus::Exempt : academics::ScoreStatus::Graded;
        snapshot.book.entries.push_back(std::move(entry));
    }
    return snapshot;
}

core::LocalDate localDateOf(const QDate &date)
{
    return core::LocalDate{date.year(), date.month(), date.day()};
}

QString text(const std::string &value)
{
    return QString::fromStdString(value);
}

// Bridges the platform time-zone database to the domain converter using Qt.
class QtTimeZoneConverter final : public core::TimeZoneConverter {
public:
    std::optional<core::Instant> toInstant(const core::ZonedDateTime &local) const override
    {
        const QTimeZone zone(QByteArray::fromStdString(local.timeZoneId));
        if (!zone.isValid()) {
            return std::nullopt;
        }
        const QDateTime dateTime(
            QDate(local.date.year, local.date.month, local.date.day),
            QTime(local.time.hour, local.time.minute, local.time.second),
            zone);
        if (!dateTime.isValid()) {
            return std::nullopt;
        }
        return core::Instant(std::chrono::seconds(dateTime.toSecsSinceEpoch()));
    }

    core::ZonedDateTime toLocal(core::Instant instant, const std::string &timeZoneId) const override
    {
        QTimeZone zone(QByteArray::fromStdString(timeZoneId));
        if (!zone.isValid()) {
            zone = QTimeZone::UTC;
        }
        const QDateTime dateTime = QDateTime::fromSecsSinceEpoch(instant.time_since_epoch().count(), zone);
        return core::ZonedDateTime{
            core::LocalDate{dateTime.date().year(), dateTime.date().month(), dateTime.date().day()},
            core::LocalTime{dateTime.time().hour(), dateTime.time().minute(), dateTime.time().second()},
            timeZoneId};
    }

    bool isValidZone(const std::string &timeZoneId) const override
    {
        return QTimeZone(QByteArray::fromStdString(timeZoneId)).isValid();
    }
};

insights::ProposalState proposalStateFrom(const std::string &status)
{
    using insights::ProposalState;
    if (status == "accepted") {
        return ProposalState::Accepted;
    }
    if (status == "rejected") {
        return ProposalState::Rejected;
    }
    if (status == "modified") {
        return ProposalState::Modified;
    }
    if (status == "reset") {
        return ProposalState::Reset;
    }
    // "proposed" and "submitted" are the same open state.
    return ProposalState::Submitted;
}

double proposalMultiplierFrom(const std::string &payload)
{
    bool ok = false;
    const double value = QString::fromStdString(payload).trimmed().toDouble(&ok);
    return ok && value > 0.0 ? value : 1.0;
}

// Applies the Insights proposal state machine and stores the resulting state.
QString transitionCalibration(
    application::Workspace &workspace,
    const QString &id,
    const char *action,
    double multiplier = 0.0)
{
    const auto loaded = workspace.calibrationProposal(id.toStdString());
    if (!loaded) {
        return errorText(loaded.error());
    }
    if (!loaded.value()) {
        return QObject::tr("The calibration proposal no longer exists.");
    }
    persistence::CalibrationProposalRecord record = loaded.value().value();

    insights::CalibrationProposal proposal;
    proposal.id = record.id;
    proposal.targetModel = record.calibrationModelId;
    proposal.rationale = record.rationale;
    proposal.suggestedMultiplier = proposalMultiplierFrom(record.payload);
    proposal.state = proposalStateFrom(record.status);

    const core::Instant at = nowInstant();
    const std::string name(action);
    core::Result<insights::CalibrationProposal> transitioned = insights::resetProposal(proposal, at);
    if (name == "accept") {
        transitioned = insights::acceptProposal(proposal, at);
    } else if (name == "reject") {
        transitioned = insights::rejectProposal(proposal, at);
    } else if (name == "modify") {
        transitioned = insights::modifyProposal(proposal, multiplier, at);
    } else if (name == "reset") {
        transitioned = insights::resetProposal(proposal, at);
    } else {
        return QObject::tr("Unknown calibration action.");
    }
    if (!transitioned) {
        return errorText(transitioned.error());
    }

    record.status = insights::toString(transitioned.value().state);
    if (transitioned.value().modifiedMultiplier) {
        record.payload = QString::number(*transitioned.value().modifiedMultiplier, 'g', 12).toStdString();
    }
    const auto stored = workspace.updateCalibrationProposal(record);
    if (!stored) {
        return errorText(stored.error());
    }
    return {};
}

#ifdef EQUILORIEN_HAS_INTEROP
QString importIcsText(application::Workspace& workspace, const std::string& content, const std::string& sourceName)
{
    const QtTimeZoneConverter converter;
    interoperability::IcsImportOptions options;
    options.timeZoneConverter = &converter;
    options.floatingTimeZone = "UTC";
    options.sourceName = sourceName;
    const auto imported = interoperability::importIcs(content, options);
    if (!imported) {
        return errorText(imported.error());
    }
    int added = 0;
    for (const auto& event : imported.value().events) {
        if (!event.start.instant) {
            continue;
        }
        persistence::CalendarEventRecord record;
        record.title = event.summary;
        record.description = event.description;
        record.location = event.location;
        record.startsAt = *event.start.instant;
        record.endsAt = record.startsAt + std::chrono::minutes(60);
        if (event.end && event.end->instant) {
            record.endsAt = *event.end->instant;
        } else if (event.duration) {
            record.endsAt = record.startsAt + std::chrono::seconds(event.duration->seconds());
        }
        record.allDay = event.isAllDay();
        record.externalUid = event.uid;
        record.externalSource = sourceName;
        const auto stored = workspace.addEvent(record);
        if (!stored) {
            return errorText(stored.error());
        }
        ++added;
    }
    if (added == 0) {
        return QObject::tr("No dated events were found in that file.");
    }
    return {};
}

QString importCsvText(application::Workspace& workspace, const std::string& content, const std::string& sourceName)
{
    const QtTimeZoneConverter converter;
    const auto table = interoperability::parseCsv(content);
    if (!table) {
        return errorText(table.error());
    }
    interoperability::CsvImportOptions options;
    options.defaultTimeZone = "UTC";
    options.timeZoneConverter = &converter;
    bool hasTitle = false;
    bool hasStartDate = false;
    for (std::size_t index = 0; index < table.value().header.size(); ++index) {
        const QString name = QString::fromStdString(table.value().header[index]).trimmed().toLower();
        interoperability::CsvField field = interoperability::CsvField::Ignore;
        if (name == QLatin1String("title") || name == QLatin1String("summary") || name == QLatin1String("name")) {
            field = interoperability::CsvField::Title;
        } else if (name == QLatin1String("date") || name == QLatin1String("start date")
                   || name == QLatin1String("startdate")) {
            field = interoperability::CsvField::StartDate;
        } else if (name == QLatin1String("start") || name == QLatin1String("start time")
                   || name == QLatin1String("starttime")) {
            field = interoperability::CsvField::StartTime;
        } else if (name == QLatin1String("end date") || name == QLatin1String("enddate")) {
            field = interoperability::CsvField::EndDate;
        } else if (name == QLatin1String("end") || name == QLatin1String("end time")
                   || name == QLatin1String("endtime")) {
            field = interoperability::CsvField::EndTime;
        } else if (name == QLatin1String("location")) {
            field = interoperability::CsvField::Location;
        } else if (name == QLatin1String("notes") || name == QLatin1String("description")) {
            field = interoperability::CsvField::Notes;
        } else if (name == QLatin1String("uid")) {
            field = interoperability::CsvField::Uid;
        }
        if (field != interoperability::CsvField::Ignore) {
            options.mapping.push_back({field, static_cast<int>(index), {}});
            hasTitle = hasTitle || field == interoperability::CsvField::Title;
            hasStartDate = hasStartDate || field == interoperability::CsvField::StartDate;
        }
    }
    if (!hasTitle || !hasStartDate) {
        return QObject::tr("The CSV needs a title and a start date column.");
    }
    const auto preview = interoperability::previewCsv(table.value(), options, table.value().rows.size());
    if (!preview) {
        return errorText(preview.error());
    }
    int added = 0;
    for (const auto& row : preview.value().rows) {
        if (!row.event.startDate) {
            continue;
        }
        const QDate date(
            row.event.startDate->year, row.event.startDate->month, row.event.startDate->day);
        const QTime time = row.event.startTime
            ? QTime(row.event.startTime->hour, row.event.startTime->minute, row.event.startTime->second)
            : QTime(0, 0);
        persistence::CalendarEventRecord record;
        record.title = row.event.title;
        record.location = row.event.location;
        record.description = row.event.notes;
        record.startsAt = instantAt(date, time);
        record.endsAt = record.startsAt + std::chrono::minutes(60);
        if (row.event.endDate) {
            const QDate endDate(
                row.event.endDate->year, row.event.endDate->month, row.event.endDate->day);
            const QTime endTime = row.event.endTime
                ? QTime(row.event.endTime->hour, row.event.endTime->minute, row.event.endTime->second)
                : time;
            const core::Instant endsAt = instantAt(endDate, endTime);
            if (endsAt > record.startsAt) {
                record.endsAt = endsAt;
            }
        }
        record.allDay = row.event.allDay;
        record.externalUid = row.event.uid;
        record.externalSource = sourceName;
        const auto stored = workspace.addEvent(record);
        if (!stored) {
            return errorText(stored.error());
        }
        ++added;
    }
    if (added == 0) {
        return QObject::tr("No rows with a start date were imported.");
    }
    return {};
}
#endif

// Parses the canonical preparation-benefit formula. The stored text is the
// only source of the parameters; a missing or unknown field falls back to the
// documented model default rather than to a value invented here.
std::optional<decisions::PreparationBenefitModel::Parameters> parsePreparationFormula(const QString &formula)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(formula.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("kind")).toString() != QLatin1String("preparation")) {
        return std::nullopt;
    }
    decisions::PreparationBenefitModel::Parameters parameters;
    const auto number = [&object](const char *key, double fallback) {
        const QJsonValue value = object.value(QLatin1String(key));
        return value.isDouble() ? value.toDouble() : fallback;
    };
    parameters.pointsPerHour = number("pointsPerHour", parameters.pointsPerHour);
    parameters.diminishingAfterHours = number("diminishingAfterHours", parameters.diminishingAfterHours);
    parameters.diminishingFactor = number("diminishingFactor", parameters.diminishingFactor);
    parameters.maximumImprovement = number("maximumImprovement", parameters.maximumImprovement);
    if (parameters.pointsPerHour < 0.0 || parameters.diminishingAfterHours < 0.0
        || parameters.diminishingFactor < 0.0 || parameters.maximumImprovement < 0.0) {
        return std::nullopt;
    }
    return parameters;
}

QString modelKeyFor(const QString &name)
{
    QString key;
    for (const QChar character : name.toLower()) {
        if (character.isLetterOrNumber()) {
            key.append(character);
        } else if (!key.isEmpty() && !key.endsWith(QLatin1Char('-'))) {
            key.append(QLatin1Char('-'));
        }
    }
    while (key.endsWith(QLatin1Char('-'))) {
        key.chop(1);
    }
    return key;
}

} // namespace

// One record per submitted job. The payload is produced on a worker thread and
// copied here only after the workspace revision check passed, so a stale result
// is never visible to a page.
struct ApplicationWorkspaceFacade::BackgroundJobs {
    struct Payload {
        PreparationRunView run;
        PreparationFrontierView frontier;
        QString text;
        std::vector<persistence::CalendarEventRecord> events;
        bool isPreparationRun = false;
        bool isFrontier = false;
        bool isImport = false;
        bool isBackupVerification = false;
    };
    struct Record {
        BackgroundJobView view;
        std::shared_ptr<application::Job<Payload>> job;
        Payload payload;
        bool resultReady = false;
    };

    explicit BackgroundJobs(std::size_t workers)
        : runner(std::make_unique<application::JobRunner>(workers))
    {
    }
    ~BackgroundJobs() { runner->shutdown(); }

    std::unique_ptr<application::JobRunner> runner;
    mutable std::mutex mutex;
    std::map<int, Record> records;
    int nextId = 1;
};

ApplicationWorkspaceFacade::ApplicationWorkspaceFacade()
    : m_backgroundJobs(std::make_unique<BackgroundJobs>(2))
{
}
ApplicationWorkspaceFacade::~ApplicationWorkspaceFacade() = default;

QString ApplicationWorkspaceFacade::openOrCreate(const QString &path)
{
    if (path.trimmed().isEmpty()) {
        return QObject::tr("No database path was given.");
    }
    const bool exists = QFileInfo::exists(path);
    bool migrates = false;
    if (exists) {
        if (const auto inspected = persistence::inspectDatabase(path.toStdString()); inspected) {
            migrates = inspected.value().kind == persistence::DatabaseKind::OlderEquilorien;
        }
    }
    auto opened = exists
        ? application::Workspace::open(path.toStdString(), false, true)
        : application::Workspace::createNew(path.toStdString());
    if (!opened) {
        if (migrates) {
            core::Log::instance().log(core::LogLevel::Error, core::LogCategory::Migration,
                                      "database migration failed",
                                      {{"errorCode", std::to_string(static_cast<int>(opened.error().code))}});
        }
        core::Log::instance().log(
            core::LogLevel::Error,
            core::LogCategory::Database,
            "workspace could not be opened",
            {{"path", path.toStdString()},
             {"errorCode", std::to_string(static_cast<int>(opened.error().code))}});
        return errorText(opened.error());
    }
    m_workspace = opened.take();
    m_activeSessionId.clear();
    m_activeSessionStartedAt = QDateTime();
    m_historyRevision = m_workspace->revision().value();

    const auto& info = m_workspace->info();
    core::Log::instance().log(
        core::LogLevel::Info,
        core::LogCategory::Database,
        exists ? "workspace opened" : "workspace created",
        {{"path", path.toStdString()},
         {"databaseKind", persistence::toString(info.databaseStatus.kind)},
         {"readOnly", info.readOnly ? "true" : "false"}});
    if (info.databaseStatus.kind == persistence::DatabaseKind::OlderEquilorien) {
        core::Log::instance().log(
            core::LogLevel::Warning, core::LogCategory::Migration, "workspace uses an older schema version");
    }
    if (migrates) {
        core::Log::instance().log(core::LogLevel::Info, core::LogCategory::Migration,
                                  "database migrated to the current schema");
    }

    // Recover a session left open by an earlier run instead of pretending none exists.
    if (auto open = m_workspace->openActualSession(); open && open.value()) {
        m_activeSessionId = QString::fromStdString(open.value()->id);
        m_activeSessionStartedAt = QDateTime::fromSecsSinceEpoch(open.value()->startedAt.time_since_epoch().count());
    }
    // The opt-in automatic backup runs when the workspace opens, then keeps
    // only the configured number of backups.
    if (automaticBackupEnabled()) {
        const QString error = createBackup();
        if (!error.isEmpty()) {
            core::Log::instance().log(core::LogLevel::Error, core::LogCategory::Database,
                                      "automatic backup failed", {{"error", error.toStdString()}});
        }
    }
    return {};
}

QString ApplicationWorkspaceFacade::openWorkspaceReadOnly(const QString &path)
{
    if (path.trimmed().isEmpty()) {
        return QObject::tr("No database path was given.");
    }
    auto opened = application::Workspace::open(path.toStdString(), true);
    if (!opened) {
        core::Log::instance().log(
            core::LogLevel::Error,
            core::LogCategory::Database,
            "workspace could not be opened read-only",
            {{"path", path.toStdString()},
             {"errorCode", std::to_string(static_cast<int>(opened.error().code))}});
        return errorText(opened.error());
    }
    m_workspace = opened.take();
    m_activeSessionId.clear();
    m_activeSessionStartedAt = QDateTime();
    m_historyRevision = m_workspace->revision().value();
    core::Log::instance().log(core::LogLevel::Info, core::LogCategory::Database, "workspace opened read-only",
                              {{"path", path.toStdString()}});
    return {};
}

bool ApplicationWorkspaceFacade::hasWorkspace() const
{
    return m_workspace != nullptr;
}

WorkspaceStatus ApplicationWorkspaceFacade::status() const
{
    WorkspaceStatus result;
    if (!m_workspace) {
        return result;
    }
    result.isOpen = true;
    result.location = QString::fromStdString(m_workspace->info().path);
    result.name = QFileInfo(result.location).completeBaseName();
    return result;
}

bool ApplicationWorkspaceFacade::canEdit() const
{
    return m_workspace != nullptr && !m_workspace->readOnly();
}

QList<ScheduleEntry> ApplicationWorkspaceFacade::schedule(const QDate &from, const QDate &to) const
{
    QList<ScheduleEntry> entries;
    if (!m_workspace || !from.isValid() || !to.isValid() || from > to) {
        return entries;
    }
    const auto events = m_workspace->listEvents(instantAtStartOfDay(from), instantAtStartOfDay(to.addDays(1)));
    if (!events) {
        return entries;
    }
    const QStringList lockedEvents = lockedEventIds(*m_workspace);
    for (const auto &event : events.value()) {
        const QDateTime startsAt = QDateTime::fromSecsSinceEpoch(event.startsAt.time_since_epoch().count());
        ScheduleEntry entry;
        entry.id = QString::fromStdString(event.id);
        entry.title = QString::fromStdString(event.title);
        entry.date = startsAt.date();
        entry.start = event.allDay ? QTime() : startsAt.time();
        entry.durationMinutes = minutesBetween(event.startsAt, event.endsAt);
        entry.kind = event.allDay ? QStringLiteral("all-day") : QStringLiteral("event");
        entry.locked = lockedEvents.contains(entry.id);
        entries.push_back(entry);
    }

    const core::Instant begin = instantAtStartOfDay(from);
    const core::Instant end = instantAtStartOfDay(to.addDays(1));
    std::map<std::string, std::string> responsibilityTitles;
    if (const auto responsibilities = m_workspace->listResponsibilities(10000); responsibilities) {
        for (const auto &responsibility : responsibilities.value()) {
            responsibilityTitles[responsibility.id.value()] = responsibility.title;
        }
    }
    auto titleOf = [&responsibilityTitles](const std::string &id) {
        const auto found = responsibilityTitles.find(id);
        return found == responsibilityTitles.end() ? QString::fromStdString(id)
                                                    : QString::fromStdString(found->second);
    };

    if (const auto planned = m_workspace->listPlannedSessions(begin, end); planned) {
        for (const auto &session : planned.value()) {
            const QDateTime startsAt = QDateTime::fromSecsSinceEpoch(session.startsAt.time_since_epoch().count());
            ScheduleEntry entry;
            entry.id = QString::fromStdString(session.id);
            entry.title = titleOf(session.responsibilityId);
            entry.date = startsAt.date();
            entry.start = startsAt.time();
            entry.durationMinutes = session.plannedMinutes > 0
                ? static_cast<int>(session.plannedMinutes)
                : minutesBetween(session.startsAt, session.endsAt);
            entry.kind = QStringLiteral("planned session");
            entry.locked = session.status == QLatin1String("locked");
            entries.push_back(entry);
        }
    }
    if (const auto actual = m_workspace->listActualSessions(begin, end); actual) {
        for (const auto &session : actual.value()) {
            const QDateTime startedAt = QDateTime::fromSecsSinceEpoch(session.startedAt.time_since_epoch().count());
            ScheduleEntry entry;
            entry.id = QString::fromStdString(session.id);
            entry.title = titleOf(session.responsibilityId);
            entry.date = startedAt.date();
            entry.start = startedAt.time();
            entry.durationMinutes = static_cast<int>(session.minutes);
            entry.kind = QStringLiteral("actual session");
            entries.push_back(entry);
        }
    }
    return entries;
}

QList<DurationAccuracyView> ApplicationWorkspaceFacade::durationAccuracy() const
{
    QList<DurationAccuracyView> views;
    if (!m_workspace) {
        return views;
    }
    const QDateTime now = QDateTime::currentDateTime();
    const core::Instant from(std::chrono::seconds(now.addDays(-30).toSecsSinceEpoch()));
    const core::Instant to(std::chrono::seconds(now.toSecsSinceEpoch()));
    std::map<std::string, std::string> titles;
    if (const auto listed = m_workspace->listResponsibilities(10000)) {
        for (const auto &responsibility : listed.value()) {
            titles[responsibility.id.value()] = responsibility.title;
        }
    }
    struct Totals {
        int planned = 0;
        int actual = 0;
        int sessions = 0;
    };
    std::map<std::string, Totals> totals;
    if (const auto planned = m_workspace->listPlannedSessions(from, to)) {
        for (const auto &session : planned.value()) {
            const int minutes = session.plannedMinutes > 0
                ? static_cast<int>(session.plannedMinutes)
                : minutesBetween(session.startsAt, session.endsAt);
            totals[session.responsibilityId].planned += std::max(0, minutes);
        }
    }
    if (const auto actual = m_workspace->listActualSessions(from, to)) {
        for (const auto &session : actual.value()) {
            totals[session.responsibilityId].actual += static_cast<int>(std::max<std::int64_t>(0, session.minutes));
            ++totals[session.responsibilityId].sessions;
        }
    }
    for (const auto &[id, total] : totals) {
        if (total.planned == 0 && total.actual == 0) {
            continue;
        }
        DurationAccuracyView view;
        const auto title = titles.find(id);
        view.title = title == titles.end() ? QString::fromStdString(id) : QString::fromStdString(title->second);
        view.plannedMinutes = total.planned;
        view.actualMinutes = total.actual;
        view.recordedSessions = total.sessions;
        views.push_back(std::move(view));
    }
    return views;
}

TodayRecommendationView ApplicationWorkspaceFacade::todayRecommendation() const
{
    TodayRecommendationView view;
    if (!m_workspace) {
        view.status = QObject::tr("No workspace is open.");
        return view;
    }
    const auto listed = m_workspace->listResponsibilities(10000);
    if (!listed) {
        view.status = errorText(listed.error());
        return view;
    }
    const QDateTime now = QDateTime::currentDateTime();
    const core::Instant nowValue(std::chrono::seconds(now.toSecsSinceEpoch()));
    const core::Instant dayEnd = instantAtEndOfDay(now.date());
    const int usableMinutes = std::max(0, 24 * 60 - now.time().hour() * 60 - now.time().minute());

    // Candidates are open responsibilities with a usable effort estimate; an
    // unknown effort stays unknown and never ranks as if it were cheap.
    std::vector<responsibilities::Responsibility> candidates;
    std::map<std::string, int> remainingById;
    for (auto responsibility : listed.value()) {
        if (!responsibility.isOpen()) {
            continue;
        }
        const auto metrics = m_workspace->recordedMetrics(responsibility.id.value());
        if (!metrics) {
            continue;
        }
        core::Provenance provenance;
        provenance.source = core::MetricSource::User;
        provenance.unit = "minutes";
        if (metrics.value().estimatedEffortMinutes) {
            const int minutes = static_cast<int>(std::max<double>(0.0, *metrics.value().estimatedEffortMinutes));
            remainingById[responsibility.id.value()] = minutes;
            responsibility.remainingEffort =
                core::Metric<core::Duration>::estimated(core::Duration::fromMinutes(minutes), provenance);
        }
        candidates.push_back(std::move(responsibility));
    }
    if (candidates.empty()) {
        view.status = QObject::tr("No open responsibility with a recorded effort estimate.");
        return view;
    }
    // Deadlines first, then the ones that fit the remaining day.
    std::sort(candidates.begin(), candidates.end(), [](const auto &left, const auto &right) {
        const auto leftDue = left.deadline ? left.deadline->time_since_epoch().count() : std::int64_t{1} << 60;
        const auto rightDue = right.deadline ? right.deadline->time_since_epoch().count() : std::int64_t{1} << 60;
        if (leftDue != rightDue) {
            return leftDue < rightDue;
        }
        return left.id.value() < right.id.value();
    });
    if (candidates.size() > 8) {
        candidates.resize(8);
    }

    decisions::PreparationBenefitModel benefit;
    decisions::ThreePointDurationModel duration;
    decisions::DecisionEngine engine(benefit, duration);
    decisions::DecisionContext context;
    context.now = nowValue;
    context.evaluation.id = "today";
    context.evaluation.horizon = core::Interval{nowValue, dayEnd};
    context.evaluation.availableEffort = core::Duration::fromMinutes(usableMinutes);
    context.evaluation.objectiveId = "today-next-action";
    context.evaluation.stateRevision = std::to_string(m_workspace->revision().value());
    context.maxCombinations = 512;

    std::vector<decisions::ResponsibilityDecision> decisionsList;
    for (const auto &responsibility : candidates) {
        decisions::ResponsibilityDecision decision;
        decision.responsibility = responsibility;
        decisions::ActionOption start;
        start.id = "start-now";
        start.kind = decisions::ActionKind::CompleteNow;
        start.effortNow = responsibility.remainingEffort.hasValue()
            ? responsibility.remainingEffort.value()
            : core::Duration::zero();
        decision.actions.push_back(std::move(start));
        decisions::ActionOption skip;
        skip.id = "do-nothing";
        skip.kind = decisions::ActionKind::DoNothing;
        skip.deferredEffort = decision.actions.front().effortNow;
        decision.actions.push_back(std::move(skip));
        decisionsList.push_back(std::move(decision));
    }

    const decisions::DecisionResult result = engine.evaluate(context, decisionsList);
    if (result.alternatives.empty()) {
        view.status = QString::fromStdString(result.statusDetail);
        return view;
    }
    const decisions::DecisionAlternative &best = result.alternatives.front();
    for (const auto &outcome : best.outcomes) {
        if (outcome.kind == decisions::ActionKind::DoNothing) {
            continue;
        }
        view.responsibilityId = QString::fromStdString(outcome.responsibilityId);
        for (const auto &responsibility : candidates) {
            if (responsibility.id.value() == outcome.responsibilityId) {
                view.title = QString::fromStdString(responsibility.title);
                break;
            }
        }
        break;
    }
    if (view.responsibilityId.isEmpty()) {
        view.status = QObject::tr("The decision engine recommends doing nothing in the remaining time.");
        return view;
    }
    view.available = true;

    QStringList rationale;
    rationale << QObject::tr("The decision engine compared %1 candidate action(s) for the remaining %2 min.")
                     .arg(decisionsList.size())
                     .arg(usableMinutes);
    if (best.objectiveValue) {
        rationale << QObject::tr("Best expected improvement: %1 %2.")
                         .arg(*best.objectiveValue, 0, 'f', 2)
                         .arg(QString::fromStdString(best.objectiveUnit));
    } else {
        rationale << QObject::tr("No single aggregate objective is claimed; the trade-offs are listed below.");
    }
    for (const auto &tradeoff : best.tradeoffs) {
        rationale << QString::fromStdString(tradeoff);
    }
    rationale << QObject::tr("Solver status: %1.").arg(QString::fromStdString(core::toString(result.status)));
    view.rationale = rationale.join(QLatin1Char(' '));

    for (std::size_t index = 1; index < result.alternatives.size() && view.alternatives.size() < 4; ++index) {
        const decisions::DecisionAlternative &alternative = result.alternatives[index];
        view.alternatives << (alternative.objectiveValue
            ? QObject::tr("%1 - %2 %3").arg(QString::fromStdString(alternative.label))
                  .arg(*alternative.objectiveValue, 0, 'f', 2)
                  .arg(QString::fromStdString(alternative.objectiveUnit))
            : QObject::tr("%1 - no comparable objective").arg(QString::fromStdString(alternative.label)));
    }

    // What an overrun of the recommended work would put at risk: the open
    // responsibilities with the least slack before their deadline.
    struct Threat {
        QString text;
        std::int64_t slack;
    };
    std::vector<Threat> threats;
    for (const auto &responsibility : listed.value()) {
        if (!responsibility.isOpen() || !responsibility.deadline) {
            continue;
        }
        const auto minutesUntil = std::chrono::duration_cast<std::chrono::minutes>(
            *responsibility.deadline - nowValue).count();
        const auto effort = remainingById.find(responsibility.id.value());
        const int work = effort == remainingById.end() ? 0 : effort->second;
        const std::int64_t slack = minutesUntil - work;
        if (slack > 24 * 60) {
            continue;
        }
        threats.push_back(Threat{
            QObject::tr("%1 - due %2, %3 min of work left (slack %4 min)")
                .arg(QString::fromStdString(responsibility.title),
                     QDateTime::fromSecsSinceEpoch(responsibility.deadline->time_since_epoch().count())
                         .toString(QLocale().dateTimeFormat(QLocale::ShortFormat)))
                .arg(work)
                .arg(slack),
            slack});
    }
    std::sort(threats.begin(), threats.end(), [](const Threat &left, const Threat &right) {
        return left.slack < right.slack;
    });
    for (std::size_t index = 0; index < threats.size() && index < 5; ++index) {
        view.threatened << threats[index].text;
    }
    return view;
}

QList<ResponsibilitySummary> ApplicationWorkspaceFacade::responsibilities() const
{
    QList<ResponsibilitySummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto listed = m_workspace->listResponsibilities();
    if (!listed) {
        return summaries;
    }
    for (const auto &responsibility : listed.value()) {
        ResponsibilitySummary summary;
        summary.id = QString::fromStdString(responsibility.id.value());
        summary.title = QString::fromStdString(responsibility.title);
        summary.category = QString::fromStdString(responsibility.categoryId);
        summary.status = displayStatus(responsibility.status);
        summary.dueDate = dateOf(responsibility.deadline);
        const auto metrics = m_workspace->recordedMetrics(responsibility.id.value());
        if (metrics) {
            summary.importance = metrics.value().importance.value_or(0.0);
            summary.urgency = metrics.value().urgency.value_or(0.0);
        }
        summaries.push_back(summary);
    }
    return summaries;
}

QList<CourseSummary> ApplicationWorkspaceFacade::courses() const
{
    QList<CourseSummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto listed = m_workspace->listCourses();
    if (!listed) {
        return summaries;
    }
    for (const auto &course : listed.value()) {
        CourseSummary summary;
        summary.id = QString::fromStdString(course.id);
        summary.code = QString::fromStdString(course.code);
        summary.title = QString::fromStdString(course.title);
        summary.hasProjection = false;
        summary.hasGoal = false;
        if (const auto stored = m_workspace->preference("academic.goal." + course.id, "");
            stored && !stored.value().empty()) {
            if (auto goal = application::decodeCourseGoal(stored.value())) {
                summary.hasGoal = true;
                summary.goalPercent = goal.value().targetPercent;
            }
        }

        // A grade is only shown when the grading engine has enough recorded
        // results to evaluate the course; otherwise it stays unavailable.
        const auto grades = m_workspace->listGradeRecords(course.id);
        if (grades && !grades.value().empty()) {
            academics::CourseGradebook book;
            book.courseId = academics::CourseId{course.id};
            book.policy.kind = academics::GradingKind::TotalPoints;
            book.policy.entryAggregation = academics::EntryAggregation::TotalPoints;
            for (const auto &grade : grades.value()) {
                academics::GradeEntry entry;
                entry.assessmentId = academics::AssessmentId{grade.assessmentId.value_or(grade.id)};
                entry.title = grade.letterGrade.empty() ? grade.id : grade.letterGrade;
                entry.score = grade.pointsEarned;
                entry.maxScore = grade.pointsPossible > 0.0 ? grade.pointsPossible : 100.0;
                entry.weight = core::Weight(grade.pointsPossible > 0.0 ? grade.pointsPossible : 1.0);
                entry.status = grade.exempt ? academics::ScoreStatus::Exempt
                                            : academics::ScoreStatus::Graded;
                book.entries.push_back(entry);
            }
            if (const auto evaluation = academics::evaluateGradebook(book); evaluation) {
                const auto &result = evaluation.value();
                if (result.current.available()) {
                    summary.hasCurrentGrade = true;
                    summary.currentPercent = *result.current.value();
                }
                if (result.projected.available()) {
                    summary.hasProjection = true;
                    summary.projectedPercent = *result.projected.value();
                }
            }
        }
        summaries.push_back(summary);
    }
    return summaries;
}

QList<DecisionSummary> ApplicationWorkspaceFacade::decisions() const
{
    QList<DecisionSummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto runs = m_workspace->listDecisionRuns();
    if (!runs) {
        return summaries;
    }
    for (const auto &run : runs.value()) {
        DecisionSummary summary;
        summary.id = QString::fromStdString(run.id);
        summary.title = QString::fromStdString(run.question);
        summary.status = QString::fromStdString(run.status);
        if (const auto results = m_workspace->listDecisionResults(run.id); results) {
            summary.alternativeCount = static_cast<int>(results.value().size());
        }
        summaries.push_back(summary);
    }
    return summaries;
}

QList<ScenarioSummary> ApplicationWorkspaceFacade::scenarios() const
{
    QList<ScenarioSummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto listed = m_workspace->listScenarios();
    if (!listed) {
        return summaries;
    }
    for (const auto &record : listed.value()) {
        ScenarioSummary summary;
        summary.id = text(record.id);
        summary.name = text(record.name);
        summary.status = text(record.status);
        if (const auto changes = m_workspace->listScenarioChanges(record.id); changes) {
            summary.changeCount = static_cast<int>(changes.value().size());
        }
        summaries.push_back(summary);
    }
    return summaries;
}

QList<CoordinationSummary> ApplicationWorkspaceFacade::coordination() const
{
    QList<CoordinationSummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto participants = m_workspace->listParticipants();
    if (!participants) {
        return summaries;
    }
    const core::Instant from(std::chrono::seconds(0));
    const core::Instant to = nowInstant() + std::chrono::hours(24 * 365 * 10);
    const auto availability = m_workspace->listAvailability(from, to);
    for (const auto &participant : participants.value()) {
        int windows = 0;
        if (availability) {
            for (const auto &record : availability.value()) {
                if (record.participantId == participant.id) {
                    ++windows;
                }
            }
        }
        CoordinationSummary summary;
        summary.id = text(participant.id);
        summary.title = text(participant.name);
        summary.timeZone = text(participant.timeZone);
        summary.availabilityWindows = windows;
        summary.detail = windows == 1
            ? QObject::tr("1 availability window")
            : QObject::tr("%1 availability windows").arg(windows);
        summaries.push_back(summary);
    }
    return summaries;
}

QList<InsightSummary> ApplicationWorkspaceFacade::insights() const
{
    QList<InsightSummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto proposals = m_workspace->listCalibrationProposals();
    if (!proposals) {
        return summaries;
    }
    for (const auto &record : proposals.value()) {
        InsightSummary summary;
        summary.id = text(record.id);
        summary.title = text(record.calibrationModelId);
        summary.kind = QStringLiteral("calibration");
        summary.state = text(record.status);
        const double multiplier = proposalMultiplierFrom(record.payload);
        summary.detail = record.rationale.empty()
            ? QObject::tr("Suggested multiplier %1").arg(multiplier)
            : text(record.rationale);
        summaries.push_back(summary);
    }
    return summaries;
}

QList<AssessmentSummary> ApplicationWorkspaceFacade::assessments() const
{
    QList<AssessmentSummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto courses = m_workspace->listCourses();
    if (!courses) {
        return summaries;
    }
    for (const auto &course : courses.value()) {
        const auto listed = m_workspace->listAssessments(course.id);
        if (!listed) {
            continue;
        }
        for (const auto &record : listed.value()) {
            AssessmentSummary summary;
            summary.id = text(record.id);
            summary.courseId = text(record.courseId);
            summary.courseCode = text(course.code);
            summary.title = text(record.title);
            summary.kind = text(record.kind);
            summary.dueDate = dateOf(record.dueAt);
            summary.status = text(record.status);
            summary.hasRecordedScore = record.recordedScore.has_value();
            summary.recordedScore = record.recordedScore.value_or(0.0);
            summary.hasExpected = record.expectedPercentage.has_value();
            summary.expectedPercent = record.expectedPercentage.value_or(0.0);
            summary.hasTarget = record.targetPercentage.has_value();
            summary.targetPercent = record.targetPercentage.value_or(0.0);
            summary.hasCeiling = record.ceilingPercentage.has_value();
            summary.ceilingPercent = record.ceilingPercentage.value_or(0.0);
            summary.hasPreparedness = record.preparedness.has_value();
            summary.preparedness = record.preparedness.value_or(0.0);
            summary.preparationMinutes = static_cast<int>(record.preparationMinutes);
            summary.recoveryPolicyId = record.recoveryPolicyId ? text(*record.recoveryPolicyId) : QString();
            summaries.push_back(summary);
        }
    }
    return summaries;
}

QString ApplicationWorkspaceFacade::saveAssessmentInputs(const AssessmentSummary &assessment)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto listed = m_workspace->listAssessments(assessment.courseId.toStdString());
    if (!listed) {
        return errorText(listed.error());
    }
    const std::string wanted = assessment.id.toStdString();
    const auto found = std::find_if(listed.value().begin(), listed.value().end(),
                                    [&wanted](const persistence::AssessmentRecord &record) {
                                        return record.id == wanted;
                                    });
    if (found == listed.value().end()) {
        return QObject::tr("The assessment no longer exists.");
    }
    persistence::AssessmentRecord record = *found;
    record.expectedPercentage = assessment.hasExpected ? std::optional<double>(assessment.expectedPercent)
                                                       : std::nullopt;
    record.targetPercentage = assessment.hasTarget ? std::optional<double>(assessment.targetPercent)
                                                   : std::nullopt;
    record.ceilingPercentage = assessment.hasCeiling ? std::optional<double>(assessment.ceilingPercent)
                                                     : std::nullopt;
    record.preparedness = assessment.hasPreparedness ? std::optional<double>(assessment.preparedness)
                                                     : std::nullopt;
    record.preparationMinutes = assessment.preparationMinutes;
    record.recoveryPolicyId = assessment.recoveryPolicyId.isEmpty()
        ? std::nullopt
        : std::optional<std::string>(assessment.recoveryPolicyId.toStdString());
    const auto updated = m_workspace->updateAssessment(record);
    if (!updated) {
        return errorText(updated.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::createResponsibility(
    const QString &title,
    const QString &category,
    const QString &status,
    const QDate &dueDate,
    const QString &notes,
    int importance,
    int urgency,
    int estimatedMinutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    responsibilities::Responsibility responsibility;
    responsibility.title = title.trimmed().toStdString();
    if (responsibility.title.empty()) {
        return QObject::tr("A title is required.");
    }
    responsibility.categoryId = category.toStdString();
    responsibility.status = domainStatus(status);
    if (dueDate.isValid()) {
        responsibility.deadline = instantAtEndOfDay(dueDate);
        responsibility.deadlineType = responsibilities::DeadlineType::Hard;
    }
    responsibility.notes = notes.toStdString();

    const auto added = m_workspace->addResponsibility(std::move(responsibility));
    if (!added) {
        return errorText(added.error());
    }
    const std::string id = added.value().id.value();
    if (importance > 0) {
        const auto stored = m_workspace->setRecordedMetric(id, "importance", importance, "ordinal");
        if (!stored) {
            return errorText(stored.error());
        }
    }
    if (urgency > 0) {
        const auto stored = m_workspace->setRecordedMetric(id, "urgency", urgency, "ordinal");
        if (!stored) {
            return errorText(stored.error());
        }
    }
    if (estimatedMinutes > 0) {
        const auto stored = m_workspace->setRecordedMetric(id, "estimated_effort", estimatedMinutes, "minutes");
        if (!stored) {
            return errorText(stored.error());
        }
    }
    return {};
}

QString ApplicationWorkspaceFacade::updateResponsibility(
    const QString &id,
    const QString &status,
    const QString &category)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto listed = m_workspace->listResponsibilities(10000);
    if (!listed) {
        return errorText(listed.error());
    }
    const std::string wanted = id.toStdString();
    const auto found = std::find_if(
        listed.value().begin(),
        listed.value().end(),
        [&wanted](const responsibilities::Responsibility &responsibility) {
            return responsibility.id.value() == wanted;
        });
    if (found == listed.value().end()) {
        return QObject::tr("The responsibility no longer exists.");
    }
    responsibilities::Responsibility updated = *found;
    if (!status.isEmpty()) {
        updated.status = domainStatus(status);
    }
    if (!category.isEmpty()) {
        updated.categoryId = category.toStdString();
    }
    const responsibilities::Responsibility before = *found;
    return runCommand(
        "update responsibility",
        [this, updated] { return m_workspace->updateResponsibility(updated); },
        [this, before] { return m_workspace->updateResponsibility(before); });
}

namespace {

QString profileFieldKind(responsibilities::FieldValueType type)
{
    switch (type) {
    case responsibilities::FieldValueType::Text: return QStringLiteral("text");
    case responsibilities::FieldValueType::LongText: return QStringLiteral("longtext");
    case responsibilities::FieldValueType::Integer: return QStringLiteral("integer");
    case responsibilities::FieldValueType::Decimal: return QStringLiteral("decimal");
    case responsibilities::FieldValueType::Duration: return QStringLiteral("duration");
    case responsibilities::FieldValueType::Date: return QStringLiteral("date");
    case responsibilities::FieldValueType::DateTime: return QStringLiteral("datetime");
    case responsibilities::FieldValueType::Percentage: return QStringLiteral("percentage");
    case responsibilities::FieldValueType::PercentagePoints: return QStringLiteral("percentage-points");
    case responsibilities::FieldValueType::Boolean: return QStringLiteral("boolean");
    case responsibilities::FieldValueType::Enumeration: return QStringLiteral("enumeration");
    case responsibilities::FieldValueType::Ordinal: return QStringLiteral("ordinal");
    case responsibilities::FieldValueType::Reference: return QStringLiteral("reference");
    case responsibilities::FieldValueType::List: return QStringLiteral("list");
    }
    return QStringLiteral("text");
}

QString describeFieldValue(const responsibilities::FieldValue& value)
{
    if (const auto* text = std::get_if<std::string>(&value)) {
        return QString::fromStdString(*text);
    }
    if (const auto* integer = std::get_if<std::int64_t>(&value)) {
        return QString::number(*integer);
    }
    if (const auto* decimal = std::get_if<double>(&value)) {
        return QString::number(*decimal);
    }
    if (const auto* boolean = std::get_if<bool>(&value)) {
        return *boolean ? QStringLiteral("true") : QStringLiteral("false");
    }
    if (const auto* duration = std::get_if<core::Duration>(&value)) {
        return QString::number(duration->minutes());
    }
    if (const auto* date = std::get_if<core::LocalDate>(&value)) {
        return QString::fromStdString(date->toIsoString());
    }
    if (const auto* instant = std::get_if<core::Instant>(&value)) {
        return QDateTime::fromSecsSinceEpoch(instant->time_since_epoch().count()).toString(Qt::ISODate);
    }
    if (const auto* list = std::get_if<std::vector<std::string>>(&value)) {
        QStringList items;
        for (const auto& item : *list) {
            items << QString::fromStdString(item);
        }
        return items.join(QStringLiteral(", "));
    }
    return {};
}

responsibilities::FieldValue parseFieldValue(responsibilities::FieldValueType type, const QString& text)
{
    switch (type) {
    case responsibilities::FieldValueType::Integer:
        return static_cast<std::int64_t>(text.toLongLong());
    case responsibilities::FieldValueType::Decimal:
    case responsibilities::FieldValueType::Percentage:
    case responsibilities::FieldValueType::PercentagePoints:
        return text.toDouble();
    case responsibilities::FieldValueType::Duration:
        return core::Duration::fromMinutes(text.toDouble());
    case responsibilities::FieldValueType::Date: {
        const QDate date = QDate::fromString(text, Qt::ISODate);
        return core::LocalDate{date.year(), date.month(), date.day()};
    }
    case responsibilities::FieldValueType::DateTime: {
        const QDateTime dateTime = QDateTime::fromString(text, Qt::ISODate);
        return core::Instant(std::chrono::seconds(dateTime.toSecsSinceEpoch()));
    }
    case responsibilities::FieldValueType::Boolean:
        return text == QLatin1String("true") || text == QLatin1String("1");
    case responsibilities::FieldValueType::List: {
        std::vector<std::string> items;
        for (const QString& item : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            items.push_back(item.trimmed().toStdString());
        }
        return items;
    }
    default:
        return text.toStdString();
    }
}

QString profileRecordKey(const QString& responsibilityId, const QString& fieldId)
{
    return QStringLiteral("responsibility.field.%1.%2").arg(responsibilityId, fieldId);
}

QString profileVersionKey(const QString& responsibilityId)
{
    return QStringLiteral("responsibility.profile.version.%1").arg(responsibilityId);
}

// --- custom responsibility types -------------------------------------------
// A custom type is an ordinary composed profile stored in workspace
// preferences. Every revision is appended under its own version key, so a
// responsibility created against version N keeps being read with version N
// even after the type is edited.

constexpr const char* kCustomTypeIdsKey = "responsibility.types";

QString customTypeKey(const QString& id, const QString& suffix = QString())
{
    return QStringLiteral("responsibility.type.%1%2").arg(id, suffix);
}

QStringList customTypeIds(application::Workspace& workspace)
{
    const auto stored = workspace.preference(kCustomTypeIdsKey, "");
    if (!stored || stored.value().empty()) {
        return {};
    }
    return QString::fromStdString(stored.value()).split(QLatin1Char(','), Qt::SkipEmptyParts);
}

int latestCustomTypeVersion(application::Workspace& workspace, const QString& id)
{
    const auto stored = workspace.preference(customTypeKey(id, QStringLiteral(".latest")).toStdString(), "");
    if (!stored || stored.value().empty()) {
        return 0;
    }
    bool ok = false;
    const int version = QString::fromStdString(stored.value()).toInt(&ok);
    return ok ? version : 0;
}

responsibilities::FieldValueType fieldTypeFromKind(const QString& kind)
{
    using Type = responsibilities::FieldValueType;
    if (kind == QLatin1String("longtext")) return Type::LongText;
    if (kind == QLatin1String("integer")) return Type::Integer;
    if (kind == QLatin1String("decimal")) return Type::Decimal;
    if (kind == QLatin1String("duration")) return Type::Duration;
    if (kind == QLatin1String("date")) return Type::Date;
    if (kind == QLatin1String("datetime")) return Type::DateTime;
    if (kind == QLatin1String("percentage")) return Type::Percentage;
    if (kind == QLatin1String("percentage-points")) return Type::PercentagePoints;
    if (kind == QLatin1String("boolean")) return Type::Boolean;
    if (kind == QLatin1String("enumeration")) return Type::Enumeration;
    if (kind == QLatin1String("ordinal")) return Type::Ordinal;
    if (kind == QLatin1String("reference")) return Type::Reference;
    if (kind == QLatin1String("list")) return Type::List;
    return Type::Text;
}

QJsonObject encodeProfileJson(const responsibilities::ResponsibilityProfile& profile)
{
    QJsonObject object;
    object.insert(QStringLiteral("id"), QString::fromStdString(profile.id));
    object.insert(QStringLiteral("displayName"), QString::fromStdString(profile.displayName));
    object.insert(QStringLiteral("category"), QString::fromStdString(profile.category));
    if (profile.inheritsFrom) {
        object.insert(QStringLiteral("inheritsFrom"), QString::fromStdString(*profile.inheritsFrom));
    }
    object.insert(QStringLiteral("version"), profile.version);

    QJsonArray fields;
    for (const auto& field : profile.fields) {
        QJsonObject json;
        json.insert(QStringLiteral("id"), QString::fromStdString(field.id));
        json.insert(QStringLiteral("label"), QString::fromStdString(field.label));
        json.insert(QStringLiteral("type"), profileFieldKind(field.valueType));
        json.insert(QStringLiteral("required"), field.required);
        json.insert(QStringLiteral("advanced"), field.advanced);
        json.insert(QStringLiteral("section"), QString::fromStdString(field.section));
        json.insert(QStringLiteral("description"), QString::fromStdString(field.description));
        QJsonArray enumeration;
        for (const auto& value : field.enumerationValues) {
            enumeration.append(QString::fromStdString(value));
        }
        json.insert(QStringLiteral("enumeration"), enumeration);
        if (field.unit) {
            json.insert(QStringLiteral("unit"), QString::fromStdString(*field.unit));
        }
        fields.append(json);
    }
    object.insert(QStringLiteral("fields"), fields);

    QJsonArray bindings;
    for (const auto& binding : profile.modelBindings) {
        bindings.append(QString::fromStdString(binding));
    }
    object.insert(QStringLiteral("modelBindings"), bindings);

    QJsonObject defaults;
    for (const auto& [fieldId, value] : profile.defaults) {
        defaults.insert(QString::fromStdString(fieldId), describeFieldValue(value));
    }
    object.insert(QStringLiteral("defaults"), defaults);

    QJsonObject parameters;
    for (const auto& [key, value] : profile.modelParameters) {
        parameters.insert(QString::fromStdString(key), QString::fromStdString(value));
    }
    object.insert(QStringLiteral("modelParameters"), parameters);

    QJsonObject progress;
    progress.insert(QStringLiteral("threshold"), profile.progress.completionThreshold);
    progress.insert(QStringLiteral("bonus"), profile.progress.thresholdBonus);
    object.insert(QStringLiteral("progress"), progress);

    QJsonObject scheduling;
    scheduling.insert(QStringLiteral("behavior"), static_cast<int>(profile.scheduling.defaultBehavior));
    scheduling.insert(QStringLiteral("allowFragmentation"), profile.scheduling.allowFragmentation);
    scheduling.insert(QStringLiteral("minimumChunkMinutes"), profile.scheduling.minimumChunk.minutes());
    scheduling.insert(QStringLiteral("maxSessionsPerDay"), profile.scheduling.maxSessionsPerDay);
    object.insert(QStringLiteral("scheduling"), scheduling);

    QJsonObject reminders;
    QJsonArray leadTimes;
    for (const auto& lead : profile.reminders.leadTimes) {
        leadTimes.append(lead.minutes());
    }
    reminders.insert(QStringLiteral("leadMinutes"), leadTimes);
    reminders.insert(QStringLiteral("repeatUntilDone"), profile.reminders.repeatUntilDone);
    object.insert(QStringLiteral("reminders"), reminders);

    QJsonArray metrics;
    for (const auto& metric : profile.decisionMetrics) {
        metrics.append(QString::fromStdString(metric));
    }
    object.insert(QStringLiteral("decisionMetrics"), metrics);
    return object;
}

QString encodeProfileText(const responsibilities::ResponsibilityProfile& profile)
{
    return QString::fromUtf8(QJsonDocument(encodeProfileJson(profile)).toJson(QJsonDocument::Compact));
}

std::optional<responsibilities::ResponsibilityProfile> decodeProfileText(const QString& text)
{
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8());
    if (!document.isObject()) {
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    responsibilities::ResponsibilityProfile profile;
    profile.id = object.value(QStringLiteral("id")).toString().toStdString();
    if (profile.id.empty()) {
        return std::nullopt;
    }
    profile.displayName = object.value(QStringLiteral("displayName")).toString().toStdString();
    profile.category = object.value(QStringLiteral("category")).toString().toStdString();
    if (object.contains(QStringLiteral("inheritsFrom"))) {
        profile.inheritsFrom = object.value(QStringLiteral("inheritsFrom")).toString().toStdString();
    }
    profile.version = object.value(QStringLiteral("version")).toInt(1);

    const QJsonObject defaults = object.value(QStringLiteral("defaults")).toObject();
    for (const auto& value : object.value(QStringLiteral("fields")).toArray()) {
        const QJsonObject json = value.toObject();
        responsibilities::FieldDefinition field;
        field.id = json.value(QStringLiteral("id")).toString().toStdString();
        if (field.id.empty()) {
            continue;
        }
        field.label = json.value(QStringLiteral("label")).toString().toStdString();
        field.valueType = fieldTypeFromKind(json.value(QStringLiteral("type")).toString());
        field.required = json.value(QStringLiteral("required")).toBool();
        field.advanced = json.value(QStringLiteral("advanced")).toBool();
        field.section = json.value(QStringLiteral("section")).toString().toStdString();
        field.description = json.value(QStringLiteral("description")).toString().toStdString();
        for (const auto& enumerated : json.value(QStringLiteral("enumeration")).toArray()) {
            field.enumerationValues.push_back(enumerated.toString().toStdString());
        }
        if (json.contains(QStringLiteral("unit"))) {
            field.unit = json.value(QStringLiteral("unit")).toString().toStdString();
        }
        const QJsonValue storedDefault = defaults.value(QString::fromStdString(field.id));
        if (!storedDefault.isUndefined()) {
            profile.defaults[field.id] = parseFieldValue(field.valueType, storedDefault.toString());
        }
        profile.fields.push_back(std::move(field));
    }
    for (const auto& binding : object.value(QStringLiteral("modelBindings")).toArray()) {
        profile.modelBindings.push_back(binding.toString().toStdString());
    }
    const QJsonObject parameters = object.value(QStringLiteral("modelParameters")).toObject();
    for (auto it = parameters.constBegin(); it != parameters.constEnd(); ++it) {
        profile.modelParameters[it.key().toStdString()] = it.value().toString().toStdString();
    }
    const QJsonObject progress = object.value(QStringLiteral("progress")).toObject();
    profile.progress.completionThreshold = progress.value(QStringLiteral("threshold")).toDouble(1.0);
    profile.progress.thresholdBonus = progress.value(QStringLiteral("bonus")).toDouble(0.0);
    const QJsonObject scheduling = object.value(QStringLiteral("scheduling")).toObject();
    profile.scheduling.defaultBehavior =
        static_cast<responsibilities::SchedulingBehavior>(scheduling.value(QStringLiteral("behavior")).toInt());
    profile.scheduling.allowFragmentation =
        scheduling.value(QStringLiteral("allowFragmentation")).toBool(true);
    profile.scheduling.minimumChunk =
        core::Duration::fromMinutes(scheduling.value(QStringLiteral("minimumChunkMinutes")).toDouble());
    profile.scheduling.maxSessionsPerDay = scheduling.value(QStringLiteral("maxSessionsPerDay")).toInt();
    const QJsonObject reminders = object.value(QStringLiteral("reminders")).toObject();
    for (const auto& lead : reminders.value(QStringLiteral("leadMinutes")).toArray()) {
        profile.reminders.leadTimes.push_back(core::Duration::fromMinutes(lead.toDouble()));
    }
    profile.reminders.repeatUntilDone = reminders.value(QStringLiteral("repeatUntilDone")).toBool(true);
    for (const auto& metric : object.value(QStringLiteral("decisionMetrics")).toArray()) {
        profile.decisionMetrics.push_back(metric.toString().toStdString());
    }
    return profile;
}

std::optional<responsibilities::ResponsibilityProfile> loadCustomProfile(
    application::Workspace& workspace, const std::string& id, int version = 0)
{
    const QString base = customTypeKey(QString::fromStdString(id));
    int wanted = version;
    if (wanted <= 0) {
        wanted = latestCustomTypeVersion(workspace, QString::fromStdString(id));
    }
    if (wanted <= 0) {
        return std::nullopt;
    }
    const auto stored =
        workspace.preference((base + QStringLiteral(".v%1").arg(wanted)).toStdString(), "");
    if (!stored || stored.value().empty()) {
        return std::nullopt;
    }
    return decodeProfileText(QString::fromStdString(stored.value()));
}

ProfileFieldView fieldViewOf(const responsibilities::FieldDefinition& field,
                             const responsibilities::ResponsibilityProfile& profile)
{
    ProfileFieldView fieldView;
    fieldView.id = QString::fromStdString(field.id);
    fieldView.label = QString::fromStdString(field.label);
    fieldView.section = field.section.empty() ? QObject::tr("Fields") : QString::fromStdString(field.section);
    fieldView.description = QString::fromStdString(field.description);
    fieldView.kind = profileFieldKind(field.valueType);
    fieldView.required = field.required;
    fieldView.advanced = field.advanced;
    fieldView.unit = field.unit ? QString::fromStdString(*field.unit) : QString();
    for (const auto& value : field.enumerationValues) {
        fieldView.enumerationValues << QString::fromStdString(value);
    }
    if (const auto stored = profile.defaults.find(field.id); stored != profile.defaults.end()) {
        fieldView.defaultValue = describeFieldValue(stored->second);
    }
    return fieldView;
}

} // namespace

QList<QPair<QString, QString>> ApplicationWorkspaceFacade::responsibilityProfiles() const
{
    QList<QPair<QString, QString>> profiles;
    for (const auto& profile : responsibilities::TypeRegistry::builtIn().all()) {
        profiles.append({QString::fromStdString(profile.id), QString::fromStdString(profile.displayName)});
    }
    if (m_workspace) {
        for (const QString& id : customTypeIds(*m_workspace)) {
            const auto profile = loadCustomProfile(*m_workspace, id.toStdString());
            if (profile) {
                profiles.append({id, QString::fromStdString(profile->displayName)});
            }
        }
    }
    return profiles;
}

ProfileEditorView ApplicationWorkspaceFacade::responsibilityProfileEditor(const QString &profileId) const
{
    ProfileEditorView view;
    const responsibilities::ResponsibilityProfile* profile =
        responsibilities::TypeRegistry::builtIn().find(profileId.toStdString());
    std::optional<responsibilities::ResponsibilityProfile> custom;
    if (profile == nullptr && m_workspace) {
        custom = loadCustomProfile(*m_workspace, profileId.toStdString());
        if (custom) {
            profile = &*custom;
        }
    }
    if (profile == nullptr) {
        return view;
    }
    view.profileId = QString::fromStdString(profile->id);
    view.displayName = QString::fromStdString(profile->displayName);
    view.category = QString::fromStdString(profile->category);
    for (const auto& field : profile->fields) {
        ProfileFieldView fieldView;
        fieldView.id = QString::fromStdString(field.id);
        fieldView.label = QString::fromStdString(field.label);
        fieldView.section = field.section.empty() ? QObject::tr("Fields") : QString::fromStdString(field.section);
        fieldView.description = QString::fromStdString(field.description);
        fieldView.kind = profileFieldKind(field.valueType);
        fieldView.required = field.required;
        fieldView.advanced = field.advanced;
        fieldView.unit = field.unit ? QString::fromStdString(*field.unit) : QString();
        for (const auto& value : field.enumerationValues) {
            fieldView.enumerationValues << QString::fromStdString(value);
        }
        if (const auto stored = profile->defaults.find(field.id); stored != profile->defaults.end()) {
            fieldView.defaultValue = describeFieldValue(stored->second);
        }
        if (!view.sections.contains(fieldView.section)) {
            view.sections << fieldView.section;
        }
        view.fields.push_back(fieldView);
    }
    return view;
}

CreateResponsibilityResult ApplicationWorkspaceFacade::createResponsibilityFromProfile(
    const QString &profileId, const QMap<QString, QString> &values)
{
    CreateResponsibilityResult result;
    if (!m_workspace) {
        result.error = QObject::tr("No workspace is open.");
        return result;
    }
    const responsibilities::ResponsibilityProfile* profile =
        responsibilities::TypeRegistry::builtIn().find(profileId.toStdString());
    std::optional<responsibilities::ResponsibilityProfile> custom;
    if (profile == nullptr) {
        custom = loadCustomProfile(*m_workspace, profileId.toStdString());
        if (custom) {
            profile = &*custom;
        }
    }
    if (profile == nullptr) {
        result.error = QObject::tr("Unknown responsibility profile.");
        return result;
    }

    responsibilities::FieldRecord record;
    record.profileId = profile->id;
    record.profileVersion = profile->version;
    for (const auto& field : profile->fields) {
        const QString raw = values.value(QString::fromStdString(field.id));
        if (raw.isEmpty()) {
            continue;
        }
        record.values[field.id] = parseFieldValue(field.valueType, raw);
    }
    const responsibilities::RecordValidationReport report =
        responsibilities::validateRecord(record, *profile);
    for (const auto& issue : report.issues) {
        if (responsibilities::isBlocking(issue.kind)) {
            result.error = QStringLiteral("%1: %2")
                               .arg(QString::fromStdString(issue.fieldId),
                                    QString::fromStdString(issue.message));
            return result;
        }
    }

    responsibilities::Responsibility responsibility;
    responsibility.title = values.value(QStringLiteral("title"), QString::fromStdString(profile->displayName))
                               .toStdString();
    responsibility.typeId = profile->id;
    responsibility.categoryId = profile->category;
    responsibility.status = domainStatus(values.value(QStringLiteral("status"), QStringLiteral("Not started")));
    const QString dueText = values.value(QStringLiteral("dueDate"));
    if (!dueText.isEmpty()) {
        const QDate due = QDate::fromString(dueText, Qt::ISODate);
        if (due.isValid()) {
            responsibility.deadline =
                core::Instant(std::chrono::seconds(QDateTime(due, QTime(23, 59)).toSecsSinceEpoch()));
            responsibility.deadlineType = responsibilities::DeadlineType::Flexible;
        }
    }
    responsibility.notes = values.value(QStringLiteral("notes")).toStdString();

    const auto added = m_workspace->addResponsibility(responsibility);
    if (!added) {
        result.error = errorText(added.error());
        return result;
    }
    result.id = QString::fromStdString(added.value().id.value());
    if (const auto stored = m_workspace->setPreference("responsibility.profile." + result.id.toStdString(),
                                                      profile->id); !stored) {
        result.error = errorText(stored.error());
    }
    // The record keeps the version it was created against, so editing the type
    // can never reinterpret it.
    if (const auto stored = m_workspace->setPreference(profileVersionKey(result.id).toStdString(),
                                                      std::to_string(profile->version)); !stored) {
        result.error = errorText(stored.error());
    }
    for (auto iterator = record.values.begin(); iterator != record.values.end(); ++iterator) {
        const auto stored = m_workspace->setPreference(
            profileRecordKey(result.id, QString::fromStdString(iterator->first)).toStdString(),
            describeFieldValue(iterator->second).toStdString());
        if (!stored && result.error.isEmpty()) {
            result.error = errorText(stored.error());
        }
    }
    return result;
}

QMap<QString, QString> ApplicationWorkspaceFacade::responsibilityProfileValues(
    const QString &responsibilityId) const
{
    QMap<QString, QString> values;
    if (!m_workspace) {
        return values;
    }
    const auto storedProfile = m_workspace->preference("responsibility.profile." + responsibilityId.toStdString(), "");
    if (!storedProfile || storedProfile.value().empty()) {
        return values;
    }
    const responsibilities::ResponsibilityProfile* profile =
        responsibilities::TypeRegistry::builtIn().find(storedProfile.value());
    std::optional<responsibilities::ResponsibilityProfile> custom;
    if (profile == nullptr) {
        int version = 0;
        const auto storedVersion = m_workspace->preference(profileVersionKey(responsibilityId).toStdString(), "");
        if (storedVersion && !storedVersion.value().empty()) {
            version = QString::fromStdString(storedVersion.value()).toInt();
        }
        custom = loadCustomProfile(*m_workspace, storedProfile.value(), version);
        if (custom) {
            profile = &*custom;
        }
    }
    if (profile == nullptr) {
        return values;
    }
    for (const auto& field : profile->fields) {
        const QString fieldId = QString::fromStdString(field.id);
        const auto stored = m_workspace->preference(
            profileRecordKey(responsibilityId, fieldId).toStdString(), "");
        if (stored && !stored.value().empty()) {
            values.insert(fieldId, QString::fromStdString(stored.value()));
        }
    }
    return values;
}

QList<ResponsibilityTypeView> ApplicationWorkspaceFacade::responsibilityTypes() const
{
    QList<ResponsibilityTypeView> views;
    for (const auto& profile : responsibilities::TypeRegistry::builtIn().all()) {
        views.push_back(ResponsibilityTypeView{
            QString::fromStdString(profile.id), QString::fromStdString(profile.displayName),
            QString::fromStdString(profile.category), QString::fromStdString(profile.id), profile.version,
            static_cast<int>(profile.fields.size()), false});
    }
    if (m_workspace) {
        for (const QString& id : customTypeIds(*m_workspace)) {
            const auto profile = loadCustomProfile(*m_workspace, id.toStdString());
            if (!profile) {
                continue;
            }
            views.push_back(ResponsibilityTypeView{
                id, QString::fromStdString(profile->displayName), QString::fromStdString(profile->category),
                profile->inheritsFrom ? QString::fromStdString(*profile->inheritsFrom) : QString(),
                profile->version, static_cast<int>(profile->fields.size()), true});
        }
    }
    return views;
}

ResponsibilityTypeDraft ApplicationWorkspaceFacade::responsibilityTypeDraft(const QString &profileId) const
{
    ResponsibilityTypeDraft draft;
    std::optional<responsibilities::ResponsibilityProfile> custom;
    const responsibilities::ResponsibilityProfile* profile =
        responsibilities::TypeRegistry::builtIn().find(profileId.toStdString());
    if (profile == nullptr && m_workspace) {
        custom = loadCustomProfile(*m_workspace, profileId.toStdString());
        if (custom) {
            profile = &*custom;
            draft.id = profileId;
        }
    }
    if (profile == nullptr) {
        return draft;
    }
    draft.baseProfileId = profile->inheritsFrom ? QString::fromStdString(*profile->inheritsFrom)
                                                : QString::fromStdString(profile->id);
    draft.displayName = QString::fromStdString(profile->displayName);
    draft.category = QString::fromStdString(profile->category);
    for (const auto& field : profile->fields) {
        draft.fields.push_back(fieldViewOf(field, *profile));
    }
    for (const auto& [fieldId, value] : profile->defaults) {
        draft.defaults.insert(QString::fromStdString(fieldId), describeFieldValue(value));
    }
    for (const auto& [key, value] : profile->modelParameters) {
        draft.modelParameters.insert(QString::fromStdString(key), QString::fromStdString(value));
    }
    draft.completionThreshold = profile->progress.completionThreshold;
    draft.thresholdBonus = profile->progress.thresholdBonus;
    draft.minimumChunkMinutes = static_cast<int>(profile->scheduling.minimumChunk.minutes());
    draft.maxSessionsPerDay = profile->scheduling.maxSessionsPerDay;
    for (const auto& lead : profile->reminders.leadTimes) {
        draft.reminderLeadMinutes << QString::number(static_cast<qint64>(lead.minutes()));
    }
    for (const auto& metric : profile->decisionMetrics) {
        draft.decisionMetrics << QString::fromStdString(metric);
    }
    return draft;
}

QString ApplicationWorkspaceFacade::saveResponsibilityType(const ResponsibilityTypeDraft &draft,
                                                           QString *savedId, int *newVersion)
{
    if (savedId != nullptr) {
        savedId->clear();
    }
    if (newVersion != nullptr) {
        *newVersion = 0;
    }
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    const QString displayName = draft.displayName.trimmed();
    if (displayName.isEmpty()) {
        return QObject::tr("A responsibility type needs a display name.");
    }
    QSet<QString> fieldIds;
    for (const ProfileFieldView &field : draft.fields) {
        if (field.id.trimmed().isEmpty()) {
            return QObject::tr("Every field needs an id.");
        }
        if (fieldIds.contains(field.id)) {
            return QObject::tr("Field ids must be unique: %1").arg(field.id);
        }
        fieldIds.insert(field.id);
    }

    std::optional<responsibilities::ResponsibilityProfile> existing;
    if (!draft.id.isEmpty()) {
        existing = loadCustomProfile(*m_workspace, draft.id.toStdString());
        if (!existing) {
            return QObject::tr("The responsibility type no longer exists.");
        }
    }
    QString baseId = draft.baseProfileId;
    if (baseId.isEmpty() && existing && existing->inheritsFrom) {
        baseId = QString::fromStdString(*existing->inheritsFrom);
    }
    const responsibilities::ResponsibilityProfile *preset =
        responsibilities::TypeRegistry::builtIn().find(baseId.toStdString());

    responsibilities::ResponsibilityProfile profile;
    if (existing) {
        profile = *existing;
    } else if (preset != nullptr) {
        profile = *preset;
        profile.id.clear();
        profile.version = 0;
    } else {
        return QObject::tr("Choose a built-in preset to start from.");
    }
    // The draft already carries the complete effective field list, including
    // the inherited ones, so the base's fields are never appended twice.
    profile.fields.clear();
    profile.displayName = displayName.toStdString();
    profile.category = draft.category.trimmed().toStdString();
    if (preset != nullptr) {
        profile.inheritsFrom = preset->id;
    }
    for (const ProfileFieldView &field : draft.fields) {
        responsibilities::FieldDefinition definition;
        definition.id = field.id.toStdString();
        definition.label = field.label.toStdString();
        definition.valueType = fieldTypeFromKind(field.kind);
        definition.required = field.required;
        definition.advanced = field.advanced;
        definition.section = field.section.toStdString();
        definition.description = field.description.toStdString();
        for (const QString &value : field.enumerationValues) {
            definition.enumerationValues.push_back(value.toStdString());
        }
        if (!field.unit.isEmpty()) {
            definition.unit = field.unit.toStdString();
        }
        profile.fields.push_back(std::move(definition));
    }
    profile.defaults.clear();
    for (auto it = draft.defaults.constBegin(); it != draft.defaults.constEnd(); ++it) {
        if (it.value().isEmpty()) {
            continue;
        }
        const auto field = std::find_if(profile.fields.begin(), profile.fields.end(),
                                        [&it](const responsibilities::FieldDefinition &candidate) {
                                            return QString::fromStdString(candidate.id) == it.key();
                                        });
        if (field == profile.fields.end()) {
            continue;
        }
        profile.defaults[field->id] = parseFieldValue(field->valueType, it.value());
    }
    profile.modelParameters.clear();
    for (auto it = draft.modelParameters.constBegin(); it != draft.modelParameters.constEnd(); ++it) {
        if (!it.value().trimmed().isEmpty()) {
            profile.modelParameters[it.key().toStdString()] = it.value().toStdString();
        }
    }
    profile.progress.completionThreshold = std::clamp(draft.completionThreshold, 0.0, 1.0);
    profile.progress.thresholdBonus = draft.thresholdBonus;
    profile.scheduling.minimumChunk = core::Duration::fromMinutes(std::max(0, draft.minimumChunkMinutes));
    profile.scheduling.maxSessionsPerDay = std::max(0, draft.maxSessionsPerDay);
    profile.reminders.leadTimes.clear();
    for (const QString &lead : draft.reminderLeadMinutes) {
        bool ok = false;
        const int minutes = lead.trimmed().toInt(&ok);
        if (ok && minutes > 0) {
            profile.reminders.leadTimes.push_back(core::Duration::fromMinutes(minutes));
        }
    }
    if (!draft.decisionMetrics.isEmpty()) {
        profile.decisionMetrics.clear();
        for (const QString &metric : draft.decisionMetrics) {
            if (!metric.trimmed().isEmpty()) {
                profile.decisionMetrics.push_back(metric.trimmed().toStdString());
            }
        }
    }

    QString id = draft.id;
    if (id.isEmpty()) {
        QString slug;
        for (const QChar character : displayName.toLower()) {
            if (character.isLetterOrNumber()) {
                slug += character;
            } else if (!slug.isEmpty() && !slug.endsWith(QLatin1Char('-'))) {
                slug += QLatin1Char('-');
            }
        }
        while (slug.endsWith(QLatin1Char('-'))) {
            slug.chop(1);
        }
        if (slug.isEmpty()) {
            slug = QStringLiteral("type");
        }
        const QString base = QStringLiteral("custom.") + slug;
        id = base;
        int suffix = 1;
        while (loadCustomProfile(*m_workspace, id.toStdString()).has_value()) {
            id = base + QStringLiteral("-%1").arg(suffix++);
        }
    }
    profile.id = id.toStdString();
    const int version = latestCustomTypeVersion(*m_workspace, id) + 1;
    profile.version = version;

    const QString base = customTypeKey(id);
    auto stored = m_workspace->setPreference((base + QStringLiteral(".latest")).toStdString(),
                                            std::to_string(version));
    if (!stored) {
        return errorText(stored.error());
    }
    stored = m_workspace->setPreference((base + QStringLiteral(".v%1").arg(version)).toStdString(),
                                       encodeProfileText(profile).toStdString());
    if (!stored) {
        return errorText(stored.error());
    }
    QStringList ids = customTypeIds(*m_workspace);
    if (!ids.contains(id)) {
        ids << id;
        stored = m_workspace->setPreference(kCustomTypeIdsKey, ids.join(QLatin1Char(',')).toStdString());
        if (!stored) {
            return errorText(stored.error());
        }
    }
    if (savedId != nullptr) {
        *savedId = id;
    }
    if (newVersion != nullptr) {
        *newVersion = version;
    }
    return {};
}

QList<ScenarioChangeView> ApplicationWorkspaceFacade::scenarioChanges(const QString &scenarioId) const
{
    QList<ScenarioChangeView> changes;
    if (!m_workspace) {
        return changes;
    }
    const auto listed = m_workspace->listScenarioChanges(scenarioId.toStdString());
    if (!listed) {
        return changes;
    }
    for (const auto &record : listed.value()) {
        ScenarioChangeView view;
        view.entityKind = text(record.entityKind);
        view.entityId = text(record.entityId);
        view.field = text(record.fieldName);
        view.oldValue = record.oldValue ? text(*record.oldValue) : QString();
        view.newValue = record.newValue ? text(*record.newValue) : QString();
        changes.push_back(view);
    }
    return changes;
}

QString ApplicationWorkspaceFacade::createScenario(const QString &name)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (name.trimmed().isEmpty()) {
        return QObject::tr("A scenario needs a name.");
    }
    const auto created = m_workspace->createScenario(name.trimmed().toStdString());
    if (!created) {
        return errorText(created.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::duplicateScenario(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto copy = m_workspace->duplicateScenario(id.toStdString());
    if (!copy) {
        return errorText(copy.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::renameScenario(const QString &id, const QString &name)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (name.trimmed().isEmpty()) {
        return QObject::tr("A scenario needs a name.");
    }
    const auto renamed = m_workspace->renameScenario(id.toStdString(), name.trimmed().toStdString());
    if (!renamed) {
        return errorText(renamed.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::discardScenario(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto discarded = m_workspace->discardScenario(id.toStdString());
    if (!discarded) {
        return errorText(discarded.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::validateScenarioApply(const QString &id, QList<ScenarioChangeView> *changes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto plan = m_workspace->validateScenarioApply(id.toStdString());
    if (!plan) {
        return errorText(plan.error());
    }
    if (changes != nullptr) {
        changes->clear();
        for (const auto &record : plan.value().changes) {
            ScenarioChangeView view;
            view.entityKind = text(record.entityKind);
            view.entityId = text(record.entityId);
            view.field = text(record.fieldName);
            view.oldValue = record.oldValue ? text(*record.oldValue) : QString();
            view.newValue = record.newValue ? text(*record.newValue) : QString();
            changes->push_back(view);
        }
    }
    return {};
}

QString ApplicationWorkspaceFacade::applyScenario(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    // The apply is recorded on the command stack, so a consequential scenario
    // can be undone like any other workspace change.
    return runCommand(
        "apply scenario",
        [this, id] { return m_workspace->applyScenario(id.toStdString()); },
        [this, id] { return m_workspace->revertScenarioApply(id.toStdString()); });
}

QString ApplicationWorkspaceFacade::addParticipant(const QString &name, const QString &timeZone)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (name.trimmed().isEmpty()) {
        return QObject::tr("A participant needs a name.");
    }
    const auto added = m_workspace->addParticipant(
        name.trimmed().toStdString(), timeZone.trimmed().toStdString());
    if (!added) {
        return errorText(added.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::importAvailabilityFromText(const QString &participantId, const QString &textValue)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (textValue.trimmed().isEmpty()) {
        return QObject::tr("Paste some availability text first.");
    }
    const auto participants = m_workspace->listParticipants();
    if (!participants) {
        return errorText(participants.error());
    }
    const std::string wanted = participantId.toStdString();
    const auto found = std::find_if(
        participants.value().begin(),
        participants.value().end(),
        [&wanted](const persistence::ParticipantRecord &participant) { return participant.id == wanted; });
    if (found == participants.value().end()) {
        return QObject::tr("The participant no longer exists.");
    }

    const QDate today = QDate::currentDate();
    const QDate monday = today.addDays(1 - today.dayOfWeek());
    const QtTimeZoneConverter converter;
    const auto parsed = coordination::parsePastedAvailability(
        textValue.toStdString(), localDateOf(monday));
    const auto entries = coordination::toAvailabilityEntries(
        parsed.intervals, converter, found->timeZone);
    if (entries.empty()) {
        return QObject::tr("No availability could be read from that text.");
    }
    for (const auto &entry : entries) {
        persistence::ParticipantAvailabilityRecord record;
        record.participantId = found->id;
        record.startsAt = entry.interval.begin();
        record.endsAt = entry.interval.end();
        record.status = coordination::toString(entry.state);
        record.source = "pasted-message";
        record.privacy = "private";
        const auto stored = m_workspace->addAvailability(record);
        if (!stored) {
            return errorText(stored.error());
        }
    }
    return {};
}

namespace {

std::optional<persistence::ParticipantRecord> participantById(application::Workspace &workspace,
                                                              const QString &participantId)
{
    const auto participants = workspace.listParticipants();
    if (!participants) {
        return std::nullopt;
    }
    const std::string wanted = participantId.toStdString();
    const auto found = std::find_if(participants.value().begin(), participants.value().end(),
                                    [&wanted](const persistence::ParticipantRecord &participant) {
                                        return participant.id == wanted;
                                    });
    if (found == participants.value().end()) {
        return std::nullopt;
    }
    return *found;
}

core::Instant instantOfSeconds(const QDateTime &value)
{
    return core::Instant(std::chrono::seconds(value.toSecsSinceEpoch()));
}

QString writePackageFile(const QString &path, const std::string &contents)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return QObject::tr("Cannot write %1.").arg(path);
    }
    file.write(QByteArray::fromStdString(contents));
    if (file.error() != QFileDevice::NoError) {
        return QObject::tr("Writing %1 failed: %2").arg(path, file.errorString());
    }
    return {};
}

} // namespace

QString ApplicationWorkspaceFacade::exportAvailabilityRequest(const QString &participantId, const QDate &begin,
                                                              const QDate &end, const QString &path)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (path.isEmpty()) {
        return QObject::tr("Choose a file first.");
    }
    if (!begin.isValid() || !end.isValid() || end < begin) {
        return QObject::tr("Choose a valid date range.");
    }
    const auto participant = participantById(*m_workspace, participantId);
    if (!participant) {
        return QObject::tr("The participant no longer exists.");
    }

    coordination::AvailabilityPackage package;
    package.kind = coordination::AvailabilityPackageKind::Request;
    package.packageId = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    package.requestId = package.packageId;
    package.timeZoneId = participant->timeZone.empty() ? "UTC" : participant->timeZone;
    package.participant = coordination::participantId(participant->id);
    package.participantDisplayName = participant->name;
    package.rangeBegin = localDateOf(begin);
    package.rangeEnd = localDateOf(end);
    package.generatedAt = instantOfSeconds(QDateTime::currentDateTime());
    package.source = coordination::AvailabilitySource::ManualEntry;
    package.privacy = coordination::PrivacyRestriction::SharedWithGroup;
    package.shareable = true;

    // Suggested windows are the participant's already stored availability in
    // the same range, never invented slots.
    const auto stored = m_workspace->listAvailability(
        instantOfSeconds(QDateTime(begin, QTime(0, 0))),
        instantOfSeconds(QDateTime(end.addDays(1), QTime(0, 0))));
    if (stored) {
        for (const auto &record : stored.value()) {
            if (record.participantId != participant->id) {
                continue;
            }
            coordination::AvailabilityEntry entry;
            entry.interval = core::Interval(record.startsAt, record.endsAt);
            entry.state = coordination::parseAvailabilityState(record.status)
                              .value_or(coordination::AvailabilityState::Unknown);
            entry.note = record.recurrenceDescriptor;
            package.entries.push_back(entry);
        }
    }

    return writePackageFile(path, coordination::serializeAvailabilityPackage(package));
}

QString ApplicationWorkspaceFacade::exportAvailabilityForm(const QString &participantId, const QDate &begin,
                                                           const QDate &end, const QString &path)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (path.isEmpty()) {
        return QObject::tr("Choose a file first.");
    }
    if (!begin.isValid() || !end.isValid() || end < begin) {
        return QObject::tr("Choose a valid date range.");
    }
    const auto participant = participantById(*m_workspace, participantId);
    if (!participant) {
        return QObject::tr("The participant no longer exists.");
    }

    coordination::OfflineFormOptions options;
    options.title = QObject::tr("Availability request").toStdString();
    options.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    options.participantId = participant->id;
    options.participantDisplayName = participant->name;
    options.rangeBegin = localDateOf(begin);
    options.rangeEnd = localDateOf(end);
    options.timeZoneId = participant->timeZone.empty() ? "UTC" : participant->timeZone;
    options.privacy = coordination::PrivacyRestriction::SharedWithGroup;
    options.shareable = true;
    options.instructions = {QObject::tr("Mark the windows when you are available.").toStdString(),
                            QObject::tr("Save the generated response and return the file.").toStdString()};
    options.maxDays = std::max(1, static_cast<int>(begin.daysTo(end)) + 1);

    return writePackageFile(path, coordination::generateOfflineAvailabilityForm(options));
}

QString ApplicationWorkspaceFacade::importAvailabilityPackage(const QString &participantId, const QString &path)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (path.isEmpty()) {
        return QObject::tr("Choose a file first.");
    }
    const auto participant = participantById(*m_workspace, participantId);
    if (!participant) {
        return QObject::tr("The participant no longer exists.");
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QObject::tr("Cannot read %1.").arg(path);
    }
    const QByteArray contents = file.readAll();
    const auto parsed = coordination::parseAvailabilityPackage(contents.toStdString());
    if (!parsed) {
        return QObject::tr("This file is not a valid availability package.");
    }
    const coordination::AvailabilityPackage &package = parsed.value();
    if (package.kind != coordination::AvailabilityPackageKind::Response) {
        return QObject::tr("This is an availability request, not a response.");
    }
    if (!package.participant.value().empty() && package.participant.value() != participant->id) {
        return QObject::tr("The response belongs to a different participant.");
    }
    if (package.entries.empty()) {
        return QObject::tr("The response contains no availability windows.");
    }
    const std::string source = package.source == coordination::AvailabilitySource::OfflineForm
        ? "offline-form"
        : "availability-package";
    for (const auto &entry : package.entries) {
        persistence::ParticipantAvailabilityRecord record;
        record.participantId = participant->id;
        record.startsAt = entry.interval.begin();
        record.endsAt = entry.interval.end();
        record.status = coordination::toString(entry.state);
        record.source = source;
        record.privacy = coordination::toString(package.privacy);
        record.shareable = package.shareable;
        if (package.confirmed) {
            record.confirmedAt = instantOfSeconds(QDateTime::currentDateTime());
        }
        record.recurrenceDescriptor = entry.note;
        const auto stored = m_workspace->addAvailability(record);
        if (!stored) {
            return errorText(stored.error());
        }
    }
    return {};
}

MeetingPlanView ApplicationWorkspaceFacade::planMeeting(
    const QStringList &participantIds, int durationMinutes, const QDate &from, const QDate &to,
    int minimumQuorum, const QString &mode) const
{
    MeetingPlanView view;
    if (!m_workspace) {
        view.explanation = QObject::tr("No workspace is open.");
        return view;
    }
    if (participantIds.isEmpty()) {
        view.explanation = QObject::tr("Choose at least one participant.");
        return view;
    }
    if (durationMinutes <= 0 || !from.isValid() || !to.isValid() || from > to) {
        view.explanation = QObject::tr("Choose a duration and a valid date range.");
        return view;
    }
    if (minimumQuorum < 0 || minimumQuorum > participantIds.size()) {
        view.explanation = QObject::tr("The quorum cannot exceed the number of participants.");
        return view;
    }

    const core::Instant begin = instantAtStartOfDay(from);
    const core::Instant end = instantAtStartOfDay(to.addDays(1));
    auto participants = m_workspace->listParticipants();
    if (!participants) {
        view.explanation = errorText(participants.error());
        return view;
    }
    auto availability = m_workspace->listAvailability(begin, end);
    if (!availability) {
        view.explanation = errorText(availability.error());
        return view;
    }

    coordination::CoordinationWorld world;
    world.now = nowInstant();
    std::map<std::string, std::string> names;
    std::map<std::string, std::string> timeZones;
    for (const auto &record : participants.value()) {
        coordination::Participant participant;
        participant.id = coordination::participantId(record.id);
        participant.displayName = record.name;
        participant.timeZoneId = record.timeZone;
        participant.availabilityConfirmation = coordination::AvailabilityConfirmation::Confirmed;
        world.participants.push_back(std::move(participant));
        names[record.id] = record.name;
        timeZones[record.id] = record.timeZone;
    }

    // One submission per participant, assembled from the stored windows. A
    // participant with no stored window has no submission and therefore stays
    // Unknown, which the optimizer never treats as free.
    std::map<std::string, std::size_t> submissionFor;
    for (const auto &record : availability.value()) {
        if (!names.contains(record.participantId)) {
            continue;
        }
        auto index = submissionFor.find(record.participantId);
        if (index == submissionFor.end()) {
            coordination::AvailabilitySubmission submission;
            submission.id = "stored:" + record.participantId;
            submission.participant = coordination::participantId(record.participantId);
            submission.rangeBegin = localDateOf(from);
            submission.rangeEnd = localDateOf(to);
            submission.source = coordination::AvailabilitySource::ManualEntry;
            submission.confirmed = true;
            submission.timeZoneId = timeZones[record.participantId];
            world.submissions.push_back(std::move(submission));
            index = submissionFor.emplace(record.participantId, world.submissions.size() - 1).first;
        }
        coordination::AvailabilityEntry entry;
        entry.interval = core::Interval(record.startsAt, record.endsAt);
        entry.state = coordination::parseAvailabilityState(record.status)
            .value_or(coordination::AvailabilityState::Unknown);
        world.submissions[index->second].entries.push_back(std::move(entry));
    }

    coordination::MeetingRequest request;
    request.title = "Meeting";
    request.searchWindow = core::Interval(begin, end);
    for (const QString &id : participantIds) {
        request.required.push_back(
            coordination::RequiredParticipant{coordination::participantId(id.toStdString()), {}});
    }
    request.possibleDurations = {core::Duration::fromMinutes(durationMinutes)};
    request.minimumQuorum = minimumQuorum;
    request.granularity = std::chrono::minutes{15};
    request.maxAlternatives = 5;
    if (mode == QLatin1String("quorum")) {
        request.mode = coordination::SchedulingMode::Quorum;
    } else if (mode == QLatin1String("least-disruptive")) {
        request.mode = coordination::SchedulingMode::LeastDisruptive;
    } else if (mode == QLatin1String("fair")) {
        request.mode = coordination::SchedulingMode::Fair;
    } else if (mode == QLatin1String("urgent")) {
        request.mode = coordination::SchedulingMode::Urgent;
    } else {
        request.mode = coordination::SchedulingMode::FullAttendance;
    }

    // Rotation across repeated meetings: the declared burden already recorded
    // for each participant is the history the fair objective minimizes, so an
    // inconvenient time is not handed to the same person again.
    if (const auto observations = m_workspace->listFairnessObservations()) {
        std::map<coordination::ParticipantId, double> history;
        for (const auto &observation : observations.value()) {
            history[coordination::participantId(observation.participantId)] += observation.metricValue;
        }
        request.historicalBurden = std::move(history);
    }

    const QtTimeZoneConverter converter;
    const coordination::MeetingPlan plan = coordination::optimizeMeeting(request, world, converter);
    view.statusText = QString::fromStdString(core::toString(plan.status));
    view.explanation = QString::fromStdString(plan.explanation);
    for (const auto &candidate : plan.alternatives) {
        MeetingOptionView option;
        const QDateTime startsAt = dateTimeOf(candidate.interval.begin());
        const QDateTime endsAt = dateTimeOf(candidate.interval.end());
        option.start = startsAt;
        option.startsAt = QLocale().toString(startsAt, QLocale::ShortFormat);
        option.endsAt = QLocale().toString(endsAt, QLocale::ShortFormat);
        option.durationMinutes = static_cast<int>(candidate.duration.minutes());
        QStringList attending;
        for (const auto &id : candidate.attending) {
            const auto name = names.find(id.value());
            attending << (name == names.end() ? QString::fromStdString(id.value()) : text(name->second));
            option.attendingIds << QString::fromStdString(id.value());
        }
        QStringList absent;
        for (const auto &id : candidate.absent) {
            const auto name = names.find(id.value());
            absent << (name == names.end() ? QString::fromStdString(id.value()) : text(name->second));
            option.absentIds << QString::fromStdString(id.value());
        }
        option.attending = attending.join(QStringLiteral(", "));
        option.absent = absent.join(QStringLiteral(", "));
        option.room = candidate.room ? QString::fromStdString(candidate.room->value()) : QString();
        option.score = candidate.score;
        option.needsNegotiation = candidate.needsNegotiation;
        for (const std::string &reason : candidate.reasons) {
            option.reasons << text(reason);
        }
        view.alternatives.push_back(std::move(option));
    }
    view.available = !view.alternatives.isEmpty();
    return view;
}

QString ApplicationWorkspaceFacade::recordMeetingBurden(const QStringList &attendingIds, int minutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (attendingIds.isEmpty() || minutes <= 0) {
        return {};
    }
    const core::Instant observedAt(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()));
    std::vector<persistence::FairnessObservationRecord> observations;
    observations.reserve(static_cast<std::size_t>(attendingIds.size()));
    for (const QString &id : attendingIds) {
        persistence::FairnessObservationRecord record;
        record.participantId = id.toStdString();
        record.metricKey = "meeting-minutes";
        record.metricValue = minutes;
        record.observedAt = observedAt;
        observations.push_back(std::move(record));
    }
    const auto stored = m_workspace->addFairnessObservations(std::move(observations));
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::acceptCalibration(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    return transitionCalibration(*m_workspace, id, "accept");
}

QString ApplicationWorkspaceFacade::rejectCalibration(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    return transitionCalibration(*m_workspace, id, "reject");
}

QString ApplicationWorkspaceFacade::resetCalibration(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    return transitionCalibration(*m_workspace, id, "reset");
}

QString ApplicationWorkspaceFacade::modifyCalibration(const QString &id, double multiplier)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    return transitionCalibration(*m_workspace, id, "modify", multiplier);
}

QString ApplicationWorkspaceFacade::openWorkspace(const QString &path)
{
    return openOrCreate(path);
}

QString ApplicationWorkspaceFacade::importExternalData(const QString &path)
{
#ifndef EQUILORIEN_HAS_INTEROP
    Q_UNUSED(path);
    return QObject::tr("Importing is not available in this build.");
#else
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QObject::tr("The file could not be read.");
    }
    const QByteArray content = file.readAll();
    const QString suffix = QFileInfo(path).suffix().toLower();
    const auto started = std::chrono::steady_clock::now();
    QString error;
    if (suffix == QLatin1String("ics")) {
        error = importIcsText(*m_workspace, content.toStdString(), path.toStdString());
    } else if (suffix == QLatin1String("csv")) {
        error = importCsvText(*m_workspace, content.toStdString(), path.toStdString());
    } else {
        return QObject::tr("Only .ics and .csv files can be imported.");
    }
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    core::Log::instance().log(core::LogLevel::Info, core::LogCategory::Performance, "import finished",
                              {{"elapsedMs", std::to_string(elapsedMs)},
                               {"bytes", std::to_string(content.size())}});
    core::Log::instance().log(
        error.isEmpty() ? core::LogLevel::Info : core::LogLevel::Error,
        core::LogCategory::Import,
        error.isEmpty() ? "external data imported" : "external data import failed",
        {{"path", path.toStdString()}, {"format", suffix.toStdString()}});
    return error;
#endif
}

QString ApplicationWorkspaceFacade::seedDemonstration()
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto populated = application::populateDemonstrationWorkspace(*m_workspace);
    if (!populated) {
        core::Log::instance().log(core::LogLevel::Error, core::LogCategory::Application,
                                  "demonstration workspace could not be created",
                                  {{"errorCode", std::to_string(static_cast<int>(populated.error().code))}});
        return errorText(populated.error());
    }
    core::Log::instance().log(core::LogLevel::Info, core::LogCategory::Application,
                              "demonstration workspace created",
                              {{"records", std::to_string(populated.value())}});
    return {};
}

QList<WorkspaceFacade::BackupEntry> ApplicationWorkspaceFacade::backups() const
{
    QList<BackupEntry> entries;
    if (!m_workspace) {
        return entries;
    }
    const QFileInfo database(QString::fromStdString(m_workspace->info().path));
    const QDir directory(database.absolutePath() + QStringLiteral("/backups"));
    if (!directory.exists()) {
        return entries;
    }
    const QFileInfoList files = directory.entryInfoList(
        {QStringLiteral("*.db")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QFileInfo &file : files) {
        entries.push_back(BackupEntry{file.absoluteFilePath(), file.lastModified().date(), file.size()});
    }
    return entries;
}

QString ApplicationWorkspaceFacade::createBackup()
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const QFileInfo database(QString::fromStdString(m_workspace->info().path));
    const QString directory = database.absolutePath() + QStringLiteral("/backups");
    if (!QDir().mkpath(directory)) {
        return QObject::tr("The backup directory could not be created.");
    }
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString target = directory + QLatin1Char('/') + database.completeBaseName() + QLatin1Char('-') + stamp
        + QStringLiteral(".db");
    int suffix = 1;
    while (QFileInfo::exists(target)) {
        target = directory + QLatin1Char('/') + database.completeBaseName() + QLatin1Char('-') + stamp
            + QStringLiteral("-%1.db").arg(suffix++);
    }
    const auto status =
        persistence::backupDatabase(database.absoluteFilePath().toStdString(), target.toStdString());
    if (!status) {
        core::Log::instance().log(core::LogLevel::Error, core::LogCategory::Database, "backup failed",
                                  {{"errorCode", std::to_string(static_cast<int>(status.error().code))}});
        return errorText(status.error());
    }
    core::Log::instance().log(core::LogLevel::Info, core::LogCategory::Database, "backup created");
    const QList<BackupEntry> stored = backups();
    const int retention = backupRetention();
    if (retention > 0) {
        for (int index = retention; index < stored.size(); ++index) {
            if (!QFile::remove(stored[index].path)) {
                return QObject::tr("The backup was created but the old backup %1 could not be removed.")
                    .arg(stored[index].path);
            }
        }
    }
    return {};
}

namespace {
constexpr const char *kAutomaticBackupKey = "backup.automatic";
constexpr const char *kBackupRetentionKey = "backup.retention";
} // namespace

bool ApplicationWorkspaceFacade::automaticBackupEnabled() const
{
    if (!m_workspace) {
        return false;
    }
    const auto stored = m_workspace->preference(kAutomaticBackupKey, "");
    return stored && (stored.value() == "true" || stored.value() == "1");
}

int ApplicationWorkspaceFacade::backupRetention() const
{
    if (!m_workspace) {
        return 0;
    }
    const auto stored = m_workspace->preference(kBackupRetentionKey, "");
    if (!stored || stored.value().empty()) {
        return 0;
    }
    bool ok = false;
    const int retention = QString::fromStdString(stored.value()).toInt(&ok);
    return ok ? std::max(0, retention) : 0;
}

QString ApplicationWorkspaceFacade::configureAutomaticBackup(bool enabled, int retention)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    if (retention < 0) {
        return QObject::tr("Retention cannot be negative.");
    }
    auto stored = m_workspace->setPreference(kAutomaticBackupKey, enabled ? "true" : "false");
    if (!stored) {
        return errorText(stored.error());
    }
    stored = m_workspace->setPreference(kBackupRetentionKey, std::to_string(retention));
    if (!stored) {
        return errorText(stored.error());
    }
    if (enabled) {
        return createBackup();
    }
    const QList<BackupEntry> existing = backups();
    if (retention > 0) {
        for (int index = retention; index < existing.size(); ++index) {
            if (!QFile::remove(existing[index].path)) {
                return QObject::tr("Could not remove the old backup %1.").arg(existing[index].path);
            }
        }
    }
    return {};
}

QString ApplicationWorkspaceFacade::restoreBackupTo(const QString &backupPath, const QString &targetPath)
{
    if (backupPath.isEmpty() || targetPath.isEmpty()) {
        return QObject::tr("A backup and a target location are required.");
    }
    const auto status =
        persistence::restoreToNewLocation(backupPath.toStdString(), targetPath.toStdString());
    if (!status) {
        core::Log::instance().log(core::LogLevel::Error, core::LogCategory::Database, "backup restore failed",
                                  {{"errorCode", std::to_string(static_cast<int>(status.error().code))}});
        return errorText(status.error());
    }
    core::Log::instance().log(core::LogLevel::Info, core::LogCategory::Database, "backup restored");
    return {};
}

bool ApplicationWorkspaceFacade::hasActiveSession() const
{
    return !m_activeSessionId.isEmpty();
}

QDateTime ApplicationWorkspaceFacade::activeSessionStartedAt() const
{
    return m_activeSessionStartedAt;
}

QString ApplicationWorkspaceFacade::startSession(const QString &entryId)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!m_activeSessionId.isEmpty()) {
        return QObject::tr("A session is already running.");
    }
    const core::Instant startedAt(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()));

    std::string responsibilityId = entryId.toStdString();
    std::optional<std::string> plannedSessionId;
    auto planned = m_workspace->plannedSession(entryId.toStdString());
    if (!planned) {
        return errorText(planned.error());
    }
    if (planned.value()) {
        plannedSessionId = planned.value()->id;
        responsibilityId = planned.value()->responsibilityId;
    } else {
        auto listed = m_workspace->listResponsibilities(10000);
        if (!listed) {
            return errorText(listed.error());
        }
        const std::string wanted = entryId.toStdString();
        const bool exists = std::any_of(
            listed.value().begin(),
            listed.value().end(),
            [&wanted](const responsibilities::Responsibility &responsibility) {
                return responsibility.id.value() == wanted;
            });
        if (!exists) {
            return QObject::tr("This entry is not a responsibility or a planned session.");
        }
    }

    auto started = m_workspace->startActualSession(responsibilityId, plannedSessionId, startedAt);
    if (!started) {
        return errorText(started.error());
    }
    m_activeSessionId = QString::fromStdString(started.value().id);
    m_activeSessionStartedAt = QDateTime::currentDateTime();
    return {};
}

QString ApplicationWorkspaceFacade::finishActiveSession(double progressFraction)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_activeSessionId.isEmpty()) {
        return QObject::tr("No session is running.");
    }
    const core::Instant endedAt(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()));
    const auto status = m_workspace->finishActualSession(
        m_activeSessionId.toStdString(), endedAt, progressFraction, "completed");
    if (!status) {
        return errorText(status.error());
    }
    m_activeSessionId.clear();
    m_activeSessionStartedAt = QDateTime();
    return {};
}

QString ApplicationWorkspaceFacade::deferEntry(const QString &entryId)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const QString key =
        QStringLiteral("today/deferred/") + QDate::currentDate().toString(Qt::ISODate);
    auto existing = m_workspace->preference(key.toStdString(), "");
    if (!existing) {
        return errorText(existing.error());
    }
    QStringList ids =
        QString::fromStdString(existing.value()).split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (!ids.contains(entryId)) {
        ids << entryId;
    }
    const auto status = m_workspace->setPreference(key.toStdString(), ids.join(QLatin1Char(',')).toStdString());
    if (!status) {
        return errorText(status.error());
    }
    return {};
}

QStringList ApplicationWorkspaceFacade::deferredEntries(const QDate &date) const
{
    QStringList result;
    if (!m_workspace || !date.isValid()) {
        return result;
    }
    const QString key = QStringLiteral("today/deferred/") + date.toString(Qt::ISODate);
    auto existing = m_workspace->preference(key.toStdString(), "");
    if (!existing) {
        return result;
    }
    return QString::fromStdString(existing.value()).split(QLatin1Char(','), Qt::SkipEmptyParts);
}

QVector<QVector<int>> ApplicationWorkspaceFacade::availabilityHeatmap(const QDate &weekStart) const
{
    QVector<QVector<int>> values;
    if (!m_workspace || !weekStart.isValid()) {
        return values;
    }
    const QDate monday = weekStart.addDays(1 - weekStart.dayOfWeek());
    const QDateTime from(monday, QTime(0, 0));
    const QDateTime to(monday.addDays(7), QTime(0, 0));

    auto participants = m_workspace->listParticipants();
    if (!participants) {
        return values;
    }
    if (participants.value().empty()) {
        return values;
    }
    auto records = m_workspace->listAvailability(
        core::Instant(std::chrono::seconds(from.toSecsSinceEpoch())),
        core::Instant(std::chrono::seconds(to.toSecsSinceEpoch())));
    if (!records) {
        return values;
    }

    values.resize(7);
    for (int day = 0; day < 7; ++day) {
        values[day].resize(24);
        for (int hour = 0; hour < 24; ++hour) {
            const qint64 cellBegin = QDateTime(monday.addDays(day), QTime(hour, 0)).toSecsSinceEpoch();
            const qint64 cellEnd = cellBegin + 3600;
            QSet<QString> known;
            QSet<QString> available;
            for (const auto &record : records.value()) {
                const qint64 begin = record.startsAt.time_since_epoch().count();
                const qint64 end = record.endsAt.time_since_epoch().count();
                if (end <= cellBegin || begin >= cellEnd) {
                    continue;
                }
                const QString participant = QString::fromStdString(record.participantId);
                if (record.status != QLatin1String("unknown")) {
                    known.insert(participant);
                }
                if (record.status == QLatin1String("available")
                    || record.status == QLatin1String("preferred")
                    || record.status == QLatin1String("inconvenient")
                    || record.status == QLatin1String("tentative")) {
                    available.insert(participant);
                }
            }
            values[day][hour] = known.isEmpty()
                ? -1
                : qRound(100.0 * static_cast<double>(available.size())
                         / static_cast<double>(known.size()));
        }
    }
    return values;
}

// --- session management ----------------------------------------------------

QList<SessionEntry> ApplicationWorkspaceFacade::sessions(const QDate &from, const QDate &to) const
{
    QList<SessionEntry> result;
    if (!m_workspace || !from.isValid() || !to.isValid() || from > to) {
        return result;
    }
    std::map<std::string, std::string> titles;
    if (const auto responsibilities = m_workspace->listResponsibilities(10000); responsibilities) {
        for (const auto &responsibility : responsibilities.value()) {
            titles[responsibility.id.value()] = responsibility.title;
        }
    }
    auto titleOf = [&titles](const std::string &id) {
        const auto found = titles.find(id);
        return found == titles.end() ? QString::fromStdString(id) : QString::fromStdString(found->second);
    };

    const core::Instant begin = instantAtStartOfDay(from);
    const core::Instant end = instantAtStartOfDay(to.addDays(1));
    if (const auto planned = m_workspace->listPlannedSessions(begin, end); planned) {
        for (const auto &session : planned.value()) {
            const QDateTime startsAt = dateTimeOf(session.startsAt);
            SessionEntry entry;
            entry.id = QString::fromStdString(session.id);
            entry.responsibilityId = QString::fromStdString(session.responsibilityId);
            entry.title = titleOf(session.responsibilityId);
            entry.date = startsAt.date();
            entry.start = startsAt.time();
            entry.minutes = session.plannedMinutes > 0
                ? static_cast<int>(session.plannedMinutes)
                : minutesBetween(session.startsAt, session.endsAt);
            entry.actual = false;
            entry.locked = session.status == QLatin1String("locked");
            entry.outcome = QString::fromStdString(session.status);
            result.push_back(entry);
        }
    }
    if (const auto actual = m_workspace->listActualSessions(begin, end); actual) {
        for (const auto &session : actual.value()) {
            const QDateTime startedAt = dateTimeOf(session.startedAt);
            SessionEntry entry;
            entry.id = QString::fromStdString(session.id);
            entry.responsibilityId = QString::fromStdString(session.responsibilityId);
            entry.title = titleOf(session.responsibilityId);
            entry.date = startedAt.date();
            entry.start = startedAt.time();
            entry.minutes = session.endedAt ? static_cast<int>(session.minutes)
                                           : minutesBetween(session.startedAt, nowInstant());
            entry.actual = true;
            entry.progress = session.progressFraction;
            entry.outcome = QString::fromStdString(session.outcome);
            result.push_back(entry);
        }
    }
    std::sort(result.begin(), result.end(), [](const SessionEntry &a, const SessionEntry &b) {
        if (a.date != b.date) {
            return a.date < b.date;
        }
        if (a.start != b.start) {
            return a.start < b.start;
        }
        return a.actual && !b.actual;
    });
    return result;
}

QString ApplicationWorkspaceFacade::pauseActiveSession(double progressFraction)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_activeSessionId.isEmpty()) {
        return QObject::tr("No session is running.");
    }
    const auto status = m_workspace->finishActualSession(
        m_activeSessionId.toStdString(), nowInstant(), progressFraction, "paused");
    if (!status) {
        return errorText(status.error());
    }
    m_activeSessionId.clear();
    m_activeSessionStartedAt = QDateTime();
    return {};
}

QString ApplicationWorkspaceFacade::extendEntry(const QString &entryId, int extraMinutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (extraMinutes <= 0) {
        return QObject::tr("Enter a positive number of minutes.");
    }
    const auto planned = m_workspace->plannedSession(entryId.toStdString());
    if (!planned) {
        return errorText(planned.error());
    }
    if (planned.value()) {
        const persistence::PlannedSessionRecord before = *planned.value();
        if (before.status == QLatin1String("locked")) {
            return QObject::tr("This entry is locked. Unlock it before changing its duration.");
        }
        persistence::PlannedSessionRecord after = before;
        after.endsAt += std::chrono::minutes(extraMinutes);
        const std::int64_t current = after.plannedMinutes > 0
            ? after.plannedMinutes
            : std::max<std::int64_t>(0, minutesBetween(after.startsAt, after.endsAt - std::chrono::minutes(extraMinutes)));
        after.plannedMinutes = current + extraMinutes;
        return runCommand(
            "extend session",
            [this, after] { return applyPlannedSession(*m_workspace, after); },
            [this, before] { return applyPlannedSession(*m_workspace, before); });
    }
    auto event = findEvent(*m_workspace, entryId);
    if (!event) {
        return QObject::tr("This entry is no longer in the workspace.");
    }
    if (lockedEventIds(*m_workspace).contains(entryId)) {
        return QObject::tr("This entry is locked. Unlock it before changing its duration.");
    }
    const persistence::CalendarEventRecord beforeEvent = *event;
    persistence::CalendarEventRecord afterEvent = beforeEvent;
    afterEvent.endsAt += std::chrono::minutes(extraMinutes);
    afterEvent.updatedAt = nowInstant();
    return runCommand(
        "extend event",
        [this, afterEvent] { return applyEvent(*m_workspace, afterEvent); },
        [this, beforeEvent] { return applyEvent(*m_workspace, beforeEvent); });
}

QString ApplicationWorkspaceFacade::editEntryDuration(const QString &entryId, int minutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (minutes <= 0) {
        return QObject::tr("The duration must be positive.");
    }
    const auto planned = m_workspace->plannedSession(entryId.toStdString());
    if (!planned) {
        return errorText(planned.error());
    }
    if (planned.value()) {
        const persistence::PlannedSessionRecord before = *planned.value();
        if (before.status == QLatin1String("locked")) {
            return QObject::tr("This entry is locked. Unlock it before changing its duration.");
        }
        persistence::PlannedSessionRecord after = before;
        after.endsAt = after.startsAt + std::chrono::minutes(minutes);
        after.plannedMinutes = minutes;
        return runCommand(
            "edit session duration",
            [this, after] { return applyPlannedSession(*m_workspace, after); },
            [this, before] { return applyPlannedSession(*m_workspace, before); });
    }
    auto event = findEvent(*m_workspace, entryId);
    if (!event) {
        return QObject::tr("This entry is no longer in the workspace.");
    }
    if (lockedEventIds(*m_workspace).contains(entryId)) {
        return QObject::tr("This entry is locked. Unlock it before changing its duration.");
    }
    const persistence::CalendarEventRecord beforeEvent = *event;
    persistence::CalendarEventRecord afterEvent = beforeEvent;
    afterEvent.endsAt = afterEvent.startsAt + std::chrono::minutes(minutes);
    afterEvent.updatedAt = nowInstant();
    return runCommand(
        "edit event duration",
        [this, afterEvent] { return applyEvent(*m_workspace, afterEvent); },
        [this, beforeEvent] { return applyEvent(*m_workspace, beforeEvent); });
}

QString ApplicationWorkspaceFacade::splitRemaining(const QString &entryId, int firstMinutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto planned = m_workspace->plannedSession(entryId.toStdString());
    if (!planned) {
        return errorText(planned.error());
    }
    if (!planned.value()) {
        return QObject::tr("Only a planned session can be split.");
    }
    persistence::PlannedSessionRecord first = *planned.value();
    if (first.status == QLatin1String("locked")) {
        return QObject::tr("This entry is locked. Unlock it before splitting it.");
    }
    const int total = first.plannedMinutes > 0 ? static_cast<int>(first.plannedMinutes)
                                               : minutesBetween(first.startsAt, first.endsAt);
    if (firstMinutes <= 0 || firstMinutes >= total) {
        return QObject::tr("The first part must be shorter than the whole session.");
    }
    persistence::PlannedSessionRecord second = first;
    second.id.clear();
    second.startsAt = first.startsAt + std::chrono::minutes(firstMinutes);
    second.plannedMinutes = total - firstMinutes;
    second.status = "planned";

    first.endsAt = second.startsAt;
    first.plannedMinutes = firstMinutes;
    if (const auto updated = m_workspace->updatePlannedSession(first); !updated) {
        return errorText(updated.error());
    }
    if (const auto added = m_workspace->addPlannedSession(second); !added) {
        return errorText(added.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::moveEntry(const QString &entryId, const QDate &date, const QTime &start)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!date.isValid() || !start.isValid()) {
        return QObject::tr("Choose a valid date and start time.");
    }
    const core::Instant newStart = instantAt(date, start);
    const auto planned = m_workspace->plannedSession(entryId.toStdString());
    if (!planned) {
        return errorText(planned.error());
    }
    if (planned.value()) {
        const persistence::PlannedSessionRecord before = *planned.value();
        if (before.status == QLatin1String("locked")) {
            return QObject::tr("This entry is locked. Unlock it before moving it.");
        }
        persistence::PlannedSessionRecord after = before;
        const auto duration = after.endsAt - after.startsAt;
        after.startsAt = newStart;
        after.endsAt = newStart + duration;
        return runCommand(
            "move session",
            [this, after] { return applyPlannedSession(*m_workspace, after); },
            [this, before] { return applyPlannedSession(*m_workspace, before); });
    }
    auto event = findEvent(*m_workspace, entryId);
    if (!event) {
        return QObject::tr("This entry is no longer in the workspace.");
    }
    if (lockedEventIds(*m_workspace).contains(entryId)) {
        return QObject::tr("This entry is locked. Unlock it before moving it.");
    }
    const persistence::CalendarEventRecord beforeEvent = *event;
    persistence::CalendarEventRecord afterEvent = beforeEvent;
    const auto duration = afterEvent.endsAt - afterEvent.startsAt;
    afterEvent.startsAt = newStart;
    afterEvent.endsAt = newStart + duration;
    afterEvent.updatedAt = nowInstant();
    return runCommand(
        "move event",
        [this, afterEvent] { return applyEvent(*m_workspace, afterEvent); },
        [this, beforeEvent] { return applyEvent(*m_workspace, beforeEvent); });
}

QString ApplicationWorkspaceFacade::lockEntry(const QString &entryId, bool locked)
{    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto planned = m_workspace->plannedSession(entryId.toStdString());
    if (!planned) {
        return errorText(planned.error());
    }
    if (planned.value()) {
        const persistence::PlannedSessionRecord before = *planned.value();
        persistence::PlannedSessionRecord after = before;
        if (locked) {
            after.status = "locked";
        } else if (after.status == QLatin1String("locked")) {
            after.status = "planned";
        }
        return runCommand(
            "lock session",
            [this, after] { return applyPlannedSession(*m_workspace, after); },
            [this, before] { return applyPlannedSession(*m_workspace, before); });
    }
    if (!findEvent(*m_workspace, entryId)) {
        return QObject::tr("This entry is no longer in the workspace.");
    }
    const bool wasLocked = lockedEventIds(*m_workspace).contains(entryId);
    return runCommand(
        "lock event",
        [this, entryId, locked] { return statusFromText(setEventLocked(*m_workspace, entryId, locked)); },
        [this, entryId, wasLocked] { return statusFromText(setEventLocked(*m_workspace, entryId, wasLocked)); });
}

QString ApplicationWorkspaceFacade::createEvent(
    const QString &title, const QDate &date, const QTime &start, int minutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (title.trimmed().isEmpty() || !date.isValid() || !start.isValid() || minutes <= 0) {
        return QObject::tr("An event needs a title, a date, a start time and a positive duration.");
    }
    persistence::CalendarEventRecord event;
    event.title = title.trimmed().toStdString();
    event.startsAt = instantAt(date, start);
    event.endsAt = event.startsAt + std::chrono::minutes(minutes);
    const auto added = m_workspace->addEvent(std::move(event));
    return added ? QString() : errorText(added.error());
}

QString ApplicationWorkspaceFacade::recordActualSession(
    const QString &sessionId, int minutes, double progressFraction)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (minutes < 0) {
        return QObject::tr("The recorded duration cannot be negative.");
    }
    auto loaded = m_workspace->actualSession(sessionId.toStdString());
    if (!loaded) {
        return errorText(loaded.error());
    }
    if (!loaded.value()) {
        return QObject::tr("The recorded session no longer exists.");
    }
    persistence::ActualSessionRecord record = *loaded.value();
    if (!record.endedAt) {
        return QObject::tr("Finish the running session before editing its recorded duration.");
    }
    record.minutes = minutes;
    record.progressFraction = std::clamp(progressFraction, 0.0, 1.0);
    record.updatedAt = nowInstant();
    const auto updated = m_workspace->updateActualSession(record);
    return updated ? QString() : errorText(updated.error());
}

// --- revised plan ----------------------------------------------------------

PlanRevisionView ApplicationWorkspaceFacade::previewPlanRevision(const QString &entryId, int extraMinutes)
{
    PlanRevisionView view;
    if (!m_workspace) {
        view.reason = QObject::tr("No workspace is open.");
        return view;
    }
    if (extraMinutes <= 0) {
        view.reason = QObject::tr("Enter a positive overrun.");
        return view;
    }
    const auto planned = m_workspace->plannedSession(entryId.toStdString());
    if (!planned) {
        view.reason = errorText(planned.error());
        return view;
    }
    if (!planned.value()) {
        view.reason = QObject::tr("Only a planned session can be revised.");
        return view;
    }

    application::PlanRevisionRequest request;
    request.change.kind = scheduling::ChangeKind::Overrun;
    request.change.entityId = planned.value()->responsibilityId;
    request.change.delta = core::Duration::fromMinutes(extraMinutes);
    request.change.note = "the selected session needs more time";
    request.freezeUntil = nowInstant();
    // The user asked to see the repair, so any valid repair is worth showing.
    request.materialityThreshold = 0.0;

    auto preview = application::previewPlanRevision(*m_workspace, request);
    if (!preview) {
        m_pendingRevision.reset();
        core::Log::instance().log(core::LogLevel::Warning, core::LogCategory::Solver,
                                  "plan revision failed",
                                  {{"errorCode", std::to_string(static_cast<int>(preview.error().code))}});
        view.reason = errorText(preview.error());
        return view;
    }
    m_pendingRevision = preview.take();
    view.available = true;
    view.proposed = m_pendingRevision->proposed;
    view.reason = QString::fromStdString(m_pendingRevision->reason);
    for (const auto &change : m_pendingRevision->changes) {
        if (change.kind == application::PlanRevisionChange::Kind::Added) {
            ++view.addedSessions;
        } else {
            ++view.movedSessions;
        }
    }
    view.summary = QObject::tr("%1 session(s) would move, %2 would be added.")
                       .arg(view.movedSessions)
                       .arg(view.addedSessions);
    view.disruption = QObject::tr("%1 entries moved, %2 minutes in total.")
                          .arg(m_pendingRevision->disruption.movedEntries)
                          .arg(m_pendingRevision->disruption.totalMinutesMoved.minutes());
    std::map<std::string, std::string> titles;
    if (const auto listed = m_workspace->listResponsibilities(10000)) {
        for (const auto &responsibility : listed.value()) {
            titles[responsibility.id.value()] = responsibility.title;
        }
    }
    for (const auto &summary : application::summarizePlanRevision(*m_pendingRevision)) {
        PlanRevisionChangeView change;
        change.index = static_cast<int>(summary.index);
        change.moved = summary.moved;
        change.activityId = QString::fromStdString(summary.activityId);
        const auto title = titles.find(summary.activityId);
        change.title = title == titles.end() ? change.activityId : QString::fromStdString(title->second);
        change.begin = QLocale().toString(
            QDateTime::fromSecsSinceEpoch(summary.begin.time_since_epoch().count()), QLocale::ShortFormat);
        change.end = QLocale().toString(
            QDateTime::fromSecsSinceEpoch(summary.end.time_since_epoch().count()), QLocale::ShortFormat);
        change.minutes = static_cast<int>(summary.effort.minutes());
        view.changes.push_back(change);
    }
    return view;
}

QString ApplicationWorkspaceFacade::applyPlanRevision()
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!m_pendingRevision) {
        return QObject::tr("Request a revised plan first.");
    }
    const auto status = application::applyPlanRevision(*m_workspace, *m_pendingRevision);
    m_pendingRevision.reset();
    return status ? QString() : errorText(status.error());
}

QString ApplicationWorkspaceFacade::applyPlanRevisionSubset(const QList<int> &selectedIndices,
                                                            QString *validationReport)
{
    if (validationReport != nullptr) {
        validationReport->clear();
    }
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!m_pendingRevision) {
        return QObject::tr("Request a revised plan first.");
    }
    std::vector<std::size_t> selected;
    for (const int index : selectedIndices) {
        if (index >= 0) {
            selected.push_back(static_cast<std::size_t>(index));
        }
    }
    scheduling::ValidationReport report;
    const auto status =
        application::applyPlanRevisionSubset(*m_workspace, *m_pendingRevision, selected, &report);
    QString summary = QObject::tr("Validator: %1 error(s), %2 warning(s).")
                          .arg(report.count(scheduling::IssueSeverity::Error))
                          .arg(report.count(scheduling::IssueSeverity::Warning));
    for (const auto &issue : report.issues) {
        summary += QStringLiteral("\n[%1] %2 %3")
                       .arg(QString::fromStdString(issue.code), QString::fromStdString(issue.message),
                            QString::fromStdString(issue.entityId));
    }
    if (validationReport != nullptr) {
        *validationReport = summary;
    }
    if (status) {
        m_pendingRevision.reset();
    }
    return status ? QString() : errorText(status.error());
}

// --- recurrence series -----------------------------------------------------

bool ApplicationWorkspaceFacade::hasRecurrenceSeries(const QString &eventId) const
{
    if (!m_workspace) {
        return false;
    }
    const auto loaded = application::loadRecurrenceSeries(*m_workspace, eventId.toStdString());
    return loaded && loaded.value().has_value();
}

QString ApplicationWorkspaceFacade::createRecurrenceSeries(
    const QString &eventId, const QDate &date, const QTime &time, int minutes,
    const QString &frequency, int interval)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    if (eventId.isEmpty() || !date.isValid() || !time.isValid() || minutes <= 0) {
        return QObject::tr("Choose an entry, a date, a time and a positive duration.");
    }
    application::RecurrenceSeries series;
    series.eventId = eventId.toStdString();
    series.seriesStart = localDateOf(date);
    series.length = core::Duration::fromMinutes(minutes);
    const QString normalized = frequency.toLower();
    if (normalized == QLatin1String("daily")) {
        series.rule.frequency = scheduling::RecurrenceFrequency::Daily;
    } else if (normalized == QLatin1String("monthly")) {
        series.rule.frequency = scheduling::RecurrenceFrequency::Monthly;
    } else if (normalized == QLatin1String("yearly")) {
        series.rule.frequency = scheduling::RecurrenceFrequency::Yearly;
    } else {
        series.rule.frequency = scheduling::RecurrenceFrequency::Weekly;
    }
    series.rule.interval = std::max(1, interval);
    series.rule.weekdays = {date.dayOfWeek()};
    series.rule.timeOfDay = core::LocalTime{time.hour(), time.minute(), 0};
    series.rule.timeZoneId = QTimeZone::systemTimeZoneId().toStdString();
    const auto stored = application::saveRecurrenceSeries(*m_workspace, series);
    return stored ? QString() : errorText(stored.error());
}

QList<RecurrenceOccurrenceView> ApplicationWorkspaceFacade::recurrenceOccurrences(
    const QString &eventId, const QDate &from, const QDate &to) const
{
    QList<RecurrenceOccurrenceView> views;
    if (!m_workspace || !from.isValid() || !to.isValid() || from > to) {
        return views;
    }
    const auto loaded = application::loadRecurrenceSeries(*m_workspace, eventId.toStdString());
    if (!loaded || !loaded.value()) {
        return views;
    }
    const application::RecurrenceSeries &series = *loaded.value();
    const QtTimeZoneConverter converter;
    scheduling::ExpansionLimits limits;
    limits.horizon = core::Interval{instantAtStartOfDay(from), instantAtStartOfDay(to.addDays(1))};
    limits.maxOccurrences = 1000;
    if (const auto occurrences = application::expandSeries(series, converter, limits); occurrences) {
        for (const auto &occurrence : occurrences.value()) {
            RecurrenceOccurrenceView view;
            view.nominalDate = QString::fromStdString(occurrence.nominalDate.toIsoString());
            view.actualDate = QString::fromStdString(
                converter.toLocal(occurrence.interval.begin(), series.rule.timeZoneId).date.toIsoString());
            view.moved = occurrence.moved;
            views.push_back(view);
        }
    }
    for (const auto &excluded : series.rule.exceptions) {
        if (excluded < localDateOf(from) || excluded > localDateOf(to)) {
            continue;
        }
        RecurrenceOccurrenceView view;
        view.nominalDate = QString::fromStdString(excluded.toIsoString());
        view.actualDate = view.nominalDate;
        view.excluded = true;
        views.push_back(view);
    }
    std::sort(views.begin(), views.end(), [](const RecurrenceOccurrenceView &left, const RecurrenceOccurrenceView &right) {
        return left.nominalDate < right.nominalDate;
    });
    return views;
}

QString ApplicationWorkspaceFacade::excludeOccurrence(const QString &eventId, const QDate &nominal)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!nominal.isValid()) {
        return QObject::tr("Choose an occurrence.");
    }
    return editOccurrence(*m_workspace, eventId, [&nominal](application::RecurrenceSeries &series) {
        return application::excludeOccurrence(series, localDateOf(nominal));
    });
}

QString ApplicationWorkspaceFacade::moveOccurrence(const QString &eventId, const QDate &nominal,
                                                   const QDate &movedTo)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!nominal.isValid() || !movedTo.isValid()) {
        return QObject::tr("Choose the occurrence and its new date.");
    }
    return editOccurrence(*m_workspace, eventId, [&nominal, &movedTo](application::RecurrenceSeries &series) {
        return application::moveOccurrence(series, localDateOf(nominal), localDateOf(movedTo));
    });
}

QString ApplicationWorkspaceFacade::restoreOccurrence(const QString &eventId, const QDate &nominal)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!nominal.isValid()) {
        return QObject::tr("Choose an occurrence.");
    }
    return editOccurrence(*m_workspace, eventId, [&nominal](application::RecurrenceSeries &series) {
        return application::restoreOccurrence(series, localDateOf(nominal));
    });
}

// --- reminders -------------------------------------------------------------

QList<ReminderView> ApplicationWorkspaceFacade::reminders(const QDate &from, const QDate &to) const
{
    QList<ReminderView> views;
    if (!m_workspace || !from.isValid() || !to.isValid() || from > to) {
        return views;
    }
    std::map<std::string, std::string> titles;
    if (const auto responsibilities = m_workspace->listResponsibilities(10000); responsibilities) {
        for (const auto &responsibility : responsibilities.value()) {
            titles[responsibility.id.value()] = responsibility.title;
        }
    }
    const auto listed = m_workspace->listReminders(instantAtStartOfDay(from), instantAtStartOfDay(to.addDays(1)));
    if (!listed) {
        return views;
    }
    for (const auto &record : listed.value()) {
        ReminderView view;
        view.id = QString::fromStdString(record.id);
        view.remindAt = dateTimeOf(record.remindAt);
        view.status = QString::fromStdString(record.status);
        view.channel = QString::fromStdString(record.channel);
        if (record.responsibilityId) {
            view.responsibilityId = QString::fromStdString(*record.responsibilityId);
            const auto found = titles.find(*record.responsibilityId);
            view.title = found == titles.end() ? view.responsibilityId : QString::fromStdString(found->second);
        } else {
            view.title = QObject::tr("Calendar event");
        }
        views.push_back(view);
    }
    return views;
}

QString ApplicationWorkspaceFacade::createReminder(const QString &responsibilityId, const QDateTime &when)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (responsibilityId.isEmpty() || !when.isValid()) {
        return QObject::tr("Choose a responsibility and a reminder time.");
    }
    application::Workspace::ReminderRecord record;
    record.responsibilityId = responsibilityId.toStdString();
    record.remindAt = instantAt(when.date(), when.time());
    const auto added = m_workspace->addReminder(record);
    return added ? QString() : errorText(added.error());
}

QString ApplicationWorkspaceFacade::snoozeReminder(const QString &id, int minutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (minutes <= 0) {
        return QObject::tr("Enter a positive snooze time.");
    }
    auto record = findReminder(*m_workspace, id);
    if (!record) {
        return QObject::tr("The reminder no longer exists.");
    }
    record->remindAt += std::chrono::minutes(minutes);
    record->status = "snoozed";
    const auto updated = m_workspace->updateReminder(*record);
    return updated ? QString() : errorText(updated.error());
}

QString ApplicationWorkspaceFacade::completeReminder(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    auto record = findReminder(*m_workspace, id);
    if (!record) {
        return QObject::tr("The reminder no longer exists.");
    }
    record->status = "completed";
    const auto updated = m_workspace->updateReminder(*record);
    return updated ? QString() : errorText(updated.error());
}

bool ApplicationWorkspaceFacade::responsibilityRemindersEnabled(const QString &responsibilityId) const
{
    if (!m_workspace) {
        return false;
    }
    const auto stored = m_workspace->preference(
        "reminders/muted/" + responsibilityId.toStdString(), "0");
    return stored && stored.value() != "1";
}

QString ApplicationWorkspaceFacade::setResponsibilityRemindersEnabled(
    const QString &responsibilityId, bool enabled)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto stored = m_workspace->setPreference(
        "reminders/muted/" + responsibilityId.toStdString(), enabled ? "0" : "1");
    return stored ? QString() : errorText(stored.error());
}

QPair<QTime, QTime> ApplicationWorkspaceFacade::quietHours() const
{
    if (!m_workspace) {
        return {QTime(), QTime()};
    }
    const auto start = m_workspace->preference("reminders/quietStart", "");
    const auto end = m_workspace->preference("reminders/quietEnd", "");
    if (!start || !end) {
        return {QTime(), QTime()};
    }
    const QTime from = QTime::fromString(QString::fromStdString(start.value()), QStringLiteral("HH:mm"));
    const QTime to = QTime::fromString(QString::fromStdString(end.value()), QStringLiteral("HH:mm"));
    return {from, to};
}

QString ApplicationWorkspaceFacade::setQuietHours(const QTime &start, const QTime &end)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!start.isValid() || !end.isValid() || start == end) {
        const auto clearedStart = m_workspace->setPreference("reminders/quietStart", "");
        const auto clearedEnd = m_workspace->setPreference("reminders/quietEnd", "");
        if (!clearedStart) {
            return errorText(clearedStart.error());
        }
        return clearedEnd ? QString() : errorText(clearedEnd.error());
    }
    const auto storedStart =
        m_workspace->setPreference("reminders/quietStart", start.toString(QStringLiteral("HH:mm")).toStdString());
    if (!storedStart) {
        return errorText(storedStart.error());
    }
    const auto storedEnd =
        m_workspace->setPreference("reminders/quietEnd", end.toString(QStringLiteral("HH:mm")).toStdString());
    return storedEnd ? QString() : errorText(storedEnd.error());
}

// --- follow-ups ------------------------------------------------------------

namespace {

std::map<std::string, std::string> responsibilityTitles(application::Workspace &workspace)
{
    std::map<std::string, std::string> titles;
    if (const auto responsibilities = workspace.listResponsibilities(10000); responsibilities) {
        for (const auto &responsibility : responsibilities.value()) {
            titles[responsibility.id.value()] = responsibility.title;
        }
    }
    return titles;
}

FollowUpView followUpView(const persistence::FollowUpRecord &record,
                          const std::map<std::string, std::string> &titles, const QDateTime &now)
{
    FollowUpView view;
    view.id = text(record.id);
    view.responsibilityId = text(record.responsibilityId);
    view.dueAt = dateTimeOf(record.dueAt);
    view.state = text(record.state);
    view.recurrence = text(record.recurrence);
    view.recurrenceInterval = static_cast<int>(record.recurrenceInterval);
    const auto title = titles.find(record.responsibilityId);
    view.title = record.title.empty()
        ? (title == titles.end() ? view.responsibilityId : text(title->second))
        : text(record.title);
    view.overdue = (record.state == "pending" || record.state == "acknowledged") && view.dueAt < now;
    return view;
}

} // namespace

QList<FollowUpView> ApplicationWorkspaceFacade::followUps(const QDate &from, const QDate &to) const
{
    QList<FollowUpView> views;
    if (!m_workspace || !from.isValid() || !to.isValid() || from > to) {
        return views;
    }
    const auto listed =
        m_workspace->listFollowUps(instantAtStartOfDay(from), instantAtStartOfDay(to.addDays(1)));
    if (!listed) {
        return views;
    }
    const auto titles = responsibilityTitles(*m_workspace);
    const QDateTime now = QDateTime::currentDateTime();
    for (const auto &record : listed.value()) {
        views.push_back(followUpView(record, titles, now));
    }
    return views;
}

QList<FollowUpView> ApplicationWorkspaceFacade::openFollowUps() const
{
    QList<FollowUpView> views;
    if (!m_workspace) {
        return views;
    }
    const auto listed = m_workspace->listOpenFollowUps();
    if (!listed) {
        return views;
    }
    const auto titles = responsibilityTitles(*m_workspace);
    const QDateTime now = QDateTime::currentDateTime();
    for (const auto &record : listed.value()) {
        views.push_back(followUpView(record, titles, now));
    }
    return views;
}

QString ApplicationWorkspaceFacade::createFollowUp(const QString &responsibilityId, const QString &title,
                                                   const QDateTime &dueAt, const QString &recurrence,
                                                   int interval)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (responsibilityId.isEmpty() || !dueAt.isValid()) {
        return QObject::tr("Choose a responsibility and a due time.");
    }
    if (interval <= 0) {
        return QObject::tr("The recurrence interval must be positive.");
    }
    if (!application::isSupportedRecurrence(recurrence.toStdString())) {
        return QObject::tr("Unsupported recurrence.");
    }
    persistence::FollowUpRecord record;
    record.responsibilityId = responsibilityId.toStdString();
    record.title = title.trimmed().toStdString();
    record.dueAt = instantAt(dueAt.date(), dueAt.time());
    record.recurrence = recurrence.toStdString();
    record.recurrenceInterval = interval;
    const auto added = m_workspace->addFollowUp(std::move(record));
    return added ? QString() : errorText(added.error());
}

QString ApplicationWorkspaceFacade::acknowledgeFollowUp(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto changed = m_workspace->transitionFollowUp(id.toStdString(), "acknowledged", nowInstant());
    return changed ? QString() : errorText(changed.error());
}

QString ApplicationWorkspaceFacade::dismissFollowUp(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto changed = m_workspace->transitionFollowUp(id.toStdString(), "dismissed", nowInstant());
    return changed ? QString() : errorText(changed.error());
}

QString ApplicationWorkspaceFacade::completeFollowUp(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto changed = m_workspace->transitionFollowUp(id.toStdString(), "completed", nowInstant());
    return changed ? QString() : errorText(changed.error());
}

QString ApplicationWorkspaceFacade::rescheduleFollowUp(const QString &id, const QDateTime &dueAt)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (!dueAt.isValid()) {
        return QObject::tr("Choose a new due time.");
    }
    const auto changed = m_workspace->rescheduleFollowUp(id.toStdString(), instantAt(dueAt.date(), dueAt.time()));
    return changed ? QString() : errorText(changed.error());
}

QString ApplicationWorkspaceFacade::removeFollowUp(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto removed = m_workspace->removeFollowUp(id.toStdString());
    return removed ? QString() : errorText(removed.error());
}

// --- academics -------------------------------------------------------------

QList<GradingCategoryView> ApplicationWorkspaceFacade::gradingCategories(const QString &courseId) const
{
    QList<GradingCategoryView> views;
    if (!m_workspace) {
        return views;
    }
    const auto listed = m_workspace->listGradingCategories(courseId.toStdString());
    if (!listed) {
        return views;
    }
    for (const auto &category : listed.value()) {
        views.push_back(GradingCategoryView{
            QString::fromStdString(category.name), category.weight, category.dropLowest.value_or(0)});
    }
    return views;
}

bool ApplicationWorkspaceFacade::hasGradingPolicy(const QString &courseId) const
{
    return m_workspace && buildGradebook(*m_workspace, courseId.toStdString()).hasPolicy;
}

GradeSimulation ApplicationWorkspaceFacade::simulateGrade(
    const QString &courseId, double scorePercent, double weightPercent) const
{
    GradeSimulation simulation;
    if (!m_workspace) {
        simulation.detail = QObject::tr("No workspace is open.");
        return simulation;
    }
    if (weightPercent <= 0.0) {
        simulation.detail = QObject::tr("Enter a positive weight.");
        return simulation;
    }
    GradebookSnapshot snapshot = buildGradebook(*m_workspace, courseId.toStdString());
    if (!snapshot.hasPolicy) {
        simulation.detail = QObject::tr("No grading policy is stored for this course.");
        return simulation;
    }
    if (const auto before = academics::evaluateGradebook(snapshot.book); before) {
        if (before.value().current.available()) {
            simulation.hasCurrent = true;
            simulation.currentPercent = *before.value().current.value();
        }
    }

    academics::GradeEntry hypothetical;
    hypothetical.assessmentId = academics::AssessmentId{"simulated"};
    hypothetical.title = QObject::tr("Hypothetical result").toStdString();
    hypothetical.score = scorePercent;
    hypothetical.maxScore = 100.0;
    hypothetical.weight = core::Weight(weightPercent);
    hypothetical.status = academics::ScoreStatus::Graded;
    snapshot.book.entries.push_back(std::move(hypothetical));

    const auto after = academics::evaluateGradebook(snapshot.book);
    if (!after) {
        simulation.detail = errorText(after.error());
        return simulation;
    }
    if (after.value().current.available()) {
        simulation.simulatedPercent = *after.value().current.value();
    } else if (after.value().projected.available()) {
        simulation.simulatedPercent = *after.value().projected.value();
    } else {
        simulation.detail = QObject::tr("The stored policy cannot evaluate this result yet.");
        return simulation;
    }
    simulation.available = true;
    simulation.detail = QObject::tr("Recalculated by the grading engine with %1 recorded entries; recorded grades were not changed.")
                            .arg(snapshot.book.entries.size() - 1);
    return simulation;
}

QList<GradeSensitivityView> ApplicationWorkspaceFacade::gradeSensitivity(const QString &courseId) const
{
    QList<GradeSensitivityView> views;
    if (!m_workspace) {
        return views;
    }
    const GradebookSnapshot snapshot = buildGradebook(*m_workspace, courseId.toStdString());
    if (!snapshot.hasPolicy) {
        return views;
    }
    for (std::size_t index = 0; index < snapshot.book.entries.size(); ++index) {
        const auto sensitivity = academics::evaluateSensitivity(snapshot.book, index, 1.0);
        if (!sensitivity) {
            continue;
        }
        const auto &entry = snapshot.book.entries[index];
        GradeSensitivityView view;
        view.assessmentId = QString::fromStdString(entry.assessmentId.value());
        view.title = QString::fromStdString(entry.title);
        view.deltaPercent = sensitivity.value().deltaPercent;
        view.nonlinear = sensitivity.value().nonlinear;
        view.hasEffectiveWeight = sensitivity.value().effectiveWeight.has_value();
        view.effectiveWeight = sensitivity.value().effectiveWeight.value_or(0.0);
        views.push_back(view);
    }
    return views;
}

PreparationPlanView ApplicationWorkspaceFacade::preparationPlan(int availableMinutes) const
{
    PreparationPlanView view;
    if (!m_workspace) {
        view.status = QObject::tr("No workspace is open.");
        return view;
    }
    application::PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(std::max(0, availableMinutes));
    request.increment = core::Duration::fromMinutes(15);

    std::map<std::string, double> categoryWeights;
    const auto courses = m_workspace->listCourses();
    if (!courses) {
        view.status = errorText(courses.error());
        return view;
    }
    for (const auto &course : courses.value()) {
        for (const auto &category : gradingCategories(QString::fromStdString(course.id))) {
            categoryWeights[course.id + "/" + category.name.toStdString()] = category.weight;
        }
        const auto assessments = m_workspace->listAssessments(course.id);
        if (!assessments) {
            continue;
        }
        for (const auto &assessment : assessments.value()) {
            if (!assessment.dueAt || assessment.status == QLatin1String("completed")) {
                continue;
            }
            application::PreparationAssessment item;
            item.id = assessment.id;
            item.title = assessment.title;
            double weight = assessment.weight;
            const auto categoryWeight = categoryWeights.find(course.id + "/" + assessment.category);
            if (weight <= 0.0 && categoryWeight != categoryWeights.end()) {
                weight = categoryWeight->second;
            }
            item.courseWeightPercent = weight;
            item.weightAvailability = weight > 0.0 ? core::Availability::Known : core::Availability::Unknown;
            item.curve.kind = academics::CurveKind::Linear;
            item.curve.baseScore = assessment.preparedness.value_or(0.0);
            item.curve.maxScore = 1.0;
            item.curve.minutesToMax = 120.0;
            item.estimatedPreparation = core::Duration::fromMinutes(
                static_cast<double>(std::max<std::int64_t>(0, assessment.preparationMinutes)));
            item.recoveryAvailability = core::Availability::Unknown;
            request.assessments.push_back(std::move(item));
        }
    }

    const application::PreparationPlan plan = application::planPreparation(request);
    std::map<std::string, std::string> titles;
    for (const auto &assessment : request.assessments) {
        titles[assessment.id] = assessment.title;
    }
    for (const auto &entry : plan.entries) {
        PreparationAllocationView allocation;
        allocation.assessmentId = QString::fromStdString(entry.assessmentId);
        allocation.title = QString::fromStdString(titles[entry.assessmentId]);
        allocation.allocatedMinutes = static_cast<int>(entry.allocated.minutes());
        allocation.baseScore = entry.baseScoreFraction;
        allocation.score = entry.scoreFraction;
        allocation.courseGradePoints = entry.courseGradePoints;
        view.entries.push_back(allocation);
    }
    view.status = QString::fromLatin1(core::toString(plan.status));
    view.statusDetail = QString::fromStdString(plan.statusDetail);
    for (const auto &assumption : plan.assumptions) {
        view.assumptions.push_back(QString::fromStdString(assumption));
    }
    for (const auto &missing : plan.missingInformationPrompts) {
        view.missingInformation.push_back(QString::fromStdString(missing));
    }
    for (const auto &alternative : plan.alternativeSummaries) {
        view.alternativeSummaries.push_back(QString::fromStdString(alternative));
    }
    return view;
}

// --- validated academic planning -------------------------------------------

namespace {

constexpr char kAcademicRecordSeparator = '\x1e';
constexpr const char* kGoalsKeyPrefix = "academic.goal.";
constexpr const char* kTopicsKey = "academic.topics";
constexpr const char* kPreferencesKey = "academic.preferences";
constexpr const char* kCurveFamilyKey = "academic.curveFamily";

std::vector<std::string> splitAcademicRecords(const std::string& stored)
{
    std::vector<std::string> records;
    std::string current;
    for (const char c : stored) {
        if (c == kAcademicRecordSeparator) {
            if (!current.empty()) {
                records.push_back(current);
            }
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        records.push_back(current);
    }
    return records;
}

std::string joinAcademicRecords(const std::vector<std::string>& records)
{
    std::string joined;
    for (const std::string& record : records) {
        if (!joined.empty()) {
            joined.push_back(kAcademicRecordSeparator);
        }
        joined += record;
    }
    return joined;
}

std::vector<application::CourseGoal> readCourseGoals(application::Workspace& workspace,
                                                     const std::vector<std::string>& courseIds)
{
    std::vector<application::CourseGoal> goals;
    for (const std::string& courseId : courseIds) {
        const auto stored = workspace.preference(kGoalsKeyPrefix + courseId, "");
        if (!stored || stored.value().empty()) {
            continue;
        }
        if (auto goal = application::decodeCourseGoal(stored.value())) {
            goals.push_back(goal.take());
        }
    }
    return goals;
}

std::vector<application::TopicMasteryObservation> readTopicObservations(application::Workspace& workspace)
{
    std::vector<application::TopicMasteryObservation> observations;
    const auto stored = workspace.preference(kTopicsKey, "");
    if (!stored || stored.value().empty()) {
        return observations;
    }
    for (const std::string& record : splitAcademicRecords(stored.value())) {
        if (auto decoded = application::decodeTopicMastery(record)) {
            observations.push_back(decoded.take());
        }
    }
    return observations;
}

std::vector<application::PreferenceStatement> readPreferenceStatements(application::Workspace& workspace)
{
    std::vector<application::PreferenceStatement> statements;
    const auto stored = workspace.preference(kPreferencesKey, "");
    if (!stored || stored.value().empty()) {
        return statements;
    }
    for (const std::string& record : splitAcademicRecords(stored.value())) {
        if (auto decoded = application::decodePreference(record)) {
            statements.push_back(decoded.take());
        }
    }
    return statements;
}

QString writePreferenceStatements(application::Workspace& workspace,
                                 const std::vector<application::PreferenceStatement>& statements)
{
    std::vector<std::string> records;
    records.reserve(statements.size());
    for (const auto& statement : statements) {
        records.push_back(application::encodePreference(statement));
    }
    if (const auto stored = workspace.setPreference(kPreferencesKey, joinAcademicRecords(records)); !stored) {
        return errorText(stored.error());
    }
    return {};
}

struct AcademicRequestBuild {
    application::PreparationRequest request;
    std::map<std::string, std::string> courseOfAssessment;
};

AcademicRequestBuild buildAcademicRequest(const ApplicationWorkspaceFacade& facade,
                                          application::Workspace& workspace, int availableMinutes,
                                          application::PreparationObjective objective)
{
    AcademicRequestBuild build;
    build.request.availableTime = core::Duration::fromMinutes(std::max(0, availableMinutes));
    build.request.increment = core::Duration::fromMinutes(15);
    build.request.objective = objective;

    std::map<std::string, double> categoryWeights;
    std::map<std::string, const CourseSummary*> courseSummaries;
    for (const CourseSummary& summary : facade.courses()) {
        courseSummaries[summary.id.toStdString()] = &summary;
        for (const GradingCategoryView& category : facade.gradingCategories(summary.id)) {
            categoryWeights[summary.id.toStdString() + "/" + category.name.toStdString()] = category.weight;
        }
    }

    const auto topics = readTopicObservations(workspace);
    std::map<std::string, std::vector<std::pair<std::string, double>>> topicsByCourse;
    for (const auto& observation : topics) {
        topicsByCourse[observation.courseId].emplace_back(observation.topic, observation.mastery);
    }

    const auto courses = workspace.listCourses();
    if (!courses) {
        return build;
    }
    for (const auto& course : courses.value()) {
        const auto assessments = workspace.listAssessments(course.id);
        if (!assessments) {
            continue;
        }
        for (const auto& assessment : assessments.value()) {
            if (!assessment.dueAt || assessment.status == "completed" || assessment.status == "cancelled") {
                continue;
            }
            application::PreparationAssessment item;
            item.id = assessment.id;
            item.title = assessment.title;
            double weight = assessment.weight;
            const auto categoryWeight = categoryWeights.find(course.id + "/" + assessment.category);
            if (weight <= 0.0 && categoryWeight != categoryWeights.end()) {
                weight = categoryWeight->second;
            }
            item.courseWeightPercent = weight;
            item.weightAvailability = weight > 0.0 ? core::Availability::Known : core::Availability::Unknown;
            item.curve.baseScore = assessment.preparedness.value_or(0.0);
            item.curve.maxScore = assessment.ceilingPercentage.has_value()
                ? std::clamp(*assessment.ceilingPercentage / 100.0, 0.0, 1.0)
                : 1.0;
            item.curve.minutesToMax = std::max(15.0, static_cast<double>(std::max<std::int64_t>(
                                                          0, assessment.preparationMinutes)));
            // The chosen curve family is a shape assumption, not a measured
            // learning law. Its parameters are documented fractions of the
            // same recorded span, so switching family never changes the
            // endpoints.
            const auto storedFamily = workspace.preference(kCurveFamilyKey, "linear");
            const QString family = storedFamily ? QString::fromStdString(storedFamily.value())
                                                : QStringLiteral("linear");
            const double span = item.curve.maxScore - item.curve.baseScore;
            if (family == QLatin1String("diminishing")) {
                item.curve.kind = academics::CurveKind::DiminishingReturns;
                item.curve.diminishingTauMinutes = std::max(15.0, item.curve.minutesToMax / 3.0);
            } else if (family == QLatin1String("threshold")) {
                item.curve.kind = academics::CurveKind::Threshold;
                item.curve.thresholdMinutes = item.curve.minutesToMax * 0.6;
                item.curve.thresholdPreScore = item.curve.baseScore + span * 0.4;
                item.curve.thresholdPostScore = item.curve.baseScore + span * 0.7;
            } else {
                item.curve.kind = academics::CurveKind::Linear;
            }
            // The stored expected score is the outcome already expected
            // without more preparation; the improvement above it is the
            // difference to the current preparedness.
            if (assessment.expectedPercentage && assessment.preparedness) {
                item.baselineImprovement = std::clamp(
                    *assessment.expectedPercentage / 100.0 - *assessment.preparedness, 0.0, 1.0);
            }
            item.estimatedPreparation = core::Duration::fromMinutes(
                static_cast<double>(std::max<std::int64_t>(0, assessment.preparationMinutes)));
            item.recoveryAvailability =
                assessment.recoveryPolicyId.has_value() ? core::Availability::Known : core::Availability::Unknown;
            item.deadline = assessment.dueAt;
            if (assessment.targetPercentage.has_value()) {
                item.targetGradeFraction = std::clamp(*assessment.targetPercentage / 100.0, 0.0, 1.0);
            }
            const auto summary = courseSummaries.find(course.id);
            if (summary != courseSummaries.end() && summary->second->hasCurrentGrade) {
                item.currentGradeFraction = std::clamp(summary->second->currentPercent / 100.0, 0.0, 1.0);
            }
            const auto courseTopics = topicsByCourse.find(course.id);
            if (courseTopics != topicsByCourse.end()) {
                item.topics = courseTopics->second;
            }
            build.courseOfAssessment[assessment.id] = course.id;
            build.request.assessments.push_back(std::move(item));
        }
    }

    std::vector<std::string> courseIds;
    courseIds.reserve(courseSummaries.size());
    for (const auto& [id, summary] : courseSummaries) {
        courseIds.push_back(id);
    }
    application::applyCourseGoals(build.request, readCourseGoals(workspace, courseIds),
                                  build.courseOfAssessment);
    application::applyPreferences(build.request, readPreferenceStatements(workspace));
    return build;
}

application::PlanningPipelineRequest buildPipelineRequest(const AcademicRequestBuild& build,
                                                           application::Workspace& workspace,
                                                           const QDateTime& from, const QDateTime& to)
{
    application::PlanningPipelineRequest request;
    request.preparation = build.request;
    const core::Instant start = core::Instant(std::chrono::seconds(from.toSecsSinceEpoch()));
    const core::Instant end = core::Instant(std::chrono::seconds(to.toSecsSinceEpoch()));
    request.schedule.horizon = core::Interval{start, end};
    request.schedule.availabilityWindows = {request.schedule.horizon};
    request.schedule.minimumWindowLength = core::Duration::fromMinutes(15);
    request.minimumSessionLength = core::Duration::fromMinutes(15);

    if (const auto events = workspace.listEvents(start, end)) {
        for (const auto& event : events.value()) {
            scheduling::FixedEvent fixed;
            fixed.id = event.id;
            fixed.title = event.title;
            fixed.interval = core::Interval{event.startsAt, event.endsAt};
            request.schedule.fixedEvents.push_back(std::move(fixed));
        }
    }
    for (const auto& assessment : build.request.assessments) {
        if (assessment.deadline.has_value()) {
            request.deadlines[assessment.id] = *assessment.deadline;
        }
    }
    return request;
}

application::PreparationObjective objectiveFor(const QString &id)
{
    bool ok = false;
    const int index = id.toInt(&ok);
    return ok ? application::objectiveFromIndex(index)
              : application::PreparationObjective::MaximizeExpectedPerformance;
}

static ConfidenceReportView confidenceReportView(const decisions::ConfidenceReport &report)
{
    ConfidenceReportView view;
    view.available = true;
    for (const auto &dimension : report.dimensions) {
        view.dimensions.push_back(ConfidenceDimensionView{
            QString::fromStdString(dimension.id), QString::fromStdString(dimension.label),
            QString::fromLatin1(decisions::toString(dimension.level)),
            QString::fromStdString(dimension.detail)});
    }
    return view;
}

static decisions::ConfidenceInputs preparationConfidenceInputs(
    const application::PreparationRequest &preparation,
    const application::PlanningPipelineResult &result)
{
    decisions::ConfidenceInputs inputs;
    inputs.requiredInputs = static_cast<int>(preparation.assessments.size()) * 3 + 1;
    for (const auto &assessment : preparation.assessments) {
        if (assessment.weightAvailability == core::Availability::Known) {
            ++inputs.knownInputs;
        }
        if (assessment.estimatedPreparation.minutes() > 0.0) {
            ++inputs.knownInputs;
        }
        if (assessment.currentGradeFraction.has_value()) {
            ++inputs.knownInputs;
        }
        // The curve shape is a model assumption, so every assessment counts as
        // an estimate rather than an observation.
        ++inputs.estimatedInputs;
    }
    inputs.defaultedInputs = static_cast<int>(result.allocation.missingInformationPrompts.size());
    inputs.modelAssumptionsSatisfied = result.allocation.missingInformationPrompts.empty();
    inputs.validatorErrorCount = result.validation.count(scheduling::IssueSeverity::Error);
    inputs.solverStatus = result.status;
    if (!result.allocation.sensitivity.empty()) {
        bool stable = true;
        for (const auto &sample : result.allocation.sensitivity) {
            if (sample.outcome != "allocation unchanged") {
                stable = false;
                break;
            }
        }
        inputs.recommendationStable = stable;
    }
    return inputs;
}

static PreparationRunView preparationRunViewFrom(const std::map<std::string, std::string> &titles,
                                                 const application::PreparationRequest &preparation,
                                                 const application::PlanningPipelineResult &result);

QString titleForActivity(const std::map<std::string, std::string>& titles, const std::string& activityId)
{
    constexpr const char* prefix = "prep:";
    if (activityId.rfind(prefix, 0) != 0) {
        return QString::fromStdString(activityId);
    }
    const auto found = titles.find(activityId.substr(std::string(prefix).size()));
    return found == titles.end() ? QString::fromStdString(activityId) : QString::fromStdString(found->second);
}

QString canonicalValue(const scenarios::Value& value) { return QString::fromStdString(value.describe()); }

scenarios::Value typedValue(const QString& kind, const QString& text)
{
    if (kind == QLatin1String("integer")) {
        return scenarios::Value::integer(text.toLongLong());
    }
    if (kind == QLatin1String("decimal")) {
        return scenarios::Value::decimal(text.toDouble());
    }
    if (kind == QLatin1String("date")) {
        const QDate date = QDate::fromString(text, Qt::ISODate);
        return scenarios::Value::date(core::LocalDate{date.year(), date.month(), date.day()});
    }
    return scenarios::Value::text(text.toStdString());
}

scenarios::Value storedValue(const QString& kind, const std::string& text)
{
    if (text.empty()) {
        return scenarios::Value::absent();
    }
    return typedValue(kind, QString::fromStdString(text));
}

} // namespace

QList<PreparationObjectiveView> ApplicationWorkspaceFacade::preparationObjectives() const
{
    QList<PreparationObjectiveView> views;
    for (const auto objective : application::allPreparationObjectives()) {
        PreparationObjectiveView view;
        view.id = QString::number(application::objectiveIndex(objective));
        view.label = QString::fromStdString(application::toString(objective));
        views.push_back(view);
    }
    return views;
}

QString ApplicationWorkspaceFacade::preparationCurveFamily() const
{
    if (!m_workspace) {
        return QStringLiteral("linear");
    }
    const auto stored = m_workspace->preference(kCurveFamilyKey, "linear");
    return stored ? QString::fromStdString(stored.value()) : QStringLiteral("linear");
}

QString ApplicationWorkspaceFacade::savePreparationCurveFamily(const QString &family)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (family != QLatin1String("linear") && family != QLatin1String("diminishing")
        && family != QLatin1String("threshold")) {
        return QObject::tr("Control-point curves need explicit points and are not available in this selector.");
    }
    const auto stored = m_workspace->setPreference(kCurveFamilyKey, family.toStdString());
    return stored ? QString() : errorText(stored.error());
}

PreparationRunView ApplicationWorkspaceFacade::runPreparation(int availableMinutes,
                                                               const QString &objectiveId) const
{
    PreparationRunView view;
    if (!m_workspace) {
        view.status = QObject::tr("No workspace is open.");
        return view;
    }
    const AcademicRequestBuild build = buildAcademicRequest(*this, *m_workspace, availableMinutes,
                                                            objectiveFor(objectiveId));
    const QDateTime now = QDateTime::currentDateTime();
    const application::PlanningPipelineRequest request =
        buildPipelineRequest(build, *m_workspace, now, now.addDays(7));
    std::map<std::string, std::string> titles;
    for (const auto &assessment : build.request.assessments) {
        titles[assessment.id] = assessment.title;
    }
    return preparationRunViewFrom(titles, request.preparation, application::runPlanningPipeline(request));
}

namespace {

PreparationRunView preparationRunViewFrom(const std::map<std::string, std::string> &titles,
                                          const application::PreparationRequest &preparation,
                                          const application::PlanningPipelineResult &result)
{
    PreparationRunView view;
    view.available = true;
    view.objectiveLabel = QString::fromStdString(result.allocation.objectiveLabel);
    view.status = QString::fromLatin1(core::toString(result.status));
    view.statusDetail = QString::fromStdString(result.statusDetail);
    view.feasibility = QString::fromStdString(application::toString(result.allocation.feasibility));
    view.executable = result.executable;
    view.revisions = result.revisions;
    view.objectiveValue = result.allocation.objectiveValue;

    for (const auto& entry : result.allocation.entries) {
        PreparationAllocationView allocation;
        allocation.assessmentId = QString::fromStdString(entry.assessmentId);
        const auto title = titles.find(entry.assessmentId);
        allocation.title = title == titles.end() ? QString::fromStdString(entry.assessmentId)
                                                : QString::fromStdString(title->second);
        allocation.allocatedMinutes = static_cast<int>(entry.allocated.minutes());
        allocation.baseScore = entry.baseScoreFraction;
        allocation.score = entry.scoreFraction;
        allocation.courseGradePoints = entry.courseGradePoints;
        allocation.nextMarginal = entry.nextMarginal;
        view.allocation.push_back(allocation);
    }
    for (const auto& session : result.schedule.sessions) {
        ScheduleEntry entry;
        entry.id = QString::fromStdString(session.id);
        entry.title = titleForActivity(titles, session.activityId);
        const QDateTime start = QDateTime::fromSecsSinceEpoch(session.interval.begin().time_since_epoch().count());
        entry.date = start.date();
        entry.start = start.time();
        entry.durationMinutes = static_cast<int>(session.effort.minutes());
        entry.kind = QObject::tr("Preparation");
        entry.locked = false;
        view.placed.push_back(entry);
    }
    const int errors = result.validation.count(scheduling::IssueSeverity::Error);
    const int warnings = result.validation.count(scheduling::IssueSeverity::Warning);
    view.validationVerdict = errors == 0
        ? QObject::tr("Passed independent validation (%1 warning(s)).").arg(warnings)
        : QObject::tr("Failed independent validation: %1 error(s), %2 warning(s).").arg(errors).arg(warnings);
    for (const auto& issue : result.validation.issues) {
        view.validationIssues.push_back(QStringLiteral("[%1] %2 %3")
                                            .arg(QString::fromStdString(issue.code),
                                                 QString::fromStdString(issue.message),
                                                 QString::fromStdString(issue.entityId))
                                            .trimmed());
    }
    for (const auto& unallocated : result.remaining) {
        view.remaining.append({titleForActivity(titles, unallocated.activityId),
                               static_cast<int>(unallocated.remaining.minutes())});
    }
    const auto& plan = result.allocation;
    for (const auto& action : plan.actions) {
        view.actions.push_back(PreparationActionView{QString::fromStdString(action.assessmentId),
                                                     QString::fromStdString(action.description),
                                                     static_cast<int>(action.minutes.minutes())});
    }
    for (const auto& topic : plan.learningTopics) {
        QStringList courses;
        for (const auto& id : topic.assessmentIds) {
            courses << QString::fromStdString(id);
        }
        view.topics << QObject::tr("%1 (lowest mastery %2; used by %3)")
                          .arg(QString::fromStdString(topic.topic))
                          .arg(topic.mastery * 100.0, 0, 'f', 0)
                          .arg(courses.join(QStringLiteral(", ")));
    }
    for (const auto& consequence : plan.consequences) {
        view.consequences << QString::fromStdString(consequence.description);
    }
    for (const auto& risk : plan.residualRisks) {
        view.residualRisks << QString::fromStdString(risk.description);
    }
    for (const auto& recovery : plan.recoveryOpportunities) {
        view.recoveryOpportunities << QString::fromStdString(recovery.description);
    }
    for (const auto& assumption : plan.assumptions) {
        view.assumptions << QString::fromStdString(assumption);
    }
    for (const auto& missing : plan.missingInformationPrompts) {
        view.missingInformation << QString::fromStdString(missing);
    }
    for (const auto& sacrifice : plan.sacrificeNotes) {
        view.sacrifices << QString::fromStdString(sacrifice);
    }
    for (const auto& alternative : plan.alternativeSummaries) {
        view.alternativeSummaries << QString::fromStdString(alternative);
    }
    for (const auto& sensitivity : plan.sensitivity) {
        view.sensitivity.push_back(PreparationSensitivityView{
            QString::fromStdString(sensitivity.assumption), sensitivity.from, sensitivity.to,
            QString::fromStdString(sensitivity.outcome)});
    }
    for (const auto& session : plan.suggestedSessions) {
        PreparationSessionView suggestion;
        suggestion.assessmentId = QString::fromStdString(session.assessmentId);
        const auto title = titles.find(session.assessmentId);
        suggestion.title = title == titles.end() ? QString::fromStdString(session.assessmentId)
                                                : QString::fromStdString(title->second);
        suggestion.minutes = static_cast<int>(session.minutes.minutes());
        suggestion.rationale = QString::fromStdString(session.rationale);
        view.suggestedSessions.push_back(suggestion);
    }
    view.confidence =
        confidenceReportView(decisions::buildConfidenceReport(preparationConfidenceInputs(preparation, result)));
    return view;
}

} // namespace

PreparationFrontierView ApplicationWorkspaceFacade::preparationFrontier(int availableMinutes,
                                                                        const QString &objectiveId) const
{
    PreparationFrontierView view;
    if (!m_workspace) {
        view.note = QObject::tr("No workspace is open.");
        return view;
    }
    const AcademicRequestBuild build = buildAcademicRequest(*this, *m_workspace, availableMinutes,
                                                            objectiveFor(objectiveId));
    const int maximum = std::max(availableMinutes + 60, 60);
    const int step = std::max(15, (maximum / 10 / 15) * 15);
    const auto points = application::preparationFrontier(build.request, core::Duration::fromMinutes(maximum),
                                                         core::Duration::fromMinutes(step));
    for (const auto& point : points) {
        view.points.push_back(PreparationFrontierPointView{
            static_cast<int>(point.budget.minutes()), point.objectiveValue,
            static_cast<int>(point.allocatedTotal.minutes()), point.nextMarginal, point.solved});
    }
    view.note = QObject::tr("Every point re-solves the same formulation at that budget; the frontier is not interpolated.");
    return view;
}

// --- background jobs -------------------------------------------------------

int ApplicationWorkspaceFacade::startPreparationRun(int availableMinutes, const QString &objectiveId)
{
    if (!m_workspace || !m_backgroundJobs) {
        return 0;
    }
    const AcademicRequestBuild build =
        buildAcademicRequest(*this, *m_workspace, availableMinutes, objectiveFor(objectiveId));
    const QDateTime now = QDateTime::currentDateTime();
    application::PlanningPipelineRequest request =
        buildPipelineRequest(build, *m_workspace, now, now.addDays(7));
    std::map<std::string, std::string> titles;
    for (const auto &assessment : build.request.assessments) {
        titles[assessment.id] = assessment.title;
    }
    const application::StateRevision revision = m_workspace->revision();
    const application::JobSnapshot snapshot{
        revision, "academic preparation at revision " + std::to_string(revision.value())};
    auto job = m_backgroundJobs->runner->submit<BackgroundJobs::Payload>(
        snapshot,
        [request = std::move(request), titles](application::JobContext &context)
            -> core::Result<BackgroundJobs::Payload> {
            application::PlanningPipelineRequest runnable = request;
            runnable.cancelled = [&context] { return context.cancellation.requested(); };
            runnable.progress = [&context](double fraction, const std::string &detail) {
                context.progress.report(fraction, detail);
            };
            const application::PlanningPipelineResult result = application::runPlanningPipeline(runnable);
            if (result.status == core::SolverStatus::Cancelled) {
                return core::makeError(core::ErrorCode::Cancelled, "the preparation run was cancelled");
            }
            BackgroundJobs::Payload payload;
            payload.isPreparationRun = true;
            payload.run = preparationRunViewFrom(titles, runnable.preparation, result);
            return payload;
        });
    std::lock_guard lock(m_backgroundJobs->mutex);
    const int id = m_backgroundJobs->nextId++;
    BackgroundJobs::Record record;
    record.view.id = id;
    record.view.running = true;
    record.job = std::move(job);
    m_backgroundJobs->records.emplace(id, std::move(record));
    return id;
}

int ApplicationWorkspaceFacade::startPreparationFrontier(int availableMinutes, const QString &objectiveId)
{
    if (!m_workspace || !m_backgroundJobs) {
        return 0;
    }
    const AcademicRequestBuild build =
        buildAcademicRequest(*this, *m_workspace, availableMinutes, objectiveFor(objectiveId));
    const int maximum = std::max(availableMinutes + 60, 60);
    const int step = std::max(15, (maximum / 10 / 15) * 15);
    application::PreparationRequest request = build.request;
    const application::StateRevision revision = m_workspace->revision();
    const application::JobSnapshot snapshot{
        revision, "preparation frontier at revision " + std::to_string(revision.value())};
    auto job = m_backgroundJobs->runner->submit<BackgroundJobs::Payload>(
        snapshot,
        [request = std::move(request), maximum, step](application::JobContext &context)
            -> core::Result<BackgroundJobs::Payload> {
            const auto points = application::preparationFrontier(
                request, core::Duration::fromMinutes(maximum), core::Duration::fromMinutes(step),
                [&context] { return context.cancellation.requested(); },
                [&context](double fraction) {
                    context.progress.report(fraction, "Re-solving the frontier at each budget");
                });
            if (context.cancellation.requested()) {
                return core::makeError(core::ErrorCode::Cancelled, "the frontier sweep was cancelled");
            }
            BackgroundJobs::Payload payload;
            payload.isFrontier = true;
            for (const auto &point : points) {
                payload.frontier.points.push_back(PreparationFrontierPointView{
                    static_cast<int>(point.budget.minutes()), point.objectiveValue,
                    static_cast<int>(point.allocatedTotal.minutes()), point.nextMarginal, point.solved});
            }
            payload.frontier.note = QObject::tr(
                "Every point re-solves the same formulation at that budget; the frontier is not interpolated.");
            return payload;
        });
    std::lock_guard lock(m_backgroundJobs->mutex);
    const int id = m_backgroundJobs->nextId++;
    BackgroundJobs::Record record;
    record.view.id = id;
    record.view.running = true;
    record.job = std::move(job);
    m_backgroundJobs->records.emplace(id, std::move(record));
    return id;
}

int ApplicationWorkspaceFacade::startExternalImport(const QString &path)
{
#ifndef EQUILORIEN_HAS_INTEROP
    Q_UNUSED(path);
    return 0;
#else
    if (!m_workspace || !m_backgroundJobs) {
        return 0;
    }
    if (m_workspace->readOnly()) {
        return 0;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return 0;
    }
    const QByteArray content = file.readAll();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != QLatin1String("ics") && suffix != QLatin1String("csv")) {
        return 0;
    }
    const QtTimeZoneConverter converter;
    const std::string sourceName = path.toStdString();
    const application::StateRevision revision = m_workspace->revision();
    const application::JobSnapshot snapshot{
        revision, "external import at revision " + std::to_string(revision.value())};
    auto job = m_backgroundJobs->runner->submit<BackgroundJobs::Payload>(
        snapshot,
        [content, suffix, sourceName, converter](application::JobContext &context)
            -> core::Result<BackgroundJobs::Payload> {
            context.progress.report(0.2, "Parsing the imported file");
            BackgroundJobs::Payload payload;
            payload.isImport = true;
            if (suffix == QLatin1String("ics")) {
                interoperability::IcsImportOptions options;
                options.timeZoneConverter = &converter;
                options.floatingTimeZone = "UTC";
                options.sourceName = sourceName;
                const auto imported = interoperability::importIcs(content.toStdString(), options);
                if (!imported) {
                    return imported.error();
                }
                for (const auto &event : imported.value().events) {
                    if (!event.start.instant) {
                        continue;
                    }
                    persistence::CalendarEventRecord record;
                    record.title = event.summary;
                    record.description = event.description;
                    record.location = event.location;
                    record.startsAt = *event.start.instant;
                    record.endsAt = record.startsAt + std::chrono::minutes(60);
                    if (event.end && event.end->instant) {
                        record.endsAt = *event.end->instant;
                    } else if (event.duration) {
                        record.endsAt = record.startsAt + std::chrono::seconds(event.duration->seconds());
                    }
                    record.allDay = event.isAllDay();
                    record.externalUid = event.uid;
                    record.externalSource = sourceName;
                    payload.events.push_back(std::move(record));
                }
            } else {
                const auto table = interoperability::parseCsv(content.toStdString());
                if (!table) {
                    return table.error();
                }
                interoperability::CsvImportOptions options;
                options.defaultTimeZone = "UTC";
                options.timeZoneConverter = &converter;
                bool hasTitle = false;
                bool hasStartDate = false;
                for (std::size_t index = 0; index < table.value().header.size(); ++index) {
                    const QString name = QString::fromStdString(table.value().header[index]).trimmed().toLower();
                    interoperability::CsvField field = interoperability::CsvField::Ignore;
                    if (name == QLatin1String("title") || name == QLatin1String("summary")
                        || name == QLatin1String("name")) {
                        field = interoperability::CsvField::Title;
                    } else if (name == QLatin1String("date") || name == QLatin1String("start date")
                               || name == QLatin1String("startdate")) {
                        field = interoperability::CsvField::StartDate;
                    } else if (name == QLatin1String("start") || name == QLatin1String("start time")
                               || name == QLatin1String("starttime")) {
                        field = interoperability::CsvField::StartTime;
                    } else if (name == QLatin1String("end date") || name == QLatin1String("enddate")) {
                        field = interoperability::CsvField::EndDate;
                    } else if (name == QLatin1String("end") || name == QLatin1String("end time")
                               || name == QLatin1String("endtime")) {
                        field = interoperability::CsvField::EndTime;
                    } else if (name == QLatin1String("location")) {
                        field = interoperability::CsvField::Location;
                    } else if (name == QLatin1String("notes") || name == QLatin1String("description")) {
                        field = interoperability::CsvField::Notes;
                    } else if (name == QLatin1String("uid")) {
                        field = interoperability::CsvField::Uid;
                    }
                    if (field != interoperability::CsvField::Ignore) {
                        options.mapping.push_back({field, static_cast<int>(index), {}});
                        hasTitle = hasTitle || field == interoperability::CsvField::Title;
                        hasStartDate = hasStartDate || field == interoperability::CsvField::StartDate;
                    }
                }
                if (!hasTitle || !hasStartDate) {
                    return core::makeError(core::ErrorCode::Parse,
                                           "the CSV needs a title and a start date column");
                }
                const auto preview =
                    interoperability::previewCsv(table.value(), options, table.value().rows.size());
                if (!preview) {
                    return preview.error();
                }
                for (const auto &row : preview.value().rows) {
                    if (!row.event.startDate) {
                        continue;
                    }
                    const QDate date(row.event.startDate->year, row.event.startDate->month,
                                     row.event.startDate->day);
                    const QTime time = row.event.startTime
                        ? QTime(row.event.startTime->hour, row.event.startTime->minute, row.event.startTime->second)
                        : QTime(0, 0);
                    persistence::CalendarEventRecord record;
                    record.title = row.event.title;
                    record.location = row.event.location;
                    record.description = row.event.notes;
                    record.startsAt = instantAt(date, time);
                    record.endsAt = record.startsAt + std::chrono::minutes(60);
                    if (row.event.endDate) {
                        const QDate endDate(row.event.endDate->year, row.event.endDate->month,
                                            row.event.endDate->day);
                        const QTime endTime = row.event.endTime
                            ? QTime(row.event.endTime->hour, row.event.endTime->minute, row.event.endTime->second)
                            : time;
                        const core::Instant endsAt = instantAt(endDate, endTime);
                        if (endsAt > record.startsAt) {
                            record.endsAt = endsAt;
                        }
                    }
                    record.allDay = row.event.allDay;
                    record.externalUid = row.event.uid;
                    record.externalSource = sourceName;
                    payload.events.push_back(std::move(record));
                }
            }
            context.progress.report(0.9, "The import was parsed");
            return payload;
        });
    std::lock_guard lock(m_backgroundJobs->mutex);
    const int id = m_backgroundJobs->nextId++;
    BackgroundJobs::Record record;
    record.view.id = id;
    record.view.running = true;
    record.job = std::move(job);
    m_backgroundJobs->records.emplace(id, std::move(record));
    return id;
#endif
}

int ApplicationWorkspaceFacade::startBackupVerification(const QString &path)
{
    if (!m_backgroundJobs) {
        return 0;
    }
    const std::string target = path.toStdString();
    const application::JobSnapshot snapshot{application::StateRevision::initial(),
                                            "backup verification of " + target};
    auto job = m_backgroundJobs->runner->submit<BackgroundJobs::Payload>(
        snapshot,
        [target](application::JobContext &context) -> core::Result<BackgroundJobs::Payload> {
            context.progress.report(0.3, "Checking the backup file");
            BackgroundJobs::Payload payload;
            payload.isBackupVerification = true;
            const auto report = persistence::integrityCheck(target);
            if (!report) {
                return report.error();
            }
            payload.text = QString::fromStdString(report.value());
            context.progress.report(1.0, "The integrity check finished");
            return payload;
        });
    std::lock_guard lock(m_backgroundJobs->mutex);
    const int id = m_backgroundJobs->nextId++;
    BackgroundJobs::Record record;
    record.view.id = id;
    record.view.running = true;
    record.job = std::move(job);
    m_backgroundJobs->records.emplace(id, std::move(record));
    return id;
}

BackgroundJobView ApplicationWorkspaceFacade::backgroundJob(int jobId) const
{
    if (!m_backgroundJobs) {
        return {};
    }
    std::lock_guard lock(m_backgroundJobs->mutex);
    const auto found = m_backgroundJobs->records.find(jobId);
    if (found == m_backgroundJobs->records.end()) {
        BackgroundJobView view;
        view.id = jobId;
        view.failed = true;
        view.error = QObject::tr("Unknown background job.");
        return view;
    }
    BackgroundJobs::Record &record = found->second;
    if (!record.view.running) {
        return record.view;
    }
    const auto result = record.job->tryResult();
    if (!result) {
        record.view.progress = record.job->progress();
        record.view.detail = QString::fromStdString(record.job->progressDetail());
        return record.view;
    }
    record.view.progress = result->progress;
    record.view.running = false;
    switch (result->state) {
    case application::JobState::Completed: {
        const bool stale = m_workspace && result->snapshot.revision != m_workspace->revision();
        if (stale) {
            record.view.stale = true;
            record.view.error =
                QObject::tr("The workspace changed while the job ran; its result was discarded.");
        } else if (result->value) {
            record.payload = *result->value;
            record.resultReady = true;
            record.view.completed = true;
        }
        break;
    }
    case application::JobState::Cancelled:
        record.view.cancelled = true;
        break;
    case application::JobState::Failed:
        record.view.failed = true;
        record.view.error = result->error ? QString::fromStdString(result->error->message)
                                          : QObject::tr("The background job failed.");
        break;
    case application::JobState::Running:
        break;
    }
    return record.view;
}

void ApplicationWorkspaceFacade::cancelBackgroundJob(int jobId)
{
    if (!m_backgroundJobs) {
        return;
    }
    std::lock_guard lock(m_backgroundJobs->mutex);
    const auto found = m_backgroundJobs->records.find(jobId);
    if (found != m_backgroundJobs->records.end()) {
        found->second.job->cancel();
    }
}

PreparationRunView ApplicationWorkspaceFacade::preparationRunResult(int jobId) const
{
    if (!m_backgroundJobs) {
        return {};
    }
    std::lock_guard lock(m_backgroundJobs->mutex);
    const auto found = m_backgroundJobs->records.find(jobId);
    if (found == m_backgroundJobs->records.end() || !found->second.resultReady
        || !found->second.payload.isPreparationRun) {
        return {};
    }
    return found->second.payload.run;
}

PreparationFrontierView ApplicationWorkspaceFacade::preparationFrontierResult(int jobId) const
{
    if (!m_backgroundJobs) {
        return {};
    }
    std::lock_guard lock(m_backgroundJobs->mutex);
    const auto found = m_backgroundJobs->records.find(jobId);
    if (found == m_backgroundJobs->records.end() || !found->second.resultReady
        || !found->second.payload.isFrontier) {
        return {};
    }
    return found->second.payload.frontier;
}

QString ApplicationWorkspaceFacade::externalImportResult(int jobId)
{
    if (!m_workspace || !m_backgroundJobs) {
        return QObject::tr("No workspace is open.");
    }
    BackgroundJobs::Payload payload;
    {
        std::lock_guard lock(m_backgroundJobs->mutex);
        const auto found = m_backgroundJobs->records.find(jobId);
        if (found == m_backgroundJobs->records.end() || !found->second.resultReady
            || !found->second.payload.isImport) {
            return QObject::tr("The import has not finished.");
        }
        payload = found->second.payload;
    }
    // Writing happens on the GUI thread: the worker only parsed the file.
    int added = 0;
    for (const auto &event : payload.events) {
        const auto stored = m_workspace->addEvent(event);
        if (!stored) {
            return errorText(stored.error());
        }
        ++added;
    }
    return added == 0 ? QObject::tr("No dated records were found in that file.") : QString();
}

QString ApplicationWorkspaceFacade::backupVerificationResult(int jobId) const
{
    if (!m_backgroundJobs) {
        return {};
    }
    std::lock_guard lock(m_backgroundJobs->mutex);
    const auto found = m_backgroundJobs->records.find(jobId);
    if (found == m_backgroundJobs->records.end() || !found->second.resultReady
        || !found->second.payload.isBackupVerification) {
        return {};
    }
    return found->second.payload.text;
}

QList<CourseGoalView> ApplicationWorkspaceFacade::courseGoals() const
{
    QList<CourseGoalView> views;
    if (!m_workspace) {
        return views;
    }
    for (const CourseSummary& course : courses()) {
        const auto stored = m_workspace->preference(kGoalsKeyPrefix + course.id.toStdString(), "");
        if (!stored || stored.value().empty()) {
            continue;
        }
        const auto goal = application::decodeCourseGoal(stored.value());
        if (!goal) {
            continue;
        }
        CourseGoalView view;
        view.courseId = course.id;
        view.courseLabel = course.code.isEmpty() ? course.title : course.code;
        view.targetPercent = goal.value().targetPercent;
        view.minimumPercent = goal.value().minimumPercent;
        view.mode = QString::fromLatin1(application::toString(goal.value().mode));
        view.importance = goal.value().importance;
        views.push_back(view);
    }
    return views;
}

QString ApplicationWorkspaceFacade::saveCourseGoal(const CourseGoalView &goal)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (goal.courseId.isEmpty()) {
        return QObject::tr("Choose a course.");
    }
    if (goal.targetPercent < 0.0 || goal.targetPercent > 100.0 || goal.minimumPercent < 0.0 ||
        goal.minimumPercent > 100.0) {
        return QObject::tr("Grades are percentages between 0 and 100.");
    }
    if (goal.minimumPercent > goal.targetPercent) {
        return QObject::tr("The minimum grade cannot exceed the target grade.");
    }
    application::CourseGoal stored;
    stored.courseId = goal.courseId.toStdString();
    stored.targetPercent = goal.targetPercent;
    stored.minimumPercent = goal.minimumPercent;
    stored.mode = application::courseGoalModeFromString(goal.mode.toStdString());
    stored.importance = std::clamp(goal.importance, 0.0, 1.0);
    const auto status = m_workspace->setPreference(kGoalsKeyPrefix + stored.courseId,
                                                  application::encodeCourseGoal(stored));
    return status ? QString() : errorText(status.error());
}

QString ApplicationWorkspaceFacade::removeCourseGoal(const QString &courseId)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto status = m_workspace->setPreference(kGoalsKeyPrefix + courseId.toStdString(), "");
    return status ? QString() : errorText(status.error());
}

QList<TopicMasteryView> ApplicationWorkspaceFacade::topicMastery() const
{
    QList<TopicMasteryView> views;
    if (!m_workspace) {
        return views;
    }
    for (const auto& observation : readTopicObservations(*m_workspace)) {
        views.push_back(TopicMasteryView{QString::fromStdString(observation.courseId),
                                         QString::fromStdString(observation.topic), observation.mastery,
                                         QString::fromStdString(observation.observedAt)});
    }
    return views;
}

QString ApplicationWorkspaceFacade::saveTopicMastery(const QString &courseId, const QString &topic,
                                                     double mastery)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (courseId.isEmpty() || topic.trimmed().isEmpty()) {
        return QObject::tr("Choose a course and enter a topic.");
    }
    if (mastery < 0.0 || mastery > 1.0) {
        return QObject::tr("Mastery is a fraction between 0 and 1.");
    }
    auto observations = readTopicObservations(*m_workspace);
    const std::string course = courseId.toStdString();
    const std::string name = topic.trimmed().toStdString();
    bool replaced = false;
    for (auto& observation : observations) {
        if (observation.courseId == course && observation.topic == name) {
            observation.mastery = mastery;
            observation.observedAt = QDate::currentDate().toString(Qt::ISODate).toStdString();
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        observations.push_back(application::TopicMasteryObservation{
            course, name, mastery, QDate::currentDate().toString(Qt::ISODate).toStdString()});
    }
    std::vector<std::string> records;
    for (const auto& observation : observations) {
        records.push_back(application::encodeTopicMastery(observation));
    }
    const auto status = m_workspace->setPreference(kTopicsKey, joinAcademicRecords(records));
    return status ? QString() : errorText(status.error());
}

QList<SharedTopicView> ApplicationWorkspaceFacade::sharedTopics() const
{
    QList<SharedTopicView> views;
    if (!m_workspace) {
        return views;
    }
    for (const auto& topic : application::groupSharedTopics(readTopicObservations(*m_workspace))) {
        SharedTopicView view;
        view.topic = QString::fromStdString(topic.topic);
        for (const auto& course : topic.courseIds) {
            view.courseIds << QString::fromStdString(course);
        }
        view.lowestMastery = topic.lowestMastery;
        views.push_back(view);
    }
    return views;
}

SpacingPreferenceView ApplicationWorkspaceFacade::spacingPreference() const
{
    SpacingPreferenceView view;
    if (!m_workspace) {
        return view;
    }
    const auto number = [this](const char* key, double fallback) {
        const auto stored = m_workspace->preference(key, "");
        return stored && !stored.value().empty() ? QString::fromStdString(stored.value()).toDouble() : fallback;
    };
    view.minimumSessionMinutes = static_cast<int>(number("academic.spacing.minimum", view.minimumSessionMinutes));
    view.maximumSessionMinutes = static_cast<int>(number("academic.spacing.maximum", view.maximumSessionMinutes));
    view.minimumGapMinutes = static_cast<int>(number("academic.spacing.gap", view.minimumGapMinutes));
    view.maximumSessionsPerDay = static_cast<int>(number("academic.spacing.sessions", view.maximumSessionsPerDay));
    return view;
}

QString ApplicationWorkspaceFacade::saveSpacingPreference(const SpacingPreferenceView &preference)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (preference.minimumSessionMinutes <= 0 || preference.maximumSessionMinutes < preference.minimumSessionMinutes ||
        preference.minimumGapMinutes < 0 || preference.maximumSessionsPerDay <= 0) {
        return QObject::tr("Sessions need a positive minimum, a maximum at least as large, and at least one per day.");
    }
    const std::pair<const char*, int> values[] = {
        {"academic.spacing.minimum", preference.minimumSessionMinutes},
        {"academic.spacing.maximum", preference.maximumSessionMinutes},
        {"academic.spacing.gap", preference.minimumGapMinutes},
        {"academic.spacing.sessions", preference.maximumSessionsPerDay},
    };
    for (const auto& [key, value] : values) {
        if (const auto status = m_workspace->setPreference(key, std::to_string(value)); !status) {
            return errorText(status.error());
        }
    }
    return {};
}

QStringList ApplicationWorkspaceFacade::preparationPlacement(int totalMinutes) const
{
    QStringList lines;
    if (!m_workspace) {
        return lines;
    }
    const SpacingPreferenceView stored = spacingPreference();
    application::SpacingPreference spacing;
    spacing.minimumSessionMinutes = stored.minimumSessionMinutes;
    spacing.maximumSessionMinutes = stored.maximumSessionMinutes;
    spacing.minimumGapMinutes = stored.minimumGapMinutes;
    spacing.maximumSessionsPerDay = stored.maximumSessionsPerDay;
    for (const auto& block : application::distributePreparation(core::Duration::fromMinutes(totalMinutes),
                                                               spacing, 7)) {
        lines << QObject::tr("Day %1: %2 min session, starting %3 min into the day")
                     .arg(block.dayIndex + 1)
                     .arg(block.minutes, 0, 'f', 0)
                     .arg(block.startsAfterMinutes, 0, 'f', 0);
    }
    if (lines.isEmpty()) {
        lines << QObject::tr("No preparation time to place.");
    }
    return lines;
}

QList<PreferenceQuestionView> ApplicationWorkspaceFacade::preferenceQuestions() const
{
    QList<PreferenceQuestionView> views;
    for (const auto& question : application::preferenceQuestionsForObjectives()) {
        views.push_back(PreferenceQuestionView{QString::fromStdString(question.leftOption),
                                               QString::fromStdString(question.rightOption),
                                               QString::fromStdString(question.consequence)});
    }
    return views;
}

QList<PreferenceStatementView> ApplicationWorkspaceFacade::preferences() const
{
    QList<PreferenceStatementView> views;
    if (!m_workspace) {
        return views;
    }
    for (const auto& statement : readPreferenceStatements(*m_workspace)) {
        PreferenceStatementView view;
        view.kind = QString::fromLatin1(application::toString(statement.kind));
        view.left = QString::fromStdString(statement.leftOption);
        view.right = QString::fromStdString(statement.rightOption);
        view.chosen = QString::fromStdString(statement.chosenOption);
        view.subject = QString::fromStdString(statement.subject);
        view.value = statement.value;
        view.scope = QString::fromStdString(statement.scope);
        views.push_back(view);
    }
    return views;
}

QString ApplicationWorkspaceFacade::savePreference(const PreferenceStatementView &preference)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    application::PreferenceStatement statement;
    if (preference.kind == QLatin1String("pairwise")) {
        statement.kind = application::PreferenceKind::PairwiseChoice;
    } else if (preference.kind == QLatin1String("minimum")) {
        statement.kind = application::PreferenceKind::MinimumAcceptableOutcome;
        if (preference.subject.isEmpty()) {
            return QObject::tr("Choose the assessment this minimum applies to.");
        }
        if (preference.value < 0.0 || preference.value > 1.0) {
            return QObject::tr("A minimum acceptable outcome is a score fraction between 0 and 1.");
        }
    } else if (preference.kind == QLatin1String("protected")) {
        statement.kind = application::PreferenceKind::ProtectedAllocation;
        if (preference.subject.isEmpty()) {
            return QObject::tr("Choose the assessment this protected time applies to.");
        }
        if (preference.value < 0.0) {
            return QObject::tr("Protected time cannot be negative.");
        }
    } else {
        return QObject::tr("Unknown preference kind.");
    }
    statement.leftOption = preference.left.toStdString();
    statement.rightOption = preference.right.toStdString();
    statement.chosenOption = preference.chosen.toStdString();
    statement.subject = preference.subject.toStdString();
    statement.value = preference.value;
    statement.scope = preference.scope.isEmpty() ? "permanent" : preference.scope.toStdString();
    auto statements = readPreferenceStatements(*m_workspace);
    statements.push_back(statement);
    return writePreferenceStatements(*m_workspace, statements);
}

QString ApplicationWorkspaceFacade::removePreference(int index)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    auto statements = readPreferenceStatements(*m_workspace);
    if (index < 0 || index >= static_cast<int>(statements.size())) {
        return QObject::tr("Select a stored preference first.");
    }
    statements.erase(statements.begin() + index);
    return writePreferenceStatements(*m_workspace, statements);
}

CounterfactualOutcomeView ApplicationWorkspaceFacade::runCounterfactual(
    const CounterfactualRequestView &view) const
{
    CounterfactualOutcomeView outcome;
    outcome.operation = view.operation;
    outcome.subject = view.subject;
    if (!m_workspace) {
        outcome.conclusion = QObject::tr("No workspace is open.");
        return outcome;
    }
    const AcademicRequestBuild build = buildAcademicRequest(*this, *m_workspace, 120,
                                                            application::PreparationObjective::MaximizeExpectedPerformance);
    const QDateTime now = QDateTime::currentDateTime();
    application::PlanningPipelineRequest request = buildPipelineRequest(build, *m_workspace, now, now.addDays(7));
    if (view.protectedFrom.isValid() && view.protectedTo.isValid() && view.protectedTo > view.protectedFrom) {
        scheduling::ProtectedWindow window;
        window.id = view.protectedWindowId.isEmpty() ? "user-window" : view.protectedWindowId.toStdString();
        window.interval = core::Interval{
            core::Instant(std::chrono::seconds(view.protectedFrom.toSecsSinceEpoch())),
            core::Instant(std::chrono::seconds(view.protectedTo.toSecsSinceEpoch()))};
        window.reason = "user protected window";
        window.hard = true;
        request.schedule.protectedWindows.push_back(window);
    }

    application::CounterfactualQuery query;
    if (view.operation == QLatin1String("additional-time")) {
        query.operation = application::CounterfactualOperation::AdditionalTime;
    } else if (view.operation == QLatin1String("postponement-loss")) {
        query.operation = application::CounterfactualOperation::PostponementLoss;
    } else if (view.operation == QLatin1String("minimum-time-to-resolve")) {
        query.operation = application::CounterfactualOperation::MinimumTimeToResolveConflict;
    } else if (view.operation == QLatin1String("most-influential-responsibility")) {
        query.operation = application::CounterfactualOperation::MostInfluentialResponsibility;
    } else if (view.operation == QLatin1String("target-without-protected-window")) {
        query.operation = application::CounterfactualOperation::TargetWithoutProtectedWindow;
    } else if (view.operation == QLatin1String("unavoidable-workload")) {
        query.operation = application::CounterfactualOperation::UnavoidableWorkload;
    } else {
        outcome.conclusion = QObject::tr("Unknown counterfactual operation.");
        return outcome;
    }
    query.subject = view.subject.toStdString();
    query.amount = core::Duration::fromMinutes(view.amountMinutes);
    query.targetObjective = view.targetObjective;
    query.protectedWindowId = view.protectedWindowId.toStdString();

    const application::CounterfactualOutcome result = application::analyzeCounterfactual(request, query);
    outcome.answered = result.answered;
    outcome.feasible = result.feasible;
    outcome.conclusion = QString::fromStdString(result.conclusion);
    for (const auto& evidence : result.evidence) {
        outcome.evidence << QString::fromStdString(evidence);
    }
    outcome.baselineObjective = result.baselineObjective;
    outcome.alternativeObjective = result.alternativeObjective;
    outcome.objectiveDelta = result.objectiveDelta;
    outcome.amountMinutes = static_cast<int>(result.amount.minutes());
    return outcome;
}


QString ApplicationWorkspaceFacade::updateScenarioChange(
    const QString &scenarioId, int changeIndex, const QString &newValue)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    auto changes = m_workspace->listScenarioChanges(scenarioId.toStdString());
    if (!changes) {
        return errorText(changes.error());
    }
    if (changeIndex < 0 || changeIndex >= static_cast<int>(changes.value().size())) {
        return QObject::tr("Select a stored change first.");
    }
    changes.value()[static_cast<std::size_t>(changeIndex)].newValue = newValue.toStdString();
    const auto stored = m_workspace->replaceScenarioChanges(scenarioId.toStdString(), changes.take());
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::addScenarioChange(
    const QString &scenarioId, const QString &entityKind, const QString &entityId,
    const QString &field, const QString &newValue)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (entityId.isEmpty() || field.isEmpty()) {
        return QObject::tr("Choose an entity and a field.");
    }
    const auto stored = m_workspace->addScenarioChange(
        scenarioId.toStdString(), entityKind.toStdString(), entityId.toStdString(),
        field.toStdString(), newValue.toStdString());
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::resetScenario(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto stored = m_workspace->replaceScenarioChanges(id.toStdString(), {});
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::exportScenarioReport(const QString &id, const QString &path) const
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (path.isEmpty()) {
        return QObject::tr("Choose a file to export to.");
    }
    const auto scenarios = m_workspace->listScenarios();
    if (!scenarios) {
        return errorText(scenarios.error());
    }
    QString name;
    QString statusText;
    for (const auto &scenario : scenarios.value()) {
        if (scenario.id == id.toStdString()) {
            name = QString::fromStdString(scenario.name);
            statusText = QString::fromStdString(scenario.status);
            break;
        }
    }
    if (name.isEmpty()) {
        return QObject::tr("The scenario no longer exists.");
    }
    const auto changes = m_workspace->listScenarioChanges(id.toStdString());
    if (!changes) {
        return errorText(changes.error());
    }

    QString report;
    report += QObject::tr("Equilorien scenario report\n");
    report += QObject::tr("Scenario: %1\n").arg(name);
    report += QObject::tr("Status: %1\n").arg(statusText);
    report += QObject::tr("Changes: %1\n\n").arg(changes.value().size());
    int index = 1;
    for (const auto &change : changes.value()) {
        report += QStringLiteral("%1. %2 %3 %4: %5 -> %6\n")
                      .arg(index++)
                      .arg(QString::fromStdString(change.entityKind),
                           QString::fromStdString(change.entityId),
                           QString::fromStdString(change.fieldName),
                           change.oldValue ? QString::fromStdString(*change.oldValue) : QObject::tr("(none)"),
                           change.newValue ? QString::fromStdString(*change.newValue) : QObject::tr("(none)"));
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        return QObject::tr("Could not write %1.").arg(path);
    }
    file.write(report.toUtf8());
    file.close();
    return {};
}

// --- decisions -------------------------------------------------------------

// --- scenario completion ----------------------------------------------------

namespace {

scenarios::BaselineSnapshot workspaceBaseline(application::Workspace& workspace,
                                              scenarios::EntityDependencyGraph& graph)
{
    scenarios::BaselineSnapshot snapshot(workspace.revision().value());
    const auto entity = [](const char* kind, const std::string& id) {
        return scenarios::EntityRef{kind, id};
    };
    const auto text = [](const std::string& value) { return scenarios::Value::text(value); };

    std::map<std::string, std::vector<std::string>> assessmentsByCourse;
    if (const auto courses = workspace.listCourses()) {
        for (const auto& course : courses.value()) {
            const auto courseRef = entity("course", course.id);
            snapshot.set(courseRef, "title", text(course.title));
            snapshot.set(courseRef, "status", text(course.status));
            snapshot.set(courseRef, "credits", scenarios::Value::decimal(course.credits));
            if (const auto assessments = workspace.listAssessments(course.id)) {
                for (const auto& assessment : assessments.value()) {
                    const auto assessmentRef = entity("assessment", assessment.id);
                    assessmentsByCourse[course.id].push_back(assessment.id);
                    snapshot.set(assessmentRef, "title", text(assessment.title));
                    snapshot.set(assessmentRef, "status", text(assessment.status));
                    snapshot.set(assessmentRef, "weight", scenarios::Value::decimal(assessment.weight));
                    snapshot.set(assessmentRef, "preparationMinutes",
                                 scenarios::Value::integer(assessment.preparationMinutes));
                    if (assessment.dueAt) {
                        const QDateTime due =
                            QDateTime::fromSecsSinceEpoch(assessment.dueAt->time_since_epoch().count());
                        snapshot.set(assessmentRef, "dueAt",
                                     scenarios::Value::date(core::LocalDate{due.date().year(), due.date().month(),
                                                                            due.date().day()}));
                    }
                    if (assessment.targetPercentage) {
                        snapshot.set(assessmentRef, "targetPercentage",
                                     scenarios::Value::decimal(*assessment.targetPercentage));
                    }
                    graph.addEdge(scenarios::DomainEdge{courseRef, assessmentRef, "course owns assessment", false});
                    graph.addEdge(
                        scenarios::DomainEdge{assessmentRef, courseRef, "assessment belongs to course grade", false});
                    if (assessment.courseId != course.id) {
                        graph.addEdge(scenarios::DomainEdge{assessmentRef, entity("course", assessment.courseId),
                                                           "graded in course", false});
                    }
                }
            }
            // Two assessments of one course share the course's learning topics:
            // a soft relationship, so its effects are reported as inferred.
            const auto topics = readTopicObservations(workspace);
            for (const auto& observation : topics) {
                if (observation.courseId != course.id) {
                    continue;
                }
                const auto& ids = assessmentsByCourse[course.id];
                for (const auto& left : ids) {
                    for (const auto& right : ids) {
                        if (left == right) {
                            continue;
                        }
                        graph.addEdge(scenarios::DomainEdge{entity("assessment", left),
                                                           entity("assessment", right),
                                                           "shares learning topic '" + observation.topic + "'", true});
                    }
                }
            }
        }
    }
    if (const auto responsibilities = workspace.listResponsibilities(10000)) {
        for (const auto& responsibility : responsibilities.value()) {
            const auto ref = entity("responsibility", responsibility.id.value());
            snapshot.set(ref, "title", text(responsibility.title));
            snapshot.set(ref, "status", text(responsibilities::toString(responsibility.status)));
            snapshot.set(ref, "category", text(responsibility.categoryId));
        }
    }
    return snapshot;
}

} // namespace

QList<ScenarioTemplateView> ApplicationWorkspaceFacade::scenarioTemplates() const
{
    QList<ScenarioTemplateView> views;
    for (const auto& scenarioTemplate : scenarios::builtInScenarioTemplates()) {
        ScenarioTemplateView view;
        view.id = QString::fromStdString(scenarioTemplate.id);
        view.name = QString::fromStdString(scenarioTemplate.name);
        view.description = QString::fromStdString(scenarioTemplate.description);
        for (const auto& field : scenarioTemplate.fields) {
            view.entityKind = QString::fromStdString(field.entityKind);
            view.fieldIds << QString::fromStdString(field.field);
            view.fieldLabels << QString::fromStdString(field.label);
            view.fieldDefaults << QString::fromStdString(field.defaultValue.describe());
            switch (field.kind) {
            case scenarios::ValueKind::Integer: view.fieldKinds << QStringLiteral("integer"); break;
            case scenarios::ValueKind::Decimal: view.fieldKinds << QStringLiteral("decimal"); break;
            case scenarios::ValueKind::Date: view.fieldKinds << QStringLiteral("date"); break;
            case scenarios::ValueKind::Boolean: view.fieldKinds << QStringLiteral("boolean"); break;
            case scenarios::ValueKind::Duration: view.fieldKinds << QStringLiteral("duration"); break;
            default: view.fieldKinds << QStringLiteral("text"); break;
            }
        }
        views.push_back(view);
    }
    return views;
}

QList<ScenarioFieldView> ApplicationWorkspaceFacade::scenarioFields() const
{
    QList<ScenarioFieldView> views;
    for (const auto& definition : scenarios::scenarioFieldDefinitions()) {
        ScenarioFieldView view;
        view.entityKind = QString::fromStdString(definition.entityKind);
        view.field = QString::fromStdString(definition.field);
        view.label = QString::fromStdString(definition.label);
        switch (definition.kind) {
        case scenarios::ValueKind::Boolean: view.kind = QStringLiteral("boolean"); break;
        case scenarios::ValueKind::Integer: view.kind = QStringLiteral("integer"); break;
        case scenarios::ValueKind::Decimal: view.kind = QStringLiteral("decimal"); break;
        case scenarios::ValueKind::String: view.kind = QStringLiteral("text"); break;
        case scenarios::ValueKind::Duration: view.kind = QStringLiteral("duration"); break;
        case scenarios::ValueKind::Date: view.kind = QStringLiteral("date"); break;
        case scenarios::ValueKind::Absent: view.kind = QStringLiteral("text"); break;
        }
        for (const auto& choice : definition.choices) {
            view.choices << QString::fromStdString(choice);
        }
        views.push_back(view);
    }
    return views;
}

QString ApplicationWorkspaceFacade::addScenarioTemplateChange(const QString &scenarioId,
                                                              const QString &templateId,
                                                              const QString &entityId,
                                                              const QStringList &values)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto templates = scenarios::builtInScenarioTemplates();
    const auto found = std::find_if(templates.begin(), templates.end(), [&templateId](const auto& candidate) {
        return QString::fromStdString(candidate.id) == templateId;
    });
    if (found == templates.end()) {
        return QObject::tr("Unknown scenario template.");
    }
    scenarios::EntityDependencyGraph graph;
    const scenarios::BaselineSnapshot baseline = workspaceBaseline(*m_workspace, graph);

    std::map<std::string, std::string> entityIds;
    std::vector<scenarios::Value> typed;
    for (std::size_t index = 0; index < found->fields.size(); ++index) {
        const auto& field = found->fields[index];
        entityIds[field.entityKind] = entityId.toStdString();
        QString raw = index < static_cast<std::size_t>(values.size()) ? values[static_cast<int>(index)] : QString();
        if (raw.isEmpty()) {
            raw = QString::fromStdString(field.defaultValue.describe());
        }
        QString kind = QStringLiteral("text");
        if (field.kind == scenarios::ValueKind::Integer) kind = QStringLiteral("integer");
        else if (field.kind == scenarios::ValueKind::Decimal) kind = QStringLiteral("decimal");
        else if (field.kind == scenarios::ValueKind::Date) kind = QStringLiteral("date");
        typed.push_back(typedValue(kind, raw));
    }
    const auto changes = scenarios::instantiateScenarioTemplate(*found, entityIds, typed, baseline);
    if (changes.empty()) {
        return QObject::tr("The template has no applicable field for the selected entity.");
    }
    for (const auto& change : changes) {
        const auto status = m_workspace->addScenarioChange(
            scenarioId.toStdString(), change.entity.kind, change.entity.id, change.field,
            canonicalValue(change.newValue).toStdString());
        if (!status) {
            return errorText(status.error());
        }
    }
    return {};
}

QList<ScenarioEffectView> ApplicationWorkspaceFacade::scenarioEffects(const QString &scenarioId) const
{
    QList<ScenarioEffectView> views;
    if (!m_workspace) {
        return views;
    }
    const auto stored = m_workspace->listScenarios();
    if (!stored) {
        return views;
    }
    const auto record = std::find_if(stored.value().begin(), stored.value().end(),
                                     [&scenarioId](const auto& candidate) {
                                         return QString::fromStdString(candidate.id) == scenarioId;
                                     });
    if (record == stored.value().end()) {
        return views;
    }
    scenarios::EntityDependencyGraph graph;
    const scenarios::BaselineSnapshot baseline = workspaceBaseline(*m_workspace, graph);
    scenarios::Scenario scenario(record->name, static_cast<scenarios::Revision>(record->baselineRevision));
    const auto changes = m_workspace->listScenarioChanges(scenarioId.toStdString());
    if (!changes) {
        return views;
    }
    for (const auto& change : changes.value()) {
        const auto* definition = scenarios::findScenarioField(change.entityKind, change.fieldName);
        const QString kind = definition == nullptr ? QStringLiteral("text") : [&definition] {
            switch (definition->kind) {
            case scenarios::ValueKind::Integer: return QStringLiteral("integer");
            case scenarios::ValueKind::Decimal: return QStringLiteral("decimal");
            case scenarios::ValueKind::Date: return QStringLiteral("date");
            default: return QStringLiteral("text");
            }
        }();
        const scenarios::Value oldValue = storedValue(kind, change.oldValue.value_or(""));
        const scenarios::Value newValue = storedValue(kind, change.newValue.value_or(""));
        if (oldValue == newValue) {
            continue;
        }
        scenario.edit(scenarios::ScenarioChange{
            scenarios::EntityRef{change.entityKind, change.entityId}, change.fieldName, oldValue, newValue});
    }
    for (const auto& effect : scenarios::analyzeScenarioEffects(scenario, baseline, graph)) {
        ScenarioEffectView view;
        view.entityKind = QString::fromStdString(effect.entity.kind);
        view.entityId = QString::fromStdString(effect.entity.id);
        view.kind = QString::fromLatin1(scenarios::toString(effect.kind));
        view.field = QString::fromStdString(effect.field);
        view.oldValue = QString::fromStdString(effect.oldValue.describe());
        view.newValue = QString::fromStdString(effect.newValue.describe());
        for (const auto& step : effect.causalPath) {
            view.causalPath << QString::fromStdString(step);
        }
        view.explanation = QString::fromStdString(effect.explanation);
        views.push_back(view);
    }
    return views;
}

ScenarioComparisonView ApplicationWorkspaceFacade::compareScenarios(const QString &leftId,
                                                                    const QString &rightId) const
{
    ScenarioComparisonView view;
    if (!m_workspace) {
        view.note = QObject::tr("No workspace is open.");
        return view;
    }
    scenarios::EntityDependencyGraph graph;
    const scenarios::BaselineSnapshot baseline = workspaceBaseline(*m_workspace, graph);
    const auto storedScenarios = m_workspace->listScenarios();
    if (!storedScenarios) {
        view.note = errorText(storedScenarios.error());
        return view;
    }

    const auto buildScenario = [&](const QString &id) -> std::optional<scenarios::Scenario> {
        const auto record = std::find_if(storedScenarios.value().begin(), storedScenarios.value().end(),
                                         [&id](const auto &candidate) {
                                             return QString::fromStdString(candidate.id) == id;
                                         });
        if (record == storedScenarios.value().end()) {
            return std::nullopt;
        }
        const auto changes = m_workspace->listScenarioChanges(id.toStdString());
        if (!changes) {
            return std::nullopt;
        }
        scenarios::Scenario scenario(record->name, static_cast<scenarios::Revision>(record->baselineRevision));
        for (const auto &change : changes.value()) {
            const auto *definition = scenarios::findScenarioField(change.entityKind, change.fieldName);
            const QString kind = definition == nullptr ? QStringLiteral("text") : [&definition] {
                switch (definition->kind) {
                case scenarios::ValueKind::Integer: return QStringLiteral("integer");
                case scenarios::ValueKind::Decimal: return QStringLiteral("decimal");
                case scenarios::ValueKind::Date: return QStringLiteral("date");
                default: return QStringLiteral("text");
                }
            }();
            const scenarios::Value oldValue = storedValue(kind, change.oldValue.value_or(""));
            const scenarios::Value newValue = storedValue(kind, change.newValue.value_or(""));
            if (oldValue != newValue) {
                scenario.edit(scenarios::ScenarioChange{
                    scenarios::EntityRef{change.entityKind, change.entityId}, change.fieldName, oldValue,
                    newValue});
            }
        }
        return scenario;
    };

    const auto dimensionsOf = [](const scenarios::BaselineSnapshot &snapshot, int changes, int conflicts) {
        std::map<std::string, scenarios::Value> dimensions;
        std::set<std::string> assessments;
        std::set<std::string> courses;
        std::set<std::string> responsibilities;
        double weights = 0.0;
        double preparation = 0.0;
        double targets = 0.0;
        int targetCount = 0;
        int openResponsibilities = 0;
        for (const auto &[key, value] : snapshot.entries()) {
            if (key.entity.kind == "assessment") {
                assessments.insert(key.entity.id);
                if (key.field == "weight") {
                    if (const auto number = value.asNumber()) {
                        weights += *number;
                    }
                } else if (key.field == "preparationMinutes") {
                    if (const auto number = value.asNumber()) {
                        preparation += *number;
                    }
                } else if (key.field == "targetPercentage") {
                    if (const auto number = value.asNumber()) {
                        targets += *number;
                        ++targetCount;
                    }
                }
            } else if (key.entity.kind == "course") {
                courses.insert(key.entity.id);
            } else if (key.entity.kind == "responsibility") {
                responsibilities.insert(key.entity.id);
                if (key.field == "status") {
                    const auto status = value.asText();
                    if (status && *status != "completed" && *status != "cancelled" && *status != "archived") {
                        ++openResponsibilities;
                    }
                }
            }
        }
        dimensions["assessment weight total"] = scenarios::Value::decimal(weights);
        dimensions["preparation minutes"] = scenarios::Value::decimal(preparation);
        if (targetCount > 0) {
            dimensions["average target grade"] = scenarios::Value::decimal(targets / targetCount);
        }
        dimensions["open responsibilities"] = scenarios::Value::integer(openResponsibilities);
        dimensions["responsibilities"] =
            scenarios::Value::integer(static_cast<std::int64_t>(responsibilities.size()));
        dimensions["courses"] = scenarios::Value::integer(static_cast<std::int64_t>(courses.size()));
        dimensions["assessments"] = scenarios::Value::integer(static_cast<std::int64_t>(assessments.size()));
        dimensions["direct changes"] = scenarios::Value::integer(changes);
        dimensions["overlay conflicts"] = scenarios::Value::integer(conflicts);
        return dimensions;
    };

    const auto profileOf = [&](const QString &id) -> std::optional<scenarios::ScenarioProfile> {
        scenarios::ScenarioProfile profile;
        if (id.isEmpty()) {
            profile.scenarioId = "baseline";
            for (auto &[dimension, value] : dimensionsOf(baseline, 0, 0)) {
                profile.dimensions[dimension] = value;
            }
            return profile;
        }
        const auto scenario = buildScenario(id);
        if (!scenario) {
            return std::nullopt;
        }
        const scenarios::OverlayResult overlay = scenarios::applyOverlay(baseline, *scenario);
        profile.scenarioId = id.toStdString();
        for (auto &[dimension, value] : dimensionsOf(
                 overlay.derived, static_cast<int>(scenario->changes().size()),
                 static_cast<int>(overlay.conflicts.size()))) {
            profile.dimensions[dimension] = value;
        }
        return profile;
    };
    const auto left = profileOf(leftId);
    const auto right = profileOf(rightId);
    if (!left || !right) {
        view.note = QObject::tr("The selected scenario no longer exists.");
        return view;
    }

    const std::vector<std::string> declared{
        "assessment weight total", "preparation minutes", "average target grade", "open responsibilities",
        "responsibilities",        "courses",             "assessments",           "direct changes",
        "overlay conflicts"};
    for (const auto &comparison : scenarios::compareScenarios(declared, {*left, *right})) {
        ScenarioComparisonRowView row;
        row.dimension = QString::fromStdString(comparison.dimension);
        const scenarios::Value &leftValue = comparison.values[0].value;
        const scenarios::Value &rightValue = comparison.values[1].value;
        row.left = leftValue.isAbsent() ? QString() : QString::fromStdString(leftValue.describe());
        row.right = rightValue.isAbsent() ? QString() : QString::fromStdString(rightValue.describe());
        if (leftValue.isAbsent() || rightValue.isAbsent()) {
            row.kind = QStringLiteral("unavailable");
            row.detail = QObject::tr("No stored data defines this dimension for one of the two scenarios.");
        } else if (comparison.dimension == "direct changes" || comparison.dimension == "overlay conflicts") {
            row.kind = QStringLiteral("direct");
            row.detail = QObject::tr("Read directly from the stored scenario changes.");
        } else if (comparison.dimension == "average target grade") {
            row.kind = QStringLiteral("inferred");
            row.detail = QObject::tr("Derived as the mean of the recorded target grades.");
        } else if (comparison.dimension == "open responsibilities") {
            row.kind = QStringLiteral("propagated");
            row.detail = QObject::tr("A consequence of the changed responsibility statuses.");
        } else {
            row.kind = QStringLiteral("propagated");
            row.detail = QObject::tr("Derived from the effective values after applying the scenario overlay.");
        }
        view.rows.push_back(row);
    }
    view.note = view.rows.isEmpty()
        ? QObject::tr("The two scenarios do not differ on any computed outcome dimension.")
        : QObject::tr("%1 outcome dimension(s) differ. Field-level differences are listed separately.")
              .arg(view.rows.size());
    return view;
}

QList<DecisionAlternativeView> ApplicationWorkspaceFacade::decisionAlternatives() const
{
    QList<DecisionAlternativeView> views;
    if (!m_workspace) {
        return views;
    }
    const auto runs = m_workspace->listDecisionRuns();
    if (!runs) {
        return views;
    }
    for (const auto &run : runs.value()) {
        const auto results = m_workspace->listDecisionResults(run.id);
        if (!results) {
            continue;
        }
        for (const auto &result : results.value()) {
            DecisionAlternativeView view;
            view.runId = QString::fromStdString(run.id);
            view.optionId = QString::fromStdString(result.optionId);
            view.label = QString::fromStdString(result.optionLabel.empty() ? result.optionId : result.optionLabel);
            view.hasScore = result.score.has_value();
            view.score = result.score.value_or(0.0);
            view.hasRank = result.scoreRank.has_value();
            view.rank = result.scoreRank ? static_cast<int>(*result.scoreRank) : 0;
            view.rationale = QString::fromStdString(result.rationale);
            views.push_back(view);
        }
    }
    return views;
}

ConfidenceReportView ApplicationWorkspaceFacade::decisionConfidence(const QString &responsibilityId,
                                                                    const QString &modelId) const
{
    if (!m_workspace || responsibilityId.isEmpty()) {
        return {};
    }
    decisions::ConfidenceInputs inputs;
    inputs.requiredInputs = 5;
    ++inputs.knownInputs; // a subject is selected
    if (!modelId.isEmpty()) {
        ++inputs.knownInputs;
    }
    const MarginalBenefitCurve curve = marginalBenefitCurve(modelId, responsibilityId, 15);
    if (curve.remainingMinutes > 0) {
        ++inputs.knownInputs;
    }
    for (const ResponsibilitySummary &summary : responsibilities()) {
        if (summary.id != responsibilityId) {
            continue;
        }
        if (summary.dueDate.isValid()) {
            ++inputs.knownInputs;
        }
        if (summary.urgency > 0.0) {
            ++inputs.knownInputs;
        }
        break;
    }
    if (curve.available) {
        ++inputs.estimatedInputs;
    } else {
        ++inputs.defaultedInputs;
    }
    inputs.modelAssumptionsSatisfied = curve.available;
    inputs.solverStatus = core::SolverStatus::InvalidInput;
    ConfidenceReportView view = confidenceReportView(decisions::buildConfidenceReport(inputs));
    for (ConfidenceDimensionView &dimension : view.dimensions) {
        if ((dimension.id == QLatin1String("schedule-feasibility")
             || dimension.id == QLatin1String("solution-quality"))
            && dimension.level == QLatin1String("unknown")) {
            dimension.detail = QObject::tr("No solver was run for this comparison; nothing is claimed here.");
        }
    }
    return view;
}

ExplanationView ApplicationWorkspaceFacade::decisionExplanation(const QString &responsibilityId,
                                                                const QString &modelId) const
{
    ExplanationView view;
    if (!m_workspace || responsibilityId.isEmpty()) {
        return view;
    }
    const MarginalBenefitCurve curve = marginalBenefitCurve(modelId, responsibilityId, 15);
    QString title;
    for (const ResponsibilitySummary &summary : responsibilities()) {
        if (summary.id == responsibilityId) {
            title = summary.title;
            break;
        }
    }
    QString formula;
    for (const BenefitModelView &model : benefitModels()) {
        if (model.id == modelId) {
            formula = model.formula;
            break;
        }
    }

    explanations::ExplanationTrace trace;
    trace.decisionId = responsibilityId.toStdString();
    trace.selectedAction =
        curve.available
            ? QStringLiteral("Continue preparation of '%1'")
                  .arg(title.isEmpty() ? responsibilityId : title)
                  .toStdString()
            : std::string("No preparation recommendation");
    trace.solutionStatus = "model-based estimate; no solver was run for this comparison";
    std::optional<double> marginal;
    std::size_t sampled = 0;
    for (const MarginalBenefitPoint &point : curve.points) {
        if (!point.available) {
            continue;
        }
        ++sampled;
        if (!marginal) {
            marginal = point.marginalPerMinute;
        }
    }
    if (marginal) {
        trace.objective = explanations::ObjectiveEvidence{"marginal benefit of the next minute", marginal,
                                                          curve.unit.toStdString()};
    }
    trace.evidence.push_back({"benefit model", curve.modelName.toStdString(), "stored model", ""});
    trace.evidence.push_back(
        {"remaining effort", std::to_string(curve.remainingMinutes), "recorded", "minutes"});
    trace.evidence.push_back({"sampled curve points", std::to_string(sampled), "derived", "points"});
    if (!curve.basis.isEmpty()) {
        trace.evidence.push_back({"curve basis", curve.basis.toStdString(), "derived", ""});
    }
    trace.formulas.push_back(explanations::FormulaEvidence{
        "U(t) = cumulative benefit after t minutes of preparation",
        formula.toStdString(), "the formula stored with the selected benefit model"});
    trace.constraints.push_back(explanations::ConstraintEvidence{
        "a benefit model is selected", !modelId.isEmpty(),
        modelId.isEmpty() ? "no stored benefit model is selected" : "the selected model is stored"});
    trace.constraints.push_back(explanations::ConstraintEvidence{
        "the responsibility has a recorded effort estimate", curve.remainingMinutes > 0,
        curve.remainingMinutes > 0 ? "a remaining effort is recorded" : "no remaining effort is recorded"});
    trace.constraints.push_back(explanations::ConstraintEvidence{
        "the curve produced usable samples", curve.available, curve.basis.toStdString()});
    trace.limitations.push_back(explanations::Limitation{
        "The curve is a model-based estimate from the stored benefit model; it is not a measured learning law."});
    trace.limitations.push_back(explanations::Limitation{
        "No schedule was optimized for this comparison, so feasibility and solution quality are not claimed."});

    for (const auto &constraint : trace.constraints) {
        view.constraints.push_back(ExplanationConstraintView{
            QString::fromStdString(constraint.name), constraint.satisfied,
            QString::fromStdString(constraint.detail)});
    }

    const explanations::Renderer renderer;
    view.concise = QString::fromStdString(renderer.render(trace, explanations::ExplanationLevel::Concise));
    view.detailed = QString::fromStdString(renderer.render(trace, explanations::ExplanationLevel::Detailed));
    view.mathematical = QString::fromStdString(renderer.render(trace, explanations::ExplanationLevel::Mathematical));
    view.available = !view.concise.isEmpty() || !view.detailed.isEmpty() || !view.mathematical.isEmpty();
    return view;
}

QList<RecoveryPolicyView> ApplicationWorkspaceFacade::recoveryPolicies() const
{
    QList<RecoveryPolicyView> views;
    if (!m_workspace) {
        return views;
    }
    std::map<std::string, QString> labels;
    for (const CourseSummary &course : courses()) {
        labels[course.id.toStdString()] = course.code.isEmpty() ? course.title : course.code;
    }
    const auto listed = m_workspace->listRecoveryPolicies();
    if (!listed) {
        return views;
    }
    for (const auto &policy : listed.value()) {
        RecoveryPolicyView view;
        view.id = QString::fromStdString(policy.id);
        view.courseId = QString::fromStdString(policy.courseId);
        const auto label = labels.find(policy.courseId);
        view.courseLabel = label == labels.end() ? view.courseId : label->second;
        view.name = QString::fromStdString(policy.name);
        view.description = QString::fromStdString(policy.description);
        view.maxRecoveryFraction = policy.maxRecoveryFraction;
        views.push_back(std::move(view));
    }
    return views;
}

// --- benefit models --------------------------------------------------------

QList<BenefitModelView> ApplicationWorkspaceFacade::benefitModels() const
{
    QList<BenefitModelView> views;
    if (!m_workspace) {
        return views;
    }
    const auto listed = m_workspace->listBenefitModels();
    if (!listed) {
        return views;
    }
    for (const auto &record : listed.value()) {
        BenefitModelView view;
        view.id = text(record.id);
        view.modelKey = text(record.modelKey);
        view.name = text(record.name);
        view.description = text(record.description);
        view.formula = text(record.formula);
        views.push_back(view);
    }
    return views;
}

QString ApplicationWorkspaceFacade::saveBenefitModel(
    const QString &id, const QString &name, const QString &description, const QString &formula)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        return QObject::tr("A benefit model needs a name.");
    }
    if (!parsePreparationFormula(formula).has_value()) {
        return QObject::tr("The formula is not a preparation benefit model with non-negative parameters.");
    }

    persistence::BenefitModelRecord record;
    if (!id.isEmpty()) {
        const auto existing = m_workspace->benefitModel(id.toStdString());
        if (!existing) {
            return errorText(existing.error());
        }
        if (!existing.value()) {
            return QObject::tr("The benefit model no longer exists.");
        }
        record = *existing.value();
    }
    record.name = trimmed.toStdString();
    record.description = description.toStdString();
    record.formula = formula.toStdString();
    record.modelKey = modelKeyFor(trimmed).toStdString();
    if (record.modelKey.empty()) {
        return QObject::tr("The name must contain a letter or number.");
    }

    const auto listed = m_workspace->listBenefitModels();
    if (listed) {
        for (const auto &other : listed.value()) {
            if (other.id != record.id && other.modelKey == record.modelKey) {
                return QObject::tr("A benefit model with this name already exists.");
            }
        }
    }

    const auto saved = m_workspace->saveBenefitModel(record);
    if (!saved) {
        return errorText(saved.error());
    }
    return {};
}

QString ApplicationWorkspaceFacade::removeBenefitModel(const QString &id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    const auto removed = m_workspace->removeBenefitModel(id.toStdString());
    return removed ? QString() : errorText(removed.error());
}

MarginalBenefitCurve ApplicationWorkspaceFacade::marginalBenefitCurve(
    const QString &modelId, const QString &responsibilityId, int stepMinutes) const
{
    MarginalBenefitCurve curve;
    curve.responsibilityId = responsibilityId;
    if (!m_workspace) {
        curve.basis = QObject::tr("No workspace is open.");
        return curve;
    }
    if (stepMinutes <= 0) {
        curve.basis = QObject::tr("The sampling step must be positive.");
        return curve;
    }

    const auto storedModel = m_workspace->benefitModel(modelId.toStdString());
    if (!storedModel) {
        curve.basis = errorText(storedModel.error());
        return curve;
    }
    if (!storedModel.value()) {
        curve.basis = QObject::tr("The selected benefit model no longer exists.");
        return curve;
    }
    curve.modelName = text(storedModel.value()->name);
    const auto parameters = parsePreparationFormula(text(storedModel.value()->formula));
    if (!parameters.has_value()) {
        curve.basis = QObject::tr("The stored formula is not a preparation benefit model.");
        return curve;
    }

    const auto listed = m_workspace->listResponsibilities(10000);
    if (!listed) {
        curve.basis = errorText(listed.error());
        return curve;
    }
    const std::string wanted = responsibilityId.toStdString();
    const auto found = std::find_if(
        listed.value().begin(), listed.value().end(),
        [&wanted](const responsibilities::Responsibility &responsibility) {
            return responsibility.id.value() == wanted;
        });
    if (found == listed.value().end()) {
        curve.basis = QObject::tr("The responsibility no longer exists.");
        return curve;
    }

    const auto metrics = m_workspace->recordedMetrics(found->id.value());
    if (!metrics) {
        curve.basis = errorText(metrics.error());
        return curve;
    }
    if (!metrics.value().estimatedEffortMinutes.has_value()
        || *metrics.value().estimatedEffortMinutes <= 0.0) {
        curve.basis = QObject::tr(
            "No positive effort estimate is recorded for this responsibility, so the curve cannot be computed.");
        return curve;
    }
    const double totalMinutes = *metrics.value().estimatedEffortMinutes;
    curve.remainingMinutes = static_cast<int>(totalMinutes);

    responsibilities::Responsibility domain = *found;
    const core::Duration estimate = core::Duration::fromMinutes(totalMinutes);
    domain.estimatedEffort = core::Metric<responsibilities::EffortEstimate>::estimated(
        responsibilities::EffortEstimate{estimate, estimate, estimate});
    domain.remainingEffort = core::Metric<core::Duration>::unknown();

    const decisions::PreparationBenefitModel model(*parameters);
    decisions::EvaluationContext context;
    context.id = "desktop.marginal-benefit";
    context.horizon = core::Interval::unbounded();
    context.availableEffort = estimate;
    context.objectiveId = "marginal-benefit";
    context.modelVersion = storedModel.value()->modelKey;

    for (int minutes = 0; minutes <= curve.remainingMinutes; minutes += stepMinutes) {
        MarginalBenefitPoint point;
        point.minutes = minutes;
        const core::Duration at = core::Duration::fromMinutes(minutes);
        const decisions::OutcomeEstimate outcome = model.evaluate(
            domain, decisions::EffortAllocation{at, "preparation"}, context);
        const auto marginal = decisions::estimateMarginalBenefit(
            model, domain,
            decisions::MarginalBenefitRequest{
                at, core::Duration::fromMinutes(stepMinutes), "preparation"},
            context);
        if (marginal) {
            point.available = marginal.value().availability != core::Availability::Unknown
                && marginal.value().availability != core::Availability::NotApplicable;
            point.marginalPerMinute = marginal.value().valuePerMinute;
            curve.unit = text(marginal.value().unit);
        }
        point.cumulativeBenefit = outcome.expectedValue;
        curve.points.push_back(point);
    }
    if (!curve.points.isEmpty() && curve.points.back().minutes != curve.remainingMinutes) {
        MarginalBenefitPoint point;
        point.minutes = curve.remainingMinutes;
        const core::Duration at = core::Duration::fromMinutes(curve.remainingMinutes);
        const decisions::OutcomeEstimate outcome = model.evaluate(
            domain, decisions::EffortAllocation{at, "preparation"}, context);
        point.cumulativeBenefit = outcome.expectedValue;
        curve.points.push_back(point);
    }

    curve.available = std::any_of(curve.points.begin(), curve.points.end(),
                                  [](const MarginalBenefitPoint &point) { return point.available; });
    curve.basis = curve.available
        ? QObject::tr("Sampled from the stored model \"%1\" in %2-minute steps over the recorded effort estimate.")
              .arg(curve.modelName)
              .arg(stepMinutes)
        : QObject::tr("The stored model produced no usable marginal-benefit value.");
    return curve;
}

// --- undo and redo ---------------------------------------------------------

void ApplicationWorkspaceFacade::synchronizeHistory() const
{
    if (!m_workspace) {
        return;
    }
    const std::uint64_t current = m_workspace->revision().value();
    if (current != m_historyRevision) {
        m_workspace->undoStack().reset();
        m_historyRevision = current;
    }
}

QString ApplicationWorkspaceFacade::runCommand(
    std::string label, std::function<core::Status()> execute, std::function<core::Status()> undo)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    synchronizeHistory();
    auto command =
        std::make_unique<application::LambdaCommand>(std::move(label), std::move(execute), std::move(undo));
    const auto status = m_workspace->undoStack().execute(std::move(command));
    if (!status) {
        return errorText(status.error());
    }
    m_historyRevision = m_workspace->revision().value();
    return {};
}

bool ApplicationWorkspaceFacade::canUndo() const
{
    synchronizeHistory();
    return m_workspace && m_workspace->undoStack().canUndo();
}

bool ApplicationWorkspaceFacade::canRedo() const
{
    synchronizeHistory();
    return m_workspace && m_workspace->undoStack().canRedo();
}

QString ApplicationWorkspaceFacade::undoLabel() const
{
    synchronizeHistory();
    if (!m_workspace) {
        return {};
    }
    const auto label = m_workspace->undoStack().undoLabel();
    return label ? QString::fromStdString(*label) : QString();
}

QString ApplicationWorkspaceFacade::redoLabel() const
{
    synchronizeHistory();
    if (!m_workspace) {
        return {};
    }
    const auto label = m_workspace->undoStack().redoLabel();
    return label ? QString::fromStdString(*label) : QString();
}

QString ApplicationWorkspaceFacade::undo()
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    synchronizeHistory();
    const auto status = m_workspace->undoStack().undo();
    if (!status) {
        return errorText(status.error());
    }
    m_historyRevision = m_workspace->revision().value();
    return {};
}

QString ApplicationWorkspaceFacade::redo()
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    synchronizeHistory();
    const auto status = m_workspace->undoStack().redo();
    if (!status) {
        return errorText(status.error());
    }
    m_historyRevision = m_workspace->revision().value();
    return {};
}

// ---------------------------------------------------------------------------
// Coordination workflows
// ---------------------------------------------------------------------------
namespace {

// Everything the coordination engines need, read once from the workspace.
struct CoordinationSnapshot {
    coordination::CoordinationWorld world;
    std::map<std::string, std::string> names;
    std::map<std::string, std::string> timeZones;
    std::map<std::string, persistence::ParticipantPreferenceRecord> preferences;
    coordination::TutoringHistory history;
    std::vector<persistence::TutoringAssignmentRecord> assignments;
    std::vector<persistence::ResourceRecord> resources;
    std::vector<persistence::ResourceBookingRecord> bookings;
    std::vector<persistence::ParticipantCommitmentRecord> commitments;
    std::vector<persistence::CoordinationGroupRecord> groups;
};

core::Instant instantOf(const QDateTime& value)
{
    return core::Instant(std::chrono::seconds(value.toSecsSinceEpoch()));
}

std::vector<std::string> splitList(const std::string& value)
{
    std::vector<std::string> items;
    const QStringList parts = QString::fromStdString(value).split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        const std::string trimmed = part.trimmed().toStdString();
        if (!trimmed.empty()) {
            items.push_back(trimmed);
        }
    }
    return items;
}

std::optional<core::LocalDate> parseIsoDate(const std::string& value)
{
    const QDate date = QDate::fromString(QString::fromStdString(value), Qt::ISODate);
    if (!date.isValid()) {
        return std::nullopt;
    }
    return core::LocalDate{date.year(), date.month(), date.day()};
}

core::LocalTime localTimeOfMinute(int minuteOfDay) { return core::LocalTime{minuteOfDay / 60, minuteOfDay % 60, 0}; }

QString weekdayName(int weekday) { return QLocale().dayName(weekday, QLocale::ShortFormat); }

QString participantName(const CoordinationSnapshot& snapshot, const coordination::ParticipantId& id)
{
    const auto found = snapshot.names.find(id.value());
    return found == snapshot.names.end() ? text(id.value()) : text(found->second);
}

// Reads participants, availability, profiles, history and resources. Any read
// failure stops the workflow instead of producing a partial world.
bool loadCoordinationSnapshot(application::Workspace& workspace, core::Instant begin, core::Instant end,
                              CoordinationSnapshot& snapshot, QString& error)
{
    auto participants = workspace.listParticipants();
    if (!participants) {
        error = errorText(participants.error());
        return false;
    }
    auto availability = workspace.listAvailability(begin, end);
    if (!availability) {
        error = errorText(availability.error());
        return false;
    }
    auto skills = workspace.listParticipantSkills();
    if (!skills) {
        error = errorText(skills.error());
        return false;
    }
    auto preferences = workspace.listParticipantPreferences();
    if (!preferences) {
        error = errorText(preferences.error());
        return false;
    }
    auto commitments = workspace.listCommitments();
    if (!commitments) {
        error = errorText(commitments.error());
        return false;
    }
    auto assignments = workspace.listTutoringAssignments();
    if (!assignments) {
        error = errorText(assignments.error());
        return false;
    }
    auto resources = workspace.listResources();
    if (!resources) {
        error = errorText(resources.error());
        return false;
    }
    auto resourceAvailability = workspace.listResourceAvailability(begin, end);
    if (!resourceAvailability) {
        error = errorText(resourceAvailability.error());
        return false;
    }
    auto bookings = workspace.listResourceBookings(begin, end);
    if (!bookings) {
        error = errorText(bookings.error());
        return false;
    }
    auto groups = workspace.listCoordinationGroups();
    if (!groups) {
        error = errorText(groups.error());
        return false;
    }

    snapshot.world.now = nowInstant();
    snapshot.commitments = commitments.value();
    snapshot.resources = resources.value();
    snapshot.bookings = bookings.value();
    snapshot.assignments = assignments.value();
    snapshot.groups = groups.value();
    for (const auto& preference : preferences.value()) {
        snapshot.preferences[preference.participantId] = preference;
    }

    std::map<std::string, std::vector<std::string>> skillsByParticipant;
    for (const auto& skill : skills.value()) {
        skillsByParticipant[skill.participantId].push_back(skill.skill);
    }

    for (const auto& record : participants.value()) {
        coordination::Participant participant;
        participant.id = coordination::participantId(record.id);
        participant.displayName = record.name;
        participant.timeZoneId = record.timeZone;
        participant.availabilityConfirmation = coordination::AvailabilityConfirmation::Confirmed;
        if (const auto found = skillsByParticipant.find(record.id); found != skillsByParticipant.end()) {
            participant.skills = found->second;
        }
        auto roles = workspace.listParticipantRoles(record.id);
        if (!roles) {
            error = errorText(roles.error());
            return false;
        }
        for (const auto& role : roles.value()) {
            participant.roles.push_back(role.name);
        }
        for (const auto& commitment : snapshot.commitments) {
            if (commitment.participantId != record.id) {
                continue;
            }
            coordination::RecurringCommitment recurring;
            recurring.id = commitment.id;
            recurring.description = commitment.description;
            recurring.window.weekday = commitment.weekday;
            recurring.window.begin = localTimeOfMinute(commitment.startMinute);
            recurring.window.end = localTimeOfMinute(commitment.endMinute);
            recurring.negotiable = commitment.negotiable;
            recurring.approvedToMove = commitment.approvedToMove;
            if (const auto until = parseIsoDate(commitment.untilDate)) {
                recurring.until = *until;
            }
            participant.commitments.push_back(std::move(recurring));
        }
        snapshot.names[record.id] = record.name;
        snapshot.timeZones[record.id] = record.timeZone;
        snapshot.world.participants.push_back(std::move(participant));
    }

    // One submission per participant, assembled from the stored windows.
    std::map<std::string, std::size_t> submissionFor;
    for (const auto& record : availability.value()) {
        if (!snapshot.names.contains(record.participantId)) {
            continue;
        }
        auto index = submissionFor.find(record.participantId);
        if (index == submissionFor.end()) {
            coordination::AvailabilitySubmission submission;
            submission.id = "stored:" + record.participantId;
            submission.participant = coordination::participantId(record.participantId);
            submission.rangeBegin = localDateOf(dateTimeOf(begin).date());
            submission.rangeEnd = localDateOf(dateTimeOf(end).date());
            submission.source = coordination::AvailabilitySource::ManualEntry;
            submission.confirmed = true;
            submission.timeZoneId = snapshot.timeZones[record.participantId];
            snapshot.world.submissions.push_back(std::move(submission));
            index = submissionFor.emplace(record.participantId, snapshot.world.submissions.size() - 1).first;
        }
        coordination::AvailabilityEntry entry;
        entry.interval = core::Interval(record.startsAt, record.endsAt);
        entry.state =
            coordination::parseAvailabilityState(record.status).value_or(coordination::AvailabilityState::Unknown);
        snapshot.world.submissions[index->second].entries.push_back(std::move(entry));
    }

    // Factual history: applied sessions count as load, cancelled ones as
    // cancellations. The latest applied tutor per student is the continuity hint.
    for (const auto& assignment : snapshot.assignments) {
        const auto tutor = coordination::participantId(assignment.tutorId);
        const auto student = coordination::participantId(assignment.studentId);
        if (assignment.state == "applied") {
            ++snapshot.history.sessionsAssignedByTutor[tutor];
            snapshot.history.previousTutorByStudent[student] = tutor;
        } else if (assignment.state == "canceled") {
            ++snapshot.history.cancellationsByPair[{tutor, student}];
        }
    }

    std::map<std::string, std::vector<core::Interval>> availabilityByResource;
    for (const auto& window : resourceAvailability.value()) {
        availabilityByResource[window.resourceId].push_back(core::Interval(window.startsAt, window.endsAt));
    }
    for (const auto& record : snapshot.resources) {
        coordination::Room room;
        room.id = coordination::roomId(record.id);
        room.name = record.name;
        room.capacity = record.capacity;
        room.location = record.location;
        room.setupTime = core::Duration::fromMinutes(record.setupMinutes);
        room.features = splitList(record.features);
        if (const auto found = availabilityByResource.find(record.id); found != availabilityByResource.end()) {
            room.availabilityWindows = found->second;
        }
        snapshot.world.rooms.push_back(std::move(room));
    }
    for (const auto& booking : snapshot.bookings) {
        snapshot.world.bookings.push_back(
            coordination::ResourceBooking{coordination::roomId(booking.resourceId),
                                          core::Interval(booking.startsAt, booking.endsAt), booking.purpose});
    }
    return true;
}

QString joinNames(const CoordinationSnapshot& snapshot, const std::vector<coordination::ParticipantId>& ids)
{
    QStringList names;
    for (const auto& id : ids) {
        names << participantName(snapshot, id);
    }
    return names.join(QStringLiteral(", "));
}

QString describeMatch(const CoordinationSnapshot& snapshot, const coordination::TutoringAssignment& assignment)
{
    return QObject::tr("%1 with %2 at %3 (%4 min, score %5)")
        .arg(participantName(snapshot, assignment.tutor), participantName(snapshot, assignment.student),
             QLocale().toString(dateTimeOf(assignment.interval.begin()), QLocale::ShortFormat))
        .arg(static_cast<int>(assignment.duration.minutes()))
        .arg(assignment.score, 0, 'f', 2);
}

} // namespace

QList<ParticipantProfileView> ApplicationWorkspaceFacade::participantProfiles() const
{
    QList<ParticipantProfileView> views;
    if (!m_workspace) {
        return views;
    }
    const auto participants = m_workspace->listParticipants();
    if (!participants) {
        return views;
    }
    const auto skills = m_workspace->listParticipantSkills();
    const auto preferences = m_workspace->listParticipantPreferences();
    for (const auto& participant : participants.value()) {
        ParticipantProfileView view;
        view.id = text(participant.id);
        view.name = text(participant.name);
        view.timeZone = text(participant.timeZone);

        QStringList skillsText;
        if (skills) {
            for (const auto& skill : skills.value()) {
                if (skill.participantId == participant.id) {
                    skillsText << QStringLiteral("%1 (%2)").arg(text(skill.skill)).arg(skill.level);
                }
            }
        }
        view.skills = skillsText.join(QStringLiteral(", "));

        auto roles = m_workspace->listParticipantRoles(participant.id);
        if (roles) {
            QStringList roleNames;
            for (const auto& role : roles.value()) {
                roleNames << text(role.name);
            }
            view.roles = roleNames.join(QStringLiteral(", "));
        }

        auto commitments = m_workspace->listCommitments(participant.id);
        if (commitments) {
            QStringList lines;
            for (const auto& commitment : commitments.value()) {
                lines << QObject::tr("%1 %2-%3 %4%5")
                             .arg(weekdayName(commitment.weekday),
                                  QString::number(commitment.startMinute / 60).rightJustified(2, QLatin1Char('0')) +
                                      QLatin1Char(':') +
                                      QString::number(commitment.startMinute % 60).rightJustified(2, QLatin1Char('0')),
                                  QString::number(commitment.endMinute / 60).rightJustified(2, QLatin1Char('0')) +
                                      QLatin1Char(':') +
                                      QString::number(commitment.endMinute % 60).rightJustified(2, QLatin1Char('0')),
                                  text(commitment.description),
                                  commitment.negotiable ? QObject::tr(" (negotiable)") : QString());
            }
            view.commitments = lines.join(QStringLiteral("; "));
        }

        if (preferences) {
            for (const auto& preference : preferences.value()) {
                if (preference.participantId != participant.id) {
                    continue;
                }
                view.hasPreference = true;
                view.maxWeeklySessions = preference.maxWeeklySessions;
                view.preferredSubject = text(preference.preferredSubject);
                view.interests = text(preference.interests);
            }
        }
        views.push_back(std::move(view));
    }
    return views;
}

QString ApplicationWorkspaceFacade::addParticipantSkill(const QString& participantId, const QString& skill, int level)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    const auto stored =
        m_workspace->addParticipantSkill(participantId.toStdString(), skill.trimmed().toStdString(), level);
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::addParticipantRole(const QString& participantId, const QString& role)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    const auto stored = m_workspace->addParticipantRole(participantId.toStdString(), role.trimmed().toStdString());
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::addParticipantCommitment(const QString& participantId, const QString& description,
                                                             int weekday, const QTime& begin, const QTime& end,
                                                             bool negotiable)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    if (!begin.isValid() || !end.isValid() || end <= begin) {
        return QObject::tr("The commitment must end after it starts.");
    }
    if (weekday < 1 || weekday > 7) {
        return QObject::tr("Choose a weekday.");
    }
    persistence::ParticipantCommitmentRecord record;
    record.participantId = participantId.toStdString();
    record.description = description.trimmed().toStdString();
    record.weekday = weekday;
    record.startMinute = begin.hour() * 60 + begin.minute();
    record.endMinute = end.hour() * 60 + end.minute();
    record.negotiable = negotiable;
    const auto stored = m_workspace->addCommitment(std::move(record));
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::setTutoringPreference(const QString& participantId, int maxWeeklySessions,
                                                          const QString& preferredSubject, const QString& interests)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    persistence::ParticipantPreferenceRecord record;
    record.participantId = participantId.toStdString();
    record.maxWeeklySessions = maxWeeklySessions;
    record.preferredSubject = preferredSubject.trimmed().toStdString();
    record.interests = interests.trimmed().toStdString();
    const auto stored = m_workspace->setParticipantPreference(std::move(record));
    return stored ? QString() : errorText(stored.error());
}

QList<StudentRequestView> ApplicationWorkspaceFacade::studentRequests() const
{
    QList<StudentRequestView> views;
    if (!m_workspace) {
        return views;
    }
    const auto requests = m_workspace->listStudentRequests();
    if (!requests) {
        return views;
    }
    std::map<std::string, std::string> names;
    if (const auto participants = m_workspace->listParticipants(); participants) {
        for (const auto& participant : participants.value()) {
            names[participant.id] = participant.name;
        }
    }
    for (const auto& record : requests.value()) {
        StudentRequestView view;
        view.id = text(record.id);
        view.studentId = text(record.studentId);
        const auto found = names.find(record.studentId);
        view.studentName = found == names.end() ? view.studentId : text(found->second);
        view.subject = text(record.subject);
        view.preferredMinutes = record.preferredMinutes;
        view.minimumMinutes = record.minimumMinutes;
        view.status = text(record.status);
        views.push_back(std::move(view));
    }
    return views;
}

QString ApplicationWorkspaceFacade::addStudentRequest(const QString& studentId, const QString& subject,
                                                      int preferredMinutes, int minimumMinutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    persistence::StudentRequestRecord record;
    record.studentId = studentId.toStdString();
    record.subject = subject.trimmed().toStdString();
    record.preferredMinutes = preferredMinutes;
    record.minimumMinutes = minimumMinutes;
    const auto stored = m_workspace->addStudentRequest(std::move(record));
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::removeStudentRequest(const QString& id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    const auto removed = m_workspace->removeStudentRequest(id.toStdString());
    return removed ? QString() : errorText(removed.error());
}

TutoringAllocationView ApplicationWorkspaceFacade::planTutoring(const QDate& from, const QDate& to,
                                                                int granularityMinutes) const
{
    TutoringAllocationView view;
    if (!m_workspace) {
        view.explanation = QObject::tr("No workspace is open.");
        return view;
    }
    if (!from.isValid() || !to.isValid() || from > to || granularityMinutes <= 0) {
        view.explanation = QObject::tr("Choose a valid date range and a positive granularity.");
        return view;
    }
    const core::Instant begin = instantAtStartOfDay(from);
    const core::Instant end = instantAtStartOfDay(to.addDays(1));
    CoordinationSnapshot snapshot;
    QString error;
    if (!loadCoordinationSnapshot(*m_workspace, begin, end, snapshot, error)) {
        view.explanation = error;
        return view;
    }

    auto requests = m_workspace->listStudentRequests();
    if (!requests) {
        view.explanation = errorText(requests.error());
        return view;
    }

    coordination::TutoringRequest request;
    request.planningWindow = core::Interval(begin, end);
    request.granularity = std::chrono::minutes{granularityMinutes};
    std::set<std::string> requestingStudents;
    for (const auto& record : requests.value()) {
        if (record.status != "open") {
            continue;
        }
        requestingStudents.insert(record.studentId);
        coordination::StudentRequest student;
        student.id = coordination::participantId(record.studentId);
        student.subject = record.subject;
        student.preferredDuration = core::Duration::fromMinutes(record.preferredMinutes);
        student.minimumDuration = core::Duration::fromMinutes(record.minimumMinutes);
        request.students.push_back(std::move(student));
    }
    for (const auto& participant : snapshot.world.participants) {
        if (participant.skills.empty()) {
            continue;
        }
        // A participant with an open request is a student in this run; matching
        // them to themselves would be meaningless.
        if (requestingStudents.count(participant.id.value()) != 0) {
            continue;
        }
        coordination::TutorProfile tutor;
        tutor.id = participant.id;
        tutor.subjects = participant.skills;
        const auto preference = snapshot.preferences.find(participant.id.value());
        if (preference != snapshot.preferences.end()) {
            tutor.maxWeeklySessions = preference->second.maxWeeklySessions;
        }
        request.tutors.push_back(std::move(tutor));
    }

    if (request.students.empty()) {
        view.explanation = QObject::tr("No open student request. Add one in the tutoring panel first.");
        return view;
    }
    if (request.tutors.empty()) {
        view.explanation = QObject::tr("No tutor has a recorded subject skill yet.");
        return view;
    }

    const QtTimeZoneConverter converter;
    const coordination::TutoringPlan plan =
        coordination::allocateTutoring(request, snapshot.world, snapshot.history, converter);
    view.status = text(core::toString(plan.status));
    view.matchingOptimal = plan.matchingOptimal;
    view.matchingCost = plan.matchingCost;
    view.bound = text(plan.bound);
    view.available = !plan.assignments.empty();

    for (const auto& assignment : plan.assignments) {
        TutoringMatchView match;
        match.tutorId = text(assignment.tutor.value());
        match.studentId = text(assignment.student.value());
        match.tutorName = participantName(snapshot, assignment.tutor);
        match.studentName = participantName(snapshot, assignment.student);
        match.subject = text(assignment.subject);
        match.start = dateTimeOf(assignment.interval.begin());
        match.minutes = static_cast<int>(assignment.duration.minutes());
        match.score = assignment.score;
        QStringList reasons;
        for (const auto& reason : assignment.reasons) {
            reasons << text(reason);
        }
        match.reasons = reasons.join(QStringLiteral("; "));
        for (const auto& alternative : assignment.alternatives) {
            match.alternatives << describeMatch(snapshot, alternative);
        }
        view.matches.push_back(std::move(match));
    }
    for (const auto& explanation : plan.unassignedExplanations) {
        view.unassigned << text(explanation);
    }
    view.explanation =
        QObject::tr("%1 matched, %2 unmatched. %3")
            .arg(view.matches.size())
            .arg(view.unassigned.size())
            .arg(plan.matchingOptimal ? QObject::tr("The min-cost matching reached an exact optimum for its model; "
                                                    "the timetable model is still a relaxation.")
                                      : QObject::tr("The matching did not prove optimality."));
    return view;
}

QString ApplicationWorkspaceFacade::applyTutoringMatch(const TutoringMatchView& match)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    if (match.tutorId.isEmpty() || match.studentId.isEmpty() || !match.start.isValid() || match.minutes <= 0) {
        return QObject::tr("The chosen match is incomplete.");
    }
    const core::Instant start = instantAt(match.start.date(), match.start.time());
    const core::Instant end = start + std::chrono::minutes(match.minutes);

    CoordinationSnapshot snapshot;
    QString error;
    if (!loadCoordinationSnapshot(*m_workspace, start, end, snapshot, error)) {
        return error;
    }

    persistence::TutoringAssignmentRecord assignment;
    assignment.tutorId = match.tutorId.toStdString();
    assignment.studentId = match.studentId.toStdString();
    assignment.subject = match.subject.toStdString();
    assignment.startsAt = start;
    assignment.endsAt = end;
    assignment.minutes = match.minutes;
    assignment.score = match.score;
    assignment.rationale = match.reasons.toStdString();
    if (auto requests = m_workspace->listStudentRequests(); requests) {
        for (const auto& request : requests.value()) {
            if (request.studentId == assignment.studentId && request.status == "open" &&
                request.subject == assignment.subject) {
                assignment.requestId = request.id;
                break;
            }
        }
    }

    std::vector<persistence::FairnessObservationRecord> observations;
    const QtTimeZoneConverter converter;
    const core::Interval interval(start, end);
    for (const auto& id :
         {coordination::participantId(assignment.tutorId), coordination::participantId(assignment.studentId)}) {
        const coordination::AvailabilityState state = snapshot.world.availabilityOf(id, interval, converter);
        if (state == coordination::AvailabilityState::Unknown) {
            continue; // nothing was declared; never invent a burden
        }
        persistence::FairnessObservationRecord observation;
        observation.participantId = id.value();
        observation.metricKey = "declared_burden";
        observation.metricValue = coordination::declaredStateBurden(state);
        observation.observedAt = start;
        observations.push_back(std::move(observation));
    }

    const auto stored = m_workspace->applyTutoringAssignment(std::move(assignment), std::move(observations));
    return stored ? QString() : errorText(stored.error());
}

QList<TutoringAssignmentView> ApplicationWorkspaceFacade::tutoringAssignments() const
{
    QList<TutoringAssignmentView> views;
    if (!m_workspace) {
        return views;
    }
    const auto assignments = m_workspace->listTutoringAssignments();
    if (!assignments) {
        return views;
    }
    std::map<std::string, std::string> names;
    if (const auto participants = m_workspace->listParticipants(); participants) {
        for (const auto& participant : participants.value()) {
            names[participant.id] = participant.name;
        }
    }
    for (const auto& record : assignments.value()) {
        TutoringAssignmentView view;
        view.id = text(record.id);
        view.tutorId = text(record.tutorId);
        view.studentId = text(record.studentId);
        const auto tutor = names.find(record.tutorId);
        const auto student = names.find(record.studentId);
        view.tutorName = tutor == names.end() ? view.tutorId : text(tutor->second);
        view.studentName = student == names.end() ? view.studentId : text(student->second);
        view.subject = text(record.subject);
        view.start = dateTimeOf(record.startsAt);
        view.minutes = record.minutes;
        view.state = text(record.state);
        view.rationale = text(record.rationale);
        views.push_back(std::move(view));
    }
    return views;
}

QString ApplicationWorkspaceFacade::cancelTutoringAssignment(const QString& id)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    const auto canceled = m_workspace->cancelTutoringAssignment(id.toStdString());
    return canceled ? QString() : errorText(canceled.error());
}

TutoringAllocationView ApplicationWorkspaceFacade::tutoringRescheduleOptions(const QString& id, const QDate& from,
                                                                             const QDate& to) const
{
    TutoringAllocationView view;
    if (!m_workspace) {
        view.explanation = QObject::tr("No workspace is open.");
        return view;
    }
    if (!from.isValid() || !to.isValid() || from > to) {
        view.explanation = QObject::tr("Choose a valid date range.");
        return view;
    }
    const auto assignments = m_workspace->listTutoringAssignments();
    if (!assignments) {
        view.explanation = errorText(assignments.error());
        return view;
    }
    std::optional<persistence::TutoringAssignmentRecord> source;
    for (const auto& record : assignments.value()) {
        if (record.id == id.toStdString()) {
            source = record;
            break;
        }
    }
    if (!source) {
        view.explanation = QObject::tr("The tutoring assignment no longer exists.");
        return view;
    }

    const core::Instant begin = instantAtStartOfDay(from);
    const core::Instant end = instantAtStartOfDay(to.addDays(1));
    CoordinationSnapshot snapshot;
    QString error;
    if (!loadCoordinationSnapshot(*m_workspace, begin, end, snapshot, error)) {
        view.explanation = error;
        return view;
    }

    coordination::TutoringAssignment canceled;
    canceled.tutor = coordination::participantId(source->tutorId);
    canceled.student = coordination::participantId(source->studentId);
    canceled.subject = source->subject;
    canceled.interval = core::Interval(source->startsAt, source->endsAt);
    canceled.duration = core::Duration::fromMinutes(source->minutes);

    const QtTimeZoneConverter converter;
    const coordination::TutoringReschedulePlan plan =
        coordination::rescheduleTutoringSession(canceled, snapshot.world, core::Interval(begin, end), snapshot.history,
                                                converter, core::Duration::fromMinutes(30), std::chrono::minutes{15});
    view.status = text(core::toString(plan.status));
    view.explanation = text(plan.explanation);
    view.available = !plan.options.empty();
    for (const auto& option : plan.options) {
        TutoringMatchView match;
        match.tutorId = text(option.tutor.value());
        match.studentId = text(option.student.value());
        match.tutorName = participantName(snapshot, option.tutor);
        match.studentName = participantName(snapshot, option.student);
        match.subject = text(option.subject);
        match.start = dateTimeOf(option.interval.begin());
        match.minutes = static_cast<int>(option.duration.minutes());
        match.score = option.score;
        QStringList reasons;
        for (const auto& reason : option.reasons) {
            reasons << text(reason);
        }
        match.reasons = reasons.join(QStringLiteral("; "));
        view.matches.push_back(std::move(match));
    }
    return view;
}

QString ApplicationWorkspaceFacade::reassignTutoring(const QString& sourceAssignmentId, const QDateTime& start,
                                                     int minutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    if (!start.isValid() || minutes <= 0) {
        return QObject::tr("Choose a valid start time and duration.");
    }
    const core::Instant begins = instantAt(start.date(), start.time());
    const core::Instant ends = begins + std::chrono::minutes(minutes);
    const auto stored = m_workspace->reassignTutoringSession(
        sourceAssignmentId.toStdString(), begins, ends, minutes,
        "Reassigned after cancellation; the earlier cancellation stays in the history.");
    return stored ? QString() : errorText(stored.error());
}

ClubAllocationView ApplicationWorkspaceFacade::planClubGroups(int minSize, int preferredSize, int maxSize,
                                                              bool leaderRequired, bool requireSharedAvailability,
                                                              const QString& leaderSkills, const QDate& from,
                                                              const QDate& to) const
{
    ClubAllocationView view;
    if (!m_workspace) {
        return view;
    }
    if (!from.isValid() || !to.isValid() || from > to) {
        view.warnings << QObject::tr("Choose a valid date range.");
        return view;
    }
    const core::Instant begin = instantAtStartOfDay(from);
    const core::Instant end = instantAtStartOfDay(to.addDays(1));
    CoordinationSnapshot snapshot;
    QString error;
    if (!loadCoordinationSnapshot(*m_workspace, begin, end, snapshot, error)) {
        view.warnings << error;
        return view;
    }

    std::vector<coordination::ClubMemberProfile> members;
    for (const auto& participant : snapshot.world.participants) {
        coordination::ClubMemberProfile profile;
        profile.id = participant.id;
        profile.skills = participant.skills;
        if (const auto preference = snapshot.preferences.find(participant.id.value());
            preference != snapshot.preferences.end()) {
            profile.interests = splitList(preference->second.interests);
        }
        members.push_back(std::move(profile));
    }
    if (members.empty()) {
        view.warnings << QObject::tr("Add participants before forming groups.");
        return view;
    }

    coordination::ClubRules rules;
    rules.minSize = std::max(1, minSize);
    rules.maxSize = std::max(rules.minSize, maxSize);
    rules.preferredSize = std::clamp(preferredSize, rules.minSize, rules.maxSize);
    rules.leaderRequired = leaderRequired;
    rules.requireSharedAvailability = requireSharedAvailability;
    for (const auto& skill : splitList(leaderSkills.toStdString())) {
        rules.leaderSkills.push_back(skill);
    }

    std::vector<coordination::ExistingClubGroup> existing;
    for (const auto& group : snapshot.groups) {
        coordination::ExistingClubGroup clubGroup;
        clubGroup.id = coordination::groupId(group.id);
        for (const auto& member : group.memberIds) {
            clubGroup.members.push_back(coordination::participantId(member));
        }
        if (group.leaderId) {
            clubGroup.leader = coordination::participantId(*group.leaderId);
        }
        existing.push_back(std::move(clubGroup));
    }

    const QtTimeZoneConverter converter;
    const coordination::ClubAllocation allocation = coordination::allocateClubGroups(
        rules, members, existing, snapshot.world, core::Interval(begin, end), converter);
    for (const auto& warning : allocation.warnings) {
        view.warnings << text(warning);
    }
    for (const auto& group : allocation.groups) {
        ClubGroupProposalView proposal;
        for (const auto& member : group.members) {
            proposal.memberIds << text(member.value());
        }
        proposal.members = joinNames(snapshot, group.members);
        if (group.leader) {
            proposal.leaderId = text(group.leader->value());
            proposal.leader = participantName(snapshot, *group.leader);
        }
        proposal.preserved = group.preserved;
        QStringList explanations;
        for (const auto& explanation : group.explanations) {
            explanations << text(explanation);
        }
        proposal.explanation = explanations.join(QStringLiteral("; "));
        view.groups.push_back(std::move(proposal));
    }
    for (const auto& id : allocation.unassigned) {
        view.unassigned << participantName(snapshot, id);
    }
    view.available = !view.groups.isEmpty();
    return view;
}

QString ApplicationWorkspaceFacade::applyClubGroups(const QList<ClubGroupProposalView>& groups)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    std::vector<persistence::CoordinationGroupRecord> records;
    int index = 1;
    for (const auto& group : groups) {
        if (group.memberIds.isEmpty()) {
            continue;
        }
        persistence::CoordinationGroupRecord record;
        record.name = QObject::tr("Group %1").arg(index++).toStdString();
        record.description = group.explanation.toStdString();
        if (!group.leaderId.isEmpty()) {
            record.leaderId = group.leaderId.toStdString();
        }
        for (const auto& member : group.memberIds) {
            record.memberIds.push_back(member.toStdString());
        }
        records.push_back(std::move(record));
    }
    const auto replaced = m_workspace->replaceCoordinationGroups(records);
    return replaced ? QString() : errorText(replaced.error());
}

QList<ResourceSummary> ApplicationWorkspaceFacade::resources() const
{
    QList<ResourceSummary> views;
    if (!m_workspace) {
        return views;
    }
    const auto resources = m_workspace->listResources();
    if (!resources) {
        return views;
    }
    const core::Instant from(std::chrono::seconds(0));
    const core::Instant to = nowInstant() + std::chrono::hours(24 * 365 * 10);
    const auto availability = m_workspace->listResourceAvailability(from, to);
    const auto bookings = m_workspace->listResourceBookings(from, to);
    for (const auto& record : resources.value()) {
        ResourceSummary view;
        view.id = text(record.id);
        view.name = text(record.name);
        view.kind = text(record.kind);
        view.capacity = record.capacity;
        view.location = text(record.location);
        view.features = text(record.features);
        view.setupMinutes = record.setupMinutes;
        if (availability) {
            for (const auto& window : availability.value()) {
                if (window.resourceId == record.id) {
                    ++view.availabilityWindows;
                }
            }
        }
        if (bookings) {
            for (const auto& booking : bookings.value()) {
                if (booking.resourceId == record.id) {
                    ++view.bookings;
                }
            }
        }
        views.push_back(std::move(view));
    }
    return views;
}

QString ApplicationWorkspaceFacade::addResource(const QString& name, const QString& kind, int capacity,
                                                const QString& location, const QString& features, int setupMinutes)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    persistence::ResourceRecord record;
    record.name = name.trimmed().toStdString();
    record.kind = kind.trimmed().isEmpty() ? "room" : kind.trimmed().toStdString();
    record.capacity = capacity;
    record.location = location.trimmed().toStdString();
    record.features = features.trimmed().toStdString();
    record.setupMinutes = setupMinutes;
    const auto stored = m_workspace->addResource(std::move(record));
    return stored ? QString() : errorText(stored.error());
}

QString ApplicationWorkspaceFacade::addResourceAvailability(const QString& resourceId, const QDateTime& from,
                                                            const QDateTime& to)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    if (!from.isValid() || !to.isValid() || to <= from) {
        return QObject::tr("The availability window must end after it starts.");
    }
    persistence::ResourceAvailabilityRecord record;
    record.resourceId = resourceId.toStdString();
    record.startsAt = instantOf(from);
    record.endsAt = instantOf(to);
    const auto stored = m_workspace->addResourceAvailability(std::move(record));
    return stored ? QString() : errorText(stored.error());
}

RoomAllocationView ApplicationWorkspaceFacade::planRooms(const QList<RoomRequestInput>& requests) const
{
    RoomAllocationView view;
    if (!m_workspace) {
        view.explanation = QObject::tr("No workspace is open.");
        return view;
    }
    if (requests.isEmpty()) {
        view.explanation = QObject::tr("Add at least one room request.");
        return view;
    }
    core::Instant begin = requests.front().start.isValid()
                              ? instantAt(requests.front().start.date(), requests.front().start.time())
                              : nowInstant();
    core::Instant end = begin;
    for (const auto& request : requests) {
        if (!request.start.isValid() || request.minutes <= 0) {
            view.explanation = QObject::tr("Every request needs a start time and a positive duration.");
            return view;
        }
        const core::Instant start = instantAt(request.start.date(), request.start.time());
        begin = std::min(begin, start);
        end = std::max(end, start + std::chrono::minutes(request.minutes));
    }
    CoordinationSnapshot snapshot;
    QString error;
    if (!loadCoordinationSnapshot(*m_workspace, begin, end, snapshot, error)) {
        view.explanation = error;
        return view;
    }
    if (snapshot.world.rooms.empty()) {
        view.explanation = QObject::tr("No room or resource has been recorded yet.");
        return view;
    }

    std::vector<coordination::RoomRequest> roomRequests;
    for (const auto& request : requests) {
        coordination::RoomRequest roomRequest;
        const core::Instant start = instantAt(request.start.date(), request.start.time());
        roomRequest.interval = core::Interval(start, start + std::chrono::minutes(request.minutes));
        roomRequest.attendees = request.attendees;
        if (!request.location.trimmed().isEmpty()) {
            roomRequest.location = request.location.trimmed().toStdString();
        }
        for (const auto& feature : request.features) {
            roomRequest.requiredFeatures.push_back(feature.trimmed().toStdString());
        }
        roomRequests.push_back(std::move(roomRequest));
    }

    const coordination::RoomAllocation allocation =
        coordination::assignRoomsGlobally(roomRequests, snapshot.world.rooms, snapshot.world.bookings);
    view.status = text(core::toString(allocation.status));
    view.available = !allocation.assignments.empty();
    for (std::size_t index = 0; index < allocation.assignments.size(); ++index) {
        const auto& assignment = allocation.assignments[index];
        if (assignment.room.value().empty()) {
            continue;
        }
        RoomOptionView option;
        option.resourceId = text(assignment.room.value());
        for (const auto& room : snapshot.world.rooms) {
            if (room.id == assignment.room) {
                option.resourceName = text(room.name);
            }
        }
        option.start = dateTimeOf(assignment.reservedInterval.begin());
        option.minutes = minutesBetween(assignment.reservedInterval.begin(), assignment.reservedInterval.end());
        QStringList reasons;
        for (const auto& reason : assignment.reasons) {
            reasons << text(reason);
        }
        option.reasons = reasons.join(QStringLiteral("; "));
        view.options.push_back(std::move(option));
    }
    for (const std::size_t index : allocation.unassigned) {
        if (index < static_cast<std::size_t>(requests.size())) {
            view.unassigned << QObject::tr("Request %1 at %2")
                                   .arg(static_cast<int>(index) + 1)
                                   .arg(QLocale().toString(requests.at(static_cast<int>(index)).start,
                                                           QLocale::ShortFormat));
        }
    }
    for (const auto& conflict : coordination::detectRoomConflicts(snapshot.world.bookings)) {
        view.conflicts << text(conflict.explanation);
    }
    view.explanation =
        QObject::tr("%1 of %2 requests assigned. Cost %3. %4")
            .arg(view.options.size())
            .arg(requests.size())
            .arg(allocation.cost)
            .arg(allocation.matchingOptimal ? QObject::tr("Per-component matching is optimal; the decomposition is a "
                                                          "heuristic for the full problem.")
                                            : QObject::tr("Matching optimality was not proven."));
    if (!allocation.bound.empty()) {
        view.explanation += QLatin1Char(' ') + text(allocation.bound);
    }
    return view;
}

QString ApplicationWorkspaceFacade::bookRooms(const QList<RoomOptionView>& options)
{
    if (!m_workspace) {
        return QObject::tr("No workspace is open.");
    }
    if (m_workspace->readOnly()) {
        return QObject::tr("The workspace is open read-only.");
    }
    std::vector<persistence::ResourceBookingRecord> bookings;
    for (const auto& option : options) {
        if (option.resourceId.isEmpty() || !option.start.isValid() || option.minutes <= 0) {
            continue;
        }
        persistence::ResourceBookingRecord record;
        record.resourceId = option.resourceId.toStdString();
        record.startsAt = instantAt(option.start.date(), option.start.time());
        record.endsAt = record.startsAt + std::chrono::minutes(option.minutes);
        record.purpose = "Coordination allocation";
        bookings.push_back(std::move(record));
    }
    if (bookings.empty()) {
        return QObject::tr("No room assignment was selected.");
    }
    const auto stored = m_workspace->addResourceBookings(std::move(bookings));
    return stored ? QString() : errorText(stored.error());
}

QStringList ApplicationWorkspaceFacade::coordinationConflicts() const
{
    QStringList conflicts;
    if (!m_workspace) {
        return conflicts;
    }
    const core::Instant from(std::chrono::seconds(0));
    const core::Instant to = nowInstant() + std::chrono::hours(24 * 365 * 10);
    const auto participants = m_workspace->listParticipants();
    if (!participants) {
        return conflicts;
    }
    std::map<std::string, std::string> names;
    std::map<std::string, std::string> timeZones;
    for (const auto& participant : participants.value()) {
        names[participant.id] = participant.name;
        timeZones[participant.id] = participant.timeZone;
    }

    if (const auto bookings = m_workspace->listResourceBookings(from, to); bookings) {
        std::map<std::string, std::string> resourceNames;
        if (const auto resources = m_workspace->listResources(); resources) {
            for (const auto& resource : resources.value()) {
                resourceNames[resource.id] = resource.name;
            }
        }
        std::vector<coordination::ResourceBooking> domainBookings;
        for (const auto& booking : bookings.value()) {
            domainBookings.push_back(coordination::ResourceBooking{coordination::roomId(booking.resourceId),
                                                                   core::Interval(booking.startsAt, booking.endsAt),
                                                                   booking.purpose});
        }
        for (const auto& conflict : coordination::detectRoomConflicts(domainBookings)) {
            const auto found = resourceNames.find(conflict.room.value());
            conflicts << QObject::tr("Room conflict: %1")
                             .arg(found == resourceNames.end() ? text(conflict.room.value()) : text(found->second));
        }
    }

    if (const auto assignments = m_workspace->listTutoringAssignments(); assignments) {
        std::vector<persistence::TutoringAssignmentRecord> applied;
        for (const auto& assignment : assignments.value()) {
            if (assignment.state == "applied") {
                applied.push_back(assignment);
            }
        }
        for (std::size_t i = 0; i < applied.size(); ++i) {
            for (std::size_t j = i + 1; j < applied.size(); ++j) {
                const core::Interval left(applied[i].startsAt, applied[i].endsAt);
                const core::Interval right(applied[j].startsAt, applied[j].endsAt);
                if (!left.overlaps(right)) {
                    continue;
                }
                if (applied[i].tutorId == applied[j].tutorId || applied[i].studentId == applied[j].studentId) {
                    conflicts << QObject::tr("Tutoring conflict: %1 is booked twice at %2")
                                     .arg(text(names[applied[i].tutorId == applied[j].tutorId ? applied[i].tutorId
                                                                                              : applied[i].studentId]))
                                     .arg(QLocale().toString(dateTimeOf(left.begin()), QLocale::ShortFormat));
                }
            }
        }
    }

    if (const auto commitments = m_workspace->listCommitments(); commitments) {
        std::map<std::string, std::vector<persistence::ParticipantCommitmentRecord>> byParticipant;
        for (const auto& commitment : commitments.value()) {
            byParticipant[commitment.participantId].push_back(commitment);
        }
        for (const auto& [participantId, list] : byParticipant) {
            for (std::size_t i = 0; i < list.size(); ++i) {
                for (std::size_t j = i + 1; j < list.size(); ++j) {
                    if (list[i].weekday == list[j].weekday && list[i].startMinute < list[j].endMinute &&
                        list[j].startMinute < list[i].endMinute) {
                        conflicts << QObject::tr("Commitment conflict for %1 on %2")
                                         .arg(text(names[participantId]), weekdayName(list[i].weekday));
                    }
                }
            }
        }
    }
    return conflicts;
}

QList<CoordinationSummary> ApplicationWorkspaceFacade::coordinationFairness() const
{
    QList<CoordinationSummary> summaries;
    if (!m_workspace) {
        return summaries;
    }
    const auto observations = m_workspace->listFairnessObservations();
    if (!observations || observations.value().empty()) {
        return summaries;
    }
    std::map<std::string, std::string> names;
    if (const auto participants = m_workspace->listParticipants(); participants) {
        for (const auto& participant : participants.value()) {
            names[participant.id] = participant.name;
        }
    }
    struct Totals {
        double value{0.0};
        int count{0};
    };
    std::map<std::string, std::map<std::string, Totals>> accumulated;
    for (const auto& observation : observations.value()) {
        Totals& total = accumulated[observation.participantId][observation.metricKey];
        total.value += observation.metricValue;
        ++total.count;
    }
    for (const auto& [participantId, metrics] : accumulated) {
        CoordinationSummary summary;
        summary.id = text(participantId);
        const auto found = names.find(participantId);
        summary.title = found == names.end() ? text(participantId) : text(found->second);
        QStringList details;
        for (const auto& [metric, total] : metrics) {
            details << QObject::tr("%1: %2 over %3 observation(s)")
                           .arg(text(metric))
                           .arg(total.value, 0, 'f', 1)
                           .arg(total.count);
        }
        summary.detail = details.join(QStringLiteral("; "));
        summaries.push_back(std::move(summary));
    }
    return summaries;
}

} // namespace equilorien::desktop
