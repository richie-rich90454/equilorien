#include "Application/Workspace.h"

#include "Application/FollowUps.h"
#include "Core/Time.h"
#include "Core/Uuid.h"
#include "Persistence/Connection.h"
#include "Persistence/Repositories.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <utility>

namespace equilorien::application {

namespace {

core::Instant now()
{
    return core::Instant(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()));
}

// Canonical text for a typed scenario value. Old and new values go through the
// same formatter, so a stored old value can be compared exactly.
std::string canonicalNumber(double value)
{
    std::ostringstream stream;
    stream.precision(12);
    stream << value;
    return stream.str();
}

std::string isoDateOf(core::Instant instant)
{
    const std::int64_t seconds = instant.time_since_epoch().count();
    return core::LocalDate::fromEpochDays(core::floorDiv(seconds, 86400)).toIsoString();
}

core::Result<core::Instant> instantFromIsoDate(const std::string& text)
{
    const auto date = core::LocalDate::parseIso(text);
    if (!date) {
        return core::makeError(core::ErrorCode::Validation, "expected an ISO date (YYYY-MM-DD)", text);
    }
    return core::Instant(std::chrono::seconds(date->toEpochDays() * 86400));
}

const char* deadlineTypeToString(responsibilities::DeadlineType type)
{
    using responsibilities::DeadlineType;
    switch (type) {
    case DeadlineType::None: return "none";
    case DeadlineType::Hard: return "hard";
    case DeadlineType::Flexible: return "flexible";
    case DeadlineType::Recurring: return "recurring";
    case DeadlineType::Unknown: return "unknown";
    }
    return "unknown";
}

responsibilities::DeadlineType deadlineTypeFromString(const std::string& text)
{
    using responsibilities::DeadlineType;
    if (text == "none") {
        return DeadlineType::None;
    }
    if (text == "hard") {
        return DeadlineType::Hard;
    }
    if (text == "flexible") {
        return DeadlineType::Flexible;
    }
    if (text == "recurring") {
        return DeadlineType::Recurring;
    }
    return DeadlineType::Unknown;
}

const char* schedulingToString(responsibilities::SchedulingBehavior behavior)
{
    using responsibilities::SchedulingBehavior;
    switch (behavior) {
    case SchedulingBehavior::Fixed: return "fixed";
    case SchedulingBehavior::Flexible: return "flexible";
    case SchedulingBehavior::Divisible: return "divisible";
    case SchedulingBehavior::ContiguousOnly: return "contiguous-only";
    case SchedulingBehavior::Recurring: return "recurring";
    }
    return "flexible";
}

responsibilities::SchedulingBehavior schedulingFromString(const std::string& text)
{
    using responsibilities::SchedulingBehavior;
    if (text == "fixed") {
        return SchedulingBehavior::Fixed;
    }
    if (text == "divisible") {
        return SchedulingBehavior::Divisible;
    }
    if (text == "contiguous-only") {
        return SchedulingBehavior::ContiguousOnly;
    }
    if (text == "recurring") {
        return SchedulingBehavior::Recurring;
    }
    return SchedulingBehavior::Flexible;
}

std::optional<responsibilities::LifecycleState> lifecycleFromString(const std::string& text)
{
    using responsibilities::LifecycleState;
    static constexpr LifecycleState kStates[]{LifecycleState::Inbox,         LifecycleState::Active,
                                              LifecycleState::Planned,       LifecycleState::InProgress,
                                              LifecycleState::Paused,        LifecycleState::Blocked,
                                              LifecycleState::AwaitingOther, LifecycleState::Completed,
                                              LifecycleState::Submitted,     LifecycleState::AwaitingEvaluation,
                                              LifecycleState::Cancelled,     LifecycleState::Expired,
                                              LifecycleState::Archived};
    for (const LifecycleState state : kStates) {
        if (text == responsibilities::toString(state)) {
            return state;
        }
    }
    return std::nullopt;
}

persistence::ResponsibilityRecord toRecord(const responsibilities::Responsibility& responsibility)
{
    persistence::ResponsibilityRecord record;
    record.id = responsibility.id.value();
    record.title = responsibility.title;
    record.description = responsibility.description;
    if (!responsibility.typeId.empty()) {
        record.typeId = responsibility.typeId;
    }
    if (!responsibility.categoryId.empty()) {
        record.categoryId = responsibility.categoryId;
    }
    if (!responsibility.domainId.empty()) {
        record.domainId = responsibility.domainId;
    }
    if (responsibility.parentId && !responsibility.parentId->empty()) {
        record.parentId = responsibility.parentId->value();
    }
    record.ownerId = responsibility.ownerId;
    record.status = responsibilities::toString(responsibility.status);
    record.schedulingBehavior = schedulingToString(responsibility.scheduling);
    record.notes = responsibility.notes;
    record.earliestStart = responsibility.earliestStart;
    record.targetDate = responsibility.targetDate;
    record.deadline = responsibility.deadline;
    record.deadlineType = deadlineTypeToString(responsibility.deadlineType);
    record.createdAt = responsibility.createdAt;
    record.updatedAt = responsibility.createdAt;
    return record;
}

core::Result<responsibilities::Responsibility> fromRecord(const persistence::ResponsibilityRecord& record)
{
    responsibilities::Responsibility responsibility;
    responsibility.id = responsibilities::ResponsibilityId{record.id};
    responsibility.title = record.title;
    responsibility.description = record.description;
    responsibility.typeId = record.typeId.value_or("");
    responsibility.categoryId = record.categoryId.value_or("");
    responsibility.domainId = record.domainId.value_or("");
    if (record.parentId) {
        responsibility.parentId = responsibilities::ResponsibilityId{*record.parentId};
    }
    responsibility.ownerId = record.ownerId;
    const auto status = lifecycleFromString(record.status);
    if (!status) {
        return core::makeError(core::ErrorCode::Validation, "unknown lifecycle state '" + record.status + "'",
                               record.id);
    }
    responsibility.status = *status;
    responsibility.scheduling = schedulingFromString(record.schedulingBehavior);
    responsibility.notes = record.notes;
    responsibility.earliestStart = record.earliestStart;
    responsibility.targetDate = record.targetDate;
    responsibility.deadline = record.deadline;
    responsibility.deadlineType = deadlineTypeFromString(record.deadlineType);
    responsibility.createdAt = record.createdAt;
    return responsibility;
}

// Referenced registry rows (type, category, domain) must exist before a
// responsibility can point at them. They are inserted idempotently.
core::Status ensureRegistryRow(persistence::Connection& connection, const char* sql, const std::string& id,
                               const std::string& name)
{
    if (id.empty()) {
        return {};
    }
    auto statement = connection.prepare(sql);
    if (!statement) {
        return statement.error();
    }
    if (auto bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    if (auto bound = statement.value().bind(2, name); !bound) {
        return bound;
    }
    const auto stepped = statement.value().step();
    if (!stepped) {
        return stepped.error();
    }
    return {};
}

core::Status ensureReferences(persistence::Connection& connection,
                              const responsibilities::Responsibility& responsibility)
{
    if (auto status = ensureRegistryRow(connection, "INSERT OR IGNORE INTO responsibility_types(id, name) VALUES(?, ?)",
                                        responsibility.typeId, responsibility.typeId);
        !status) {
        return status;
    }
    if (auto status =
            ensureRegistryRow(connection, "INSERT OR IGNORE INTO responsibility_categories(id, name) VALUES(?, ?)",
                              responsibility.categoryId, responsibility.categoryId);
        !status) {
        return status;
    }
    return ensureRegistryRow(connection, "INSERT OR IGNORE INTO responsibility_domains(id, name) VALUES(?, ?)",
                             responsibility.domainId, responsibility.domainId);
}

} // namespace

Workspace::Workspace(std::unique_ptr<persistence::Connection> connection, WorkspaceInfo info, StateRevision revision)
    : connection_(std::move(connection)), info_(std::move(info)), revision_(revision)
{}

Workspace::~Workspace() = default;
Workspace::Workspace(Workspace&&) noexcept = default;
Workspace& Workspace::operator=(Workspace&&) noexcept = default;

core::Result<std::unique_ptr<Workspace>> Workspace::createNew(const std::string& path)
{
    if (const auto created = persistence::createNewDatabase(path); !created) {
        return created.error();
    }
    return open(path, false, false);
}

core::Result<std::unique_ptr<Workspace>> Workspace::open(const std::string& path, bool readOnly, bool migrateOlder)
{
    auto status = persistence::inspectDatabase(path);
    if (!status) {
        return status.error();
    }
    using persistence::DatabaseKind;
    switch (status.value().kind) {
    case DatabaseKind::CurrentEquilorien: break;
    case DatabaseKind::OlderEquilorien: {
        if (readOnly || !migrateOlder) {
            return core::makeError(core::ErrorCode::Unsupported,
                                   "database schema is older than this build; migration is required", path);
        }
        const auto migrated = persistence::migrateToLatest(path);
        if (!migrated) {
            return migrated.error();
        }
        status = persistence::inspectDatabase(path);
        if (!status) {
            return status.error();
        }
        if (status.value().kind != DatabaseKind::CurrentEquilorien) {
            return core::makeError(core::ErrorCode::Database, "migration did not reach the current schema", path);
        }
        break;
    }
    case DatabaseKind::NewerEquilorien:
        return core::makeError(core::ErrorCode::Unsupported, "database was created by a newer Equilorien version",
                               path);
    case DatabaseKind::Missing: return core::makeError(core::ErrorCode::NotFound, "database file does not exist", path);
    case DatabaseKind::UnrelatedSqlite:
        return core::makeError(core::ErrorCode::Validation, "file is a SQLite database but not an Equilorien workspace",
                               path);
    case DatabaseKind::Corrupted: return core::makeError(core::ErrorCode::Database, "database file is corrupted", path);
    case DatabaseKind::Unreadable: return core::makeError(core::ErrorCode::Io, "database file cannot be read", path);
    case DatabaseKind::Locked:
        return core::makeError(core::ErrorCode::Database, "database is locked by another process", path);
    }

    auto connection = persistence::Connection::open(path, readOnly ? persistence::OpenMode::ReadOnly
                                                                   : persistence::OpenMode::ReadWrite);
    if (!connection) {
        return connection.error();
    }
    WorkspaceInfo info{path, readOnly, status.value()};
    return std::unique_ptr<Workspace>(
        new Workspace(std::make_unique<persistence::Connection>(std::move(connection.value())), std::move(info),
                      StateRevision::initial()));
}

core::Status Workspace::requireWritable() const
{
    if (info_.readOnly) {
        return core::Status{core::makeError(core::ErrorCode::Unsupported, "workspace is open read-only", info_.path)};
    }
    return {};
}

core::Result<std::vector<responsibilities::Responsibility>> Workspace::listResponsibilities(std::int64_t limit) const
{
    persistence::ResponsibilityRepository repository(*connection_);
    auto page = repository.list({}, limit, 0);
    if (!page) {
        return page.error();
    }
    std::vector<responsibilities::Responsibility> result;
    result.reserve(page.value().items.size());
    for (const auto& record : page.value().items) {
        auto responsibility = fromRecord(record);
        if (!responsibility) {
            return responsibility.error();
        }
        result.push_back(std::move(responsibility.value()));
    }
    return result;
}

core::Result<responsibilities::Responsibility>
Workspace::addResponsibility(responsibilities::Responsibility responsibility)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    if (responsibility.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a responsibility needs a title");
    }
    if (responsibility.id.empty()) {
        responsibility.id = responsibilities::ResponsibilityId{core::generateUuidV4()};
    }
    if (responsibility.createdAt.time_since_epoch().count() == 0) {
        responsibility.createdAt = now();
    }
    if (const auto references = ensureReferences(*connection_, responsibility); !references) {
        return references.error();
    }
    persistence::ResponsibilityRepository repository(*connection_);
    auto inserted = repository.insert(toRecord(responsibility));
    if (!inserted) {
        return inserted.error();
    }
    revision_ = revision_.next();
    return fromRecord(inserted.value());
}

core::Status Workspace::updateResponsibility(const responsibilities::Responsibility& responsibility)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ResponsibilityRepository repository(*connection_);
    auto existing = repository.get(responsibility.id.value());
    if (!existing) {
        return existing.error();
    }
    if (!existing.value()) {
        return core::Status{
            core::makeError(core::ErrorCode::NotFound, "responsibility not found", responsibility.id.value())};
    }
    persistence::ResponsibilityRecord record = toRecord(responsibility);
    record.revision = existing.value()->revision;
    record.createdAt = existing.value()->createdAt;
    if (const auto references = ensureReferences(*connection_, responsibility); !references) {
        return references;
    }
    const auto updated = repository.update(record);
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

core::Status Workspace::archiveResponsibility(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ResponsibilityRepository repository(*connection_);
    const auto archived = repository.archive(id);
    if (archived) {
        revision_ = revision_.next();
    }
    return archived;
}

core::Result<std::vector<persistence::CourseRecord>> Workspace::listCourses(std::int64_t limit) const
{
    persistence::CourseRepository repository(*connection_);
    auto page = repository.list(limit, 0);
    if (!page) {
        return page.error();
    }
    return page.take().items;
}

core::Result<persistence::CourseRecord> Workspace::addCourse(persistence::CourseRecord course)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::CourseRepository repository(*connection_);
    auto inserted = repository.insert(std::move(course));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

core::Result<std::vector<persistence::CalendarEventRecord>> Workspace::listEvents(core::Instant from, core::Instant to,
                                                                                  std::int64_t limit) const
{
    persistence::CalendarEventRepository repository(*connection_);
    auto page = repository.listInRange(from, to, limit, 0);
    if (!page) {
        return page.error();
    }
    return page.take().items;
}

core::Result<persistence::CalendarEventRecord> Workspace::addEvent(persistence::CalendarEventRecord event)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::CalendarEventRepository repository(*connection_);
    if (event.calendarId.empty()) {
        const auto calendar = persistence::defaultCalendarId(*connection_, true);
        if (!calendar) {
            return calendar.error();
        }
        event.calendarId = calendar.value();
    }
    auto inserted = repository.insert(std::move(event));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

core::Status Workspace::updateEvent(const persistence::CalendarEventRecord& event)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::CalendarEventRepository repository(*connection_);
    const auto updated = repository.update(event);
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

core::Status Workspace::removeEvent(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::CalendarEventRepository repository(*connection_);
    const auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

core::Status Workspace::removeAssessment(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::AssessmentRepository repository(*connection_);
    const auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

core::Result<std::vector<persistence::RecoveryPolicyRecord>> Workspace::listRecoveryPolicies() const
{
    persistence::RecoveryPolicyRepository repository(*connection_);
    std::vector<persistence::RecoveryPolicyRecord> policies;
    const auto courses = listCourses();
    if (!courses) {
        return courses.error();
    }
    for (const auto& course : courses.value()) {
        const auto listed = repository.listByCourse(course.id);
        if (!listed) {
            return listed.error();
        }
        for (const auto& policy : listed.value()) {
            policies.push_back(policy);
        }
    }
    return policies;
}

core::Status Workspace::removeGradeRecord(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::GradeRecordRepository repository(*connection_);
    const auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

core::Status Workspace::removeAvailability(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ParticipantAvailabilityRepository repository(*connection_);
    const auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

core::Status Workspace::archiveParticipant(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ParticipantRepository repository(*connection_);
    const auto archived = repository.archive(id);
    if (archived) {
        revision_ = revision_.next();
    }
    return archived;
}

core::Status Workspace::archiveResource(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ResourceRepository repository(*connection_);
    const auto archived = repository.archive(id);
    if (archived) {
        revision_ = revision_.next();
    }
    return archived;
}

core::Status Workspace::removeActualSession(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ActualSessionRepository repository(*connection_);
    const auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

core::Result<std::string> Workspace::preference(const std::string& key, const std::string& fallback) const
{
    persistence::PreferenceRepository repository(*connection_);
    auto record = repository.get(key);
    if (!record) {
        return record.error();
    }
    if (!record.value()) {
        return fallback;
    }
    return record.value()->value;
}

core::Status Workspace::setPreference(const std::string& key, const std::string& value)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::PreferenceRepository repository(*connection_);
    persistence::PreferenceRecord record;
    record.key = key;
    record.value = value;
    const auto upserted = repository.upsert(record);
    if (upserted) {
        revision_ = revision_.next();
    }
    return upserted;
}

core::Result<Workspace::RecordedMetrics> Workspace::recordedMetrics(const std::string& responsibilityId) const
{
    persistence::ResponsibilityMetricRepository repository(*connection_);
    auto records = repository.listForResponsibility(responsibilityId);
    if (!records) {
        return records.error();
    }
    RecordedMetrics metrics;
    for (const auto& record : records.value()) {
        if (!record.numericValue.has_value()) {
            continue;
        }
        if (record.availability == "unknown" || record.availability == "not-applicable") {
            continue;
        }
        if (record.metricKey == "importance") {
            metrics.importance = record.numericValue;
        } else if (record.metricKey == "urgency") {
            metrics.urgency = record.numericValue;
        } else if (record.metricKey == "estimated_effort") {
            metrics.estimatedEffortMinutes = record.numericValue;
        }
    }
    return metrics;
}

core::Status Workspace::setRecordedMetric(const std::string& responsibilityId, const std::string& key, double value,
                                          const std::string& unit)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ResponsibilityMetricRepository repository(*connection_);
    persistence::ResponsibilityMetricRecord record;
    record.responsibilityId = responsibilityId;
    record.metricKey = key;
    record.numericValue = value;
    record.unit = unit;
    record.availability = "known";
    record.provenanceSource = "user";
    const auto stored = repository.upsert(record);
    if (!stored) {
        return stored.error();
    }
    revision_ = revision_.next();
    return {};
}

// --- scenarios -------------------------------------------------------------

core::Result<std::vector<persistence::ScenarioRecord>> Workspace::listScenarios() const
{
    persistence::ScenarioRepository repository(*connection_);
    return repository.list();
}

core::Result<persistence::ScenarioRecord> Workspace::createScenario(std::string name)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ScenarioRepository repository(*connection_);
    persistence::ScenarioRecord record;
    record.name = std::move(name);
    auto inserted = repository.insert(std::move(record));
    if (inserted) {
        revision_ = revision_.next();
        if (const auto rebased = rebaseScenario(inserted.value().id); !rebased) {
            return rebased.error();
        }
    }
    return inserted;
}

core::Status Workspace::renameScenario(const std::string& id, const std::string& name)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ScenarioRepository repository(*connection_);
    auto existing = repository.get(id);
    if (!existing) {
        return existing.error();
    }
    if (!existing.value()) {
        return core::Status{core::makeError(core::ErrorCode::NotFound, "no such scenario", id)};
    }
    const auto renamed = repository.rename(id, name, existing.value()->revision);
    if (renamed) {
        revision_ = revision_.next();
        return rebaseScenario(id);
    }
    return renamed;
}

core::Result<persistence::ScenarioRecord> Workspace::duplicateScenario(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ScenarioRepository repository(*connection_);
    auto copy = repository.duplicate(id);
    if (copy) {
        revision_ = revision_.next();
        if (const auto rebased = rebaseScenario(copy.value().id); !rebased) {
            return rebased.error();
        }
    }
    return copy;
}

core::Status Workspace::discardScenario(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ScenarioRepository repository(*connection_);
    const auto discarded = repository.discard(id);
    if (discarded) {
        revision_ = revision_.next();
    }
    return discarded;
}

core::Result<std::vector<persistence::ScenarioChangeRecord>>
Workspace::listScenarioChanges(const std::string& scenarioId) const
{
    persistence::ScenarioChangeRepository repository(*connection_);
    return repository.listForScenario(scenarioId);
}

core::Status Workspace::replaceScenarioChanges(const std::string& scenarioId,
                                               std::vector<persistence::ScenarioChangeRecord> changes)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ScenarioChangeRepository repository(*connection_);
    const auto replaced = repository.replaceForScenario(scenarioId, std::move(changes));
    if (replaced) {
        revision_ = revision_.next();
        return rebaseScenario(scenarioId);
    }
    return replaced;
}

core::Status Workspace::rebaseScenario(const std::string& id)
{
    auto statement = connection_->prepare("UPDATE scenarios SET baseline_revision = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (const auto bound = statement.value().bind(1, static_cast<std::int64_t>(revision_.value())); !bound) {
        return bound;
    }
    if (const auto bound = statement.value().bind(2, id); !bound) {
        return bound;
    }
    const auto stepped = statement.value().step();
    if (!stepped) {
        return stepped.error();
    }
    return {};
}

core::Status Workspace::addScenarioChange(const std::string& scenarioId, const std::string& entityKind,
                                          const std::string& entityId, const std::string& fieldName,
                                          const std::string& newValue)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    if (entityId.empty() || fieldName.empty()) {
        return core::makeError(core::ErrorCode::Validation, "choose an entity and a field", scenarioId);
    }

    persistence::ScenarioRepository scenarios(*connection_);
    auto scenario = scenarios.get(scenarioId);
    if (!scenario) {
        return scenario.error();
    }
    if (!scenario.value()) {
        return core::makeError(core::ErrorCode::NotFound, "no such scenario", scenarioId);
    }

    std::string oldValue;
    if (entityKind == "responsibility") {
        if (fieldName != "status" && fieldName != "title" && fieldName != "category" && fieldName != "deadline") {
            return core::makeError(core::ErrorCode::Unsupported, "cannot record field '" + fieldName + "'", entityId);
        }
        auto responsibilities = listResponsibilities(10000);
        if (!responsibilities) {
            return responsibilities.error();
        }
        const auto found = std::find_if(responsibilities.value().begin(), responsibilities.value().end(),
                                        [&entityId](const responsibilities::Responsibility& responsibility) {
                                            return responsibility.id.value() == entityId;
                                        });
        if (found == responsibilities.value().end()) {
            return core::makeError(core::ErrorCode::NotFound, "no such responsibility", entityId);
        }
        if (fieldName == "status") {
            oldValue = responsibilities::toString(found->status);
        } else if (fieldName == "title") {
            oldValue = found->title;
        } else if (fieldName == "deadline") {
            oldValue = found->deadline ? isoDateOf(*found->deadline) : std::string();
        } else {
            oldValue = found->categoryId;
        }
    } else if (entityKind == "course") {
        if (fieldName != "title" && fieldName != "status" && fieldName != "credits") {
            return core::makeError(core::ErrorCode::Unsupported, "cannot record field '" + fieldName + "'", entityId);
        }
        persistence::CourseRepository repository(*connection_);
        auto course = repository.get(entityId);
        if (!course) {
            return course.error();
        }
        if (!course.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such course", entityId);
        }
        if (fieldName == "title") {
            oldValue = course.value()->title;
        } else if (fieldName == "status") {
            oldValue = course.value()->status;
        } else {
            oldValue = canonicalNumber(course.value()->credits);
        }
    } else if (entityKind == "assessment") {
        if (fieldName != "title" && fieldName != "status" && fieldName != "weight" && fieldName != "dueAt" &&
            fieldName != "preparationMinutes" && fieldName != "targetPercentage") {
            return core::makeError(core::ErrorCode::Unsupported, "cannot record field '" + fieldName + "'", entityId);
        }
        persistence::AssessmentRepository repository(*connection_);
        auto assessment = repository.get(entityId);
        if (!assessment) {
            return assessment.error();
        }
        if (!assessment.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such assessment", entityId);
        }
        if (fieldName == "title") {
            oldValue = assessment.value()->title;
        } else if (fieldName == "status") {
            oldValue = assessment.value()->status;
        } else if (fieldName == "weight") {
            oldValue = canonicalNumber(assessment.value()->weight);
        } else if (fieldName == "dueAt") {
            oldValue = assessment.value()->dueAt ? isoDateOf(*assessment.value()->dueAt) : std::string();
        } else if (fieldName == "preparationMinutes") {
            oldValue = std::to_string(assessment.value()->preparationMinutes);
        } else {
            oldValue = assessment.value()->targetPercentage ? canonicalNumber(*assessment.value()->targetPercentage)
                                                            : std::string();
        }
    } else {
        return core::makeError(core::ErrorCode::Unsupported, "cannot record a change to '" + entityKind + "'",
                               entityId);
    }

    if (fieldName == "title" && newValue.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a title must not be empty", entityId);
    }
    if ((fieldName == "weight" || fieldName == "targetPercentage" || fieldName == "credits") && !newValue.empty()) {
        char* end = nullptr;
        std::strtod(newValue.c_str(), &end);
        if (end == newValue.c_str() || *end != '\0') {
            return core::makeError(core::ErrorCode::Validation, "expected a number", newValue);
        }
    }
    if ((fieldName == "dueAt" || fieldName == "deadline") && !newValue.empty()) {
        if (const auto parsed = instantFromIsoDate(newValue); !parsed) {
            return parsed.error();
        }
    }
    if (fieldName == "preparationMinutes" && !newValue.empty()) {
        char* end = nullptr;
        std::strtoll(newValue.c_str(), &end, 10);
        if (end == newValue.c_str() || *end != '\0') {
            return core::makeError(core::ErrorCode::Validation, "expected a whole number of minutes", newValue);
        }
    }

    persistence::ScenarioChangeRepository repository(*connection_);
    auto listed = repository.listForScenario(scenarioId);
    if (!listed) {
        return listed.error();
    }
    std::vector<persistence::ScenarioChangeRecord> changes = listed.take();
    bool replaced = false;
    for (auto& change : changes) {
        if (change.entityKind == entityKind && change.entityId == entityId && change.fieldName == fieldName) {
            change.newValue = newValue;
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        persistence::ScenarioChangeRecord change;
        change.scenarioId = scenarioId;
        change.entityKind = entityKind;
        change.entityId = entityId;
        change.fieldName = fieldName;
        change.oldValue = oldValue;
        change.newValue = newValue;
        changes.push_back(std::move(change));
    }
    return replaceScenarioChanges(scenarioId, std::move(changes));
}

core::Result<Workspace::ScenarioApplyPlan> Workspace::validateScenarioApply(const std::string& id) const
{
    return validateScenarioApplyFor(id, false);
}

core::Result<Workspace::ScenarioApplyPlan> Workspace::validateScenarioApplyFor(const std::string& id,
                                                                               bool reverse) const
{
    persistence::ScenarioRepository scenarios(*connection_);
    auto scenario = scenarios.get(id);
    if (!scenario) {
        return scenario.error();
    }
    if (!scenario.value()) {
        return core::makeError(core::ErrorCode::NotFound, "no such scenario", id);
    }
    // A revert is the undo of an apply that necessarily advanced the revision,
    // so it checks the produced values instead of the original baseline.
    if (!reverse && scenario.value()->baselineRevision != static_cast<std::int64_t>(revision_.value())) {
        return core::makeError(core::ErrorCode::Conflict,
                               "scenario baseline is out of date; its plan changed since it was recorded", id);
    }
    persistence::ScenarioChangeRepository changes(*connection_);
    auto listed = changes.listForScenario(id);
    if (!listed) {
        return listed.error();
    }
    if (listed.value().empty()) {
        return core::makeError(core::ErrorCode::Validation, "scenario has no changes to apply", id);
    }
    auto responsibilities = listResponsibilities(10000);
    if (!responsibilities) {
        return responsibilities.error();
    }
    for (const auto& change : listed.value()) {
        const std::string value = (reverse ? change.oldValue : change.newValue).value_or("");
        std::string current;
        bool hasCurrent = false;
        if (change.entityKind == "responsibility") {
            if (change.fieldName != "status" && change.fieldName != "title" && change.fieldName != "category" &&
                change.fieldName != "deadline") {
                return core::makeError(core::ErrorCode::Unsupported, "cannot apply field '" + change.fieldName + "'",
                                       change.entityId);
            }
            const auto found = std::find_if(responsibilities.value().begin(), responsibilities.value().end(),
                                            [&change](const responsibilities::Responsibility& responsibility) {
                                                return responsibility.id.value() == change.entityId;
                                            });
            if (found == responsibilities.value().end()) {
                return core::makeError(core::ErrorCode::NotFound, "the responsibility in this change no longer exists",
                                       change.entityId);
            }
            if (change.fieldName == "status") {
                current = responsibilities::toString(found->status);
            } else if (change.fieldName == "title") {
                current = found->title;
            } else if (change.fieldName == "deadline") {
                current = found->deadline ? isoDateOf(*found->deadline) : std::string();
            } else {
                current = found->categoryId;
            }
            hasCurrent = !current.empty();
        } else if (change.entityKind == "course") {
            if (change.fieldName != "title" && change.fieldName != "status" && change.fieldName != "credits") {
                return core::makeError(core::ErrorCode::Unsupported, "cannot apply field '" + change.fieldName + "'",
                                       change.entityId);
            }
            persistence::CourseRepository repository(*connection_);
            auto course = repository.get(change.entityId);
            if (!course) {
                return course.error();
            }
            if (!course.value()) {
                return core::makeError(core::ErrorCode::NotFound, "the course in this change no longer exists",
                                       change.entityId);
            }
            hasCurrent = true;
            if (change.fieldName == "title") {
                current = course.value()->title;
            } else if (change.fieldName == "status") {
                current = course.value()->status;
            } else {
                current = canonicalNumber(course.value()->credits);
            }
        } else if (change.entityKind == "assessment") {
            if (change.fieldName != "title" && change.fieldName != "status" && change.fieldName != "weight" &&
                change.fieldName != "dueAt" && change.fieldName != "preparationMinutes" &&
                change.fieldName != "targetPercentage") {
                return core::makeError(core::ErrorCode::Unsupported, "cannot apply field '" + change.fieldName + "'",
                                       change.entityId);
            }
            persistence::AssessmentRepository repository(*connection_);
            auto assessment = repository.get(change.entityId);
            if (!assessment) {
                return assessment.error();
            }
            if (!assessment.value()) {
                return core::makeError(core::ErrorCode::NotFound, "the assessment in this change no longer exists",
                                       change.entityId);
            }
            if (change.fieldName == "title") {
                current = assessment.value()->title;
            } else if (change.fieldName == "status") {
                current = assessment.value()->status;
            } else if (change.fieldName == "weight") {
                current = canonicalNumber(assessment.value()->weight);
            } else if (change.fieldName == "dueAt") {
                current = assessment.value()->dueAt ? isoDateOf(*assessment.value()->dueAt) : std::string();
            } else if (change.fieldName == "preparationMinutes") {
                current = std::to_string(assessment.value()->preparationMinutes);
            } else {
                current = assessment.value()->targetPercentage ? canonicalNumber(*assessment.value()->targetPercentage)
                                                               : std::string();
            }
            hasCurrent = !current.empty();
        } else {
            return core::makeError(core::ErrorCode::Unsupported, "cannot apply a change to '" + change.entityKind + "'",
                                   change.entityId);
        }

        // A stored old value is a promise about the state the scenario was
        // built from. If it no longer matches, someone changed the entity
        // meanwhile and the scenario must not silently overwrite that.
        const std::optional<std::string>& promised = reverse ? change.newValue : change.oldValue;
        if (hasCurrent && promised && !promised->empty() && *promised != current) {
            return core::makeError(core::ErrorCode::Conflict,
                                   reverse
                                       ? "the workspace no longer holds the values the scenario applied"
                                       : "the stored old value no longer matches the workspace; rebase the scenario",
                                   change.entityId);
        }
        if (change.fieldName == "title" && value.empty()) {
            return core::makeError(core::ErrorCode::Validation, "a title must not be empty", change.entityId);
        }
    }
    ScenarioApplyPlan plan;
    plan.scenarioId = id;
    plan.scenarioName = scenario.value()->name;
    plan.baselineRevision = static_cast<std::uint64_t>(scenario.value()->baselineRevision);
    plan.currentRevision = revision_.value();
    plan.changes = listed.take();
    return plan;
}

core::Status Workspace::applyScenario(const std::string& id) { return applyScenarioInternal(id, false); }

core::Status Workspace::revertScenarioApply(const std::string& id) { return applyScenarioInternal(id, true); }

core::Status Workspace::applyScenarioInternal(const std::string& id, bool reverse)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    auto plan = validateScenarioApplyFor(id, reverse);
    if (!plan) {
        return core::Status{plan.error()};
    }

    // Every change is applied in one transaction: either the whole validated
    // scenario lands or nothing does. The in-memory revision is restored when
    // the transaction rolls back.
    auto transaction = persistence::Transaction::begin(*connection_);
    if (!transaction) {
        return transaction.error();
    }
    const StateRevision revisionBefore = revision_;

    for (const auto& change : plan.value().changes) {
        const std::string value = (reverse ? change.oldValue : change.newValue).value_or("");
        if (change.entityKind == "responsibility") {
            auto responsibilities = listResponsibilities(10000);
            if (!responsibilities) {
                revision_ = revisionBefore;
                return core::Status{responsibilities.error()};
            }
            const auto found = std::find_if(responsibilities.value().begin(), responsibilities.value().end(),
                                            [&change](const responsibilities::Responsibility& responsibility) {
                                                return responsibility.id.value() == change.entityId;
                                            });
            if (found == responsibilities.value().end()) {
                revision_ = revisionBefore;
                return core::Status{core::makeError(
                    core::ErrorCode::NotFound, "the responsibility in this change no longer exists", change.entityId)};
            }
            responsibilities::Responsibility updated = *found;
            if (change.fieldName == "status") {
                const auto state = lifecycleFromString(value);
                if (!state) {
                    revision_ = revisionBefore;
                    return core::Status{core::makeError(core::ErrorCode::Validation,
                                                        "unknown lifecycle state '" + value + "'", change.entityId)};
                }
                updated.status = *state;
            } else if (change.fieldName == "title") {
                if (value.empty()) {
                    revision_ = revisionBefore;
                    return core::Status{core::makeError(core::ErrorCode::Validation, "a responsibility needs a title",
                                                        change.entityId)};
                }
                updated.title = value;
            } else if (change.fieldName == "deadline") {
                if (value.empty()) {
                    updated.deadline.reset();
                } else {
                    const auto parsed = instantFromIsoDate(value);
                    if (!parsed) {
                        revision_ = revisionBefore;
                        return core::Status{parsed.error()};
                    }
                    updated.deadline = parsed.value();
                }
            } else {
                updated.categoryId = value;
            }
            if (const auto stored = updateResponsibility(updated); !stored) {
                revision_ = revisionBefore;
                return stored;
            }
        } else if (change.entityKind == "course") {
            persistence::CourseRepository repository(*connection_);
            auto course = repository.get(change.entityId);
            if (!course) {
                revision_ = revisionBefore;
                return course.error();
            }
            if (!course.value()) {
                revision_ = revisionBefore;
                return core::makeError(core::ErrorCode::NotFound, "the course in this change no longer exists",
                                       change.entityId);
            }
            persistence::CourseRecord updated = course.value().value();
            if (change.fieldName == "title") {
                if (value.empty()) {
                    revision_ = revisionBefore;
                    return core::makeError(core::ErrorCode::Validation, "a course needs a title", change.entityId);
                }
                updated.title = value;
            } else if (change.fieldName == "credits") {
                updated.credits = std::strtod(value.c_str(), nullptr);
            } else {
                updated.status = value;
            }
            if (const auto stored = repository.update(updated); !stored) {
                revision_ = revisionBefore;
                return stored;
            }
            revision_ = revision_.next();
        } else if (change.entityKind == "assessment") {
            persistence::AssessmentRepository repository(*connection_);
            auto assessment = repository.get(change.entityId);
            if (!assessment) {
                revision_ = revisionBefore;
                return assessment.error();
            }
            if (!assessment.value()) {
                revision_ = revisionBefore;
                return core::makeError(core::ErrorCode::NotFound, "the assessment in this change no longer exists",
                                       change.entityId);
            }
            persistence::AssessmentRecord updated = assessment.value().value();
            if (change.fieldName == "title") {
                if (value.empty()) {
                    revision_ = revisionBefore;
                    return core::makeError(core::ErrorCode::Validation, "an assessment needs a title", change.entityId);
                }
                updated.title = value;
            } else if (change.fieldName == "weight") {
                updated.weight = std::strtod(value.c_str(), nullptr);
            } else if (change.fieldName == "dueAt") {
                if (value.empty()) {
                    updated.dueAt.reset();
                } else {
                    const auto parsed = instantFromIsoDate(value);
                    if (!parsed) {
                        revision_ = revisionBefore;
                        return core::Status{parsed.error()};
                    }
                    updated.dueAt = parsed.value();
                }
            } else if (change.fieldName == "preparationMinutes") {
                updated.preparationMinutes = std::strtoll(value.c_str(), nullptr, 10);
            } else if (change.fieldName == "targetPercentage") {
                updated.targetPercentage =
                    value.empty() ? std::nullopt : std::optional<double>(std::strtod(value.c_str(), nullptr));
            } else {
                updated.status = value;
            }
            if (const auto stored = repository.update(updated); !stored) {
                revision_ = revisionBefore;
                return stored;
            }
            revision_ = revision_.next();
        }
    }

    persistence::ScenarioRepository scenarios(*connection_);
    auto scenario = scenarios.get(id);
    if (!scenario) {
        revision_ = revisionBefore;
        return core::Status{scenario.error()};
    }
    if (scenario.value()) {
        persistence::ScenarioRecord record = scenario.value().value();
        record.status = reverse ? "draft" : "applied";
        const auto stored = scenarios.update(record);
        if (!stored) {
            revision_ = revisionBefore;
            return stored;
        }
        revision_ = revision_.next();
    }
    if (const auto committed = transaction.value().commit(); !committed) {
        revision_ = revisionBefore;
        return committed;
    }
    if (reverse) {
        // The reverted scenario is a draft again, recorded against the state
        // it now describes, so it can be applied again.
        return rebaseScenario(id);
    }
    return {};
}

// --- participants ----------------------------------------------------------

core::Result<std::vector<persistence::ParticipantRecord>> Workspace::listParticipants() const
{
    persistence::ParticipantRepository repository(*connection_);
    return repository.list();
}

core::Result<persistence::ParticipantRecord> Workspace::addParticipant(std::string name, std::string timeZone)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ParticipantRepository repository(*connection_);
    persistence::ParticipantRecord record;
    record.name = std::move(name);
    if (!timeZone.empty()) {
        record.timeZone = std::move(timeZone);
    }
    auto inserted = repository.insert(std::move(record));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

core::Result<std::vector<persistence::ParticipantAvailabilityRecord>>
Workspace::listAvailability(core::Instant from, core::Instant to) const
{
    persistence::ParticipantAvailabilityRepository repository(*connection_);
    return repository.listOverlapping(from, to);
}

core::Status Workspace::addAvailability(persistence::ParticipantAvailabilityRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ParticipantAvailabilityRepository repository(*connection_);
    const auto inserted = repository.insert(std::move(record));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted ? core::Status{} : core::Status{inserted.error()};
}

// --- coordination profiles -------------------------------------------------

core::Result<std::vector<persistence::ParticipantSkillRecord>>
Workspace::listParticipantSkills(const std::string& participantId) const
{
    persistence::ParticipantSkillRepository repository(*connection_);
    if (participantId.empty()) {
        return repository.listAll();
    }
    return repository.listForParticipant(participantId);
}

core::Result<persistence::ParticipantSkillRecord> Workspace::addParticipantSkill(const std::string& participantId,
                                                                                 const std::string& skill, int level)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ParticipantSkillRepository repository(*connection_);
    persistence::ParticipantSkillRecord record;
    record.participantId = participantId;
    record.skill = skill;
    record.level = level;
    auto stored = repository.upsert(std::move(record));
    if (stored) {
        revision_ = revision_.next();
    }
    return stored;
}

core::Result<std::vector<persistence::ParticipantRoleRecord>>
Workspace::listParticipantRoles(const std::string& participantId) const
{
    persistence::ParticipantRoleRepository repository(*connection_);
    return repository.listForParticipant(participantId);
}

core::Status Workspace::addParticipantRole(const std::string& participantId, const std::string& role)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ParticipantRoleRepository repository(*connection_);
    auto ensured = repository.ensure(role);
    if (!ensured) {
        return ensured.error();
    }
    auto assigned = repository.assign(participantId, ensured.value().id);
    if (assigned) {
        revision_ = revision_.next();
    }
    return assigned;
}

core::Result<persistence::ParticipantCommitmentRecord>
Workspace::addCommitment(persistence::ParticipantCommitmentRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ParticipantCommitmentRepository repository(*connection_);
    auto stored = repository.insert(std::move(record));
    if (stored) {
        revision_ = revision_.next();
    }
    return stored;
}

core::Result<std::vector<persistence::ParticipantCommitmentRecord>>
Workspace::listCommitments(const std::string& participantId) const
{
    persistence::ParticipantCommitmentRepository repository(*connection_);
    if (participantId.empty()) {
        return repository.listAll();
    }
    return repository.listForParticipant(participantId);
}

core::Status Workspace::removeCommitment(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ParticipantCommitmentRepository repository(*connection_);
    auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

core::Result<persistence::ParticipantPreferenceRecord>
Workspace::setParticipantPreference(persistence::ParticipantPreferenceRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ParticipantPreferenceRepository repository(*connection_);
    auto stored = repository.upsert(std::move(record));
    if (stored) {
        revision_ = revision_.next();
    }
    return stored;
}

core::Result<std::vector<persistence::ParticipantPreferenceRecord>> Workspace::listParticipantPreferences() const
{
    persistence::ParticipantPreferenceRepository repository(*connection_);
    return repository.list();
}

// --- tutoring requests and history -----------------------------------------

core::Result<persistence::StudentRequestRecord> Workspace::addStudentRequest(persistence::StudentRequestRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::StudentRequestRepository repository(*connection_);
    auto stored = repository.insert(std::move(record));
    if (stored) {
        revision_ = revision_.next();
    }
    return stored;
}

core::Result<std::vector<persistence::StudentRequestRecord>> Workspace::listStudentRequests() const
{
    persistence::StudentRequestRepository repository(*connection_);
    return repository.listAll();
}

core::Status Workspace::updateStudentRequest(persistence::StudentRequestRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::StudentRequestRepository repository(*connection_);
    auto updated = repository.update(std::move(record));
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

core::Status Workspace::removeStudentRequest(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::StudentRequestRepository repository(*connection_);
    auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

core::Result<std::vector<persistence::TutoringAssignmentRecord>> Workspace::listTutoringAssignments() const
{
    persistence::TutoringAssignmentRepository repository(*connection_);
    return repository.listAll();
}

core::Result<persistence::TutoringAssignmentRecord>
Workspace::applyTutoringAssignment(persistence::TutoringAssignmentRecord assignment,
                                   std::vector<persistence::FairnessObservationRecord> observations)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    auto transaction = persistence::Transaction::begin(*connection_, persistence::TransactionMode::Immediate);
    if (!transaction) {
        return transaction.error();
    }
    persistence::TutoringAssignmentRepository assignments(*connection_);
    auto inserted = assignments.insert(std::move(assignment));
    if (!inserted) {
        return inserted.error();
    }
    if (inserted.value().requestId) {
        persistence::StudentRequestRepository requests(*connection_);
        auto request = requests.get(*inserted.value().requestId);
        if (!request) {
            return request.error();
        }
        if (request.value()) {
            persistence::StudentRequestRecord updated = request.value().value();
            updated.status = "scheduled";
            if (auto status = requests.update(std::move(updated)); !status) {
                return status.error();
            }
        }
    }
    persistence::FairnessObservationRepository fairness(*connection_);
    for (auto& observation : observations) {
        auto stored = fairness.insert(std::move(observation));
        if (!stored) {
            return stored.error();
        }
    }
    if (auto committed = transaction.value().commit(); !committed) {
        return committed.error();
    }
    revision_ = revision_.next();
    return inserted;
}

core::Status Workspace::cancelTutoringAssignment(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    auto transaction = persistence::Transaction::begin(*connection_, persistence::TransactionMode::Immediate);
    if (!transaction) {
        return transaction.error();
    }
    persistence::TutoringAssignmentRepository assignments(*connection_);
    auto existing = assignments.get(id);
    if (!existing) {
        return existing.error();
    }
    if (!existing.value()) {
        return core::makeError(core::ErrorCode::NotFound, "no such tutoring assignment", id);
    }
    persistence::TutoringAssignmentRecord record = existing.value().value();
    if (record.state == "canceled") {
        return core::makeError(core::ErrorCode::Conflict, "the assignment is already canceled", id);
    }
    const std::optional<std::string> requestId = record.requestId;
    record.state = "canceled";
    if (auto updated = assignments.update(std::move(record)); !updated) {
        return updated;
    }
    if (requestId) {
        persistence::StudentRequestRepository requests(*connection_);
        auto request = requests.get(*requestId);
        if (!request) {
            return request.error();
        }
        if (request.value() && request.value().value().status == "scheduled") {
            persistence::StudentRequestRecord reopened = request.value().value();
            auto open = requests.findOpenForStudent(reopened.studentId);
            if (!open) {
                return open.error();
            }
            // A newer open request supersedes this one; reopening it would
            // violate the one-open-request rule.
            reopened.status = open.value() ? "canceled" : "open";
            if (auto status = requests.update(std::move(reopened)); !status) {
                return status;
            }
        }
    }
    if (auto committed = transaction.value().commit(); !committed) {
        return committed;
    }
    revision_ = revision_.next();
    return core::Status{};
}

core::Result<persistence::TutoringAssignmentRecord>
Workspace::reassignTutoringSession(const std::string& canceledId, core::Instant startsAt, core::Instant endsAt,
                                   int minutes, const std::string& rationale)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    auto transaction = persistence::Transaction::begin(*connection_, persistence::TransactionMode::Immediate);
    if (!transaction) {
        return transaction.error();
    }
    persistence::TutoringAssignmentRepository assignments(*connection_);
    auto existing = assignments.get(canceledId);
    if (!existing) {
        return existing.error();
    }
    if (!existing.value()) {
        return core::makeError(core::ErrorCode::NotFound, "no such tutoring assignment", canceledId);
    }
    const persistence::TutoringAssignmentRecord previous = existing.value().value();
    persistence::TutoringAssignmentRecord record;
    record.tutorId = previous.tutorId;
    record.studentId = previous.studentId;
    record.requestId = previous.requestId;
    {
        // Prefer the student's current open request so a superseded request is
        // not scheduled again.
        persistence::StudentRequestRepository requests(*connection_);
        auto open = requests.findOpenForStudent(previous.studentId);
        if (!open) {
            return open.error();
        }
        if (open.value()) {
            record.requestId = open.value()->id;
        }
    }
    record.subject = previous.subject;
    record.startsAt = startsAt;
    record.endsAt = endsAt;
    record.minutes = minutes;
    record.state = "applied";
    record.rationale = rationale;
    auto inserted = assignments.insert(std::move(record));
    if (!inserted) {
        return inserted.error();
    }
    if (inserted.value().requestId) {
        persistence::StudentRequestRepository requests(*connection_);
        auto request = requests.get(*inserted.value().requestId);
        if (!request) {
            return request.error();
        }
        if (request.value()) {
            persistence::StudentRequestRecord updated = request.value().value();
            updated.status = "scheduled";
            if (auto status = requests.update(std::move(updated)); !status) {
                return status.error();
            }
        }
    }
    if (auto committed = transaction.value().commit(); !committed) {
        return committed.error();
    }
    revision_ = revision_.next();
    return inserted;
}

core::Result<std::vector<persistence::FairnessObservationRecord>> Workspace::listFairnessObservations() const
{
    persistence::FairnessObservationRepository repository(*connection_);
    return repository.listAll();
}

core::Status Workspace::addFairnessObservations(std::vector<persistence::FairnessObservationRecord> observations)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::FairnessObservationRepository repository(*connection_);
    for (auto& observation : observations) {
        const auto inserted = repository.insert(std::move(observation));
        if (!inserted) {
            return inserted.error();
        }
    }
    revision_ = revision_.next();
    return {};
}

// --- coordination groups and resources -------------------------------------

core::Status Workspace::replaceCoordinationGroups(const std::vector<persistence::CoordinationGroupRecord>& groups)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::CoordinationGroupRepository repository(*connection_);
    auto replaced = repository.replaceAll(groups);
    if (replaced) {
        revision_ = revision_.next();
    }
    return replaced;
}

core::Result<std::vector<persistence::CoordinationGroupRecord>> Workspace::listCoordinationGroups() const
{
    persistence::CoordinationGroupRepository repository(*connection_);
    return repository.list();
}

core::Result<persistence::ResourceRecord> Workspace::addResource(persistence::ResourceRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ResourceRepository repository(*connection_);
    auto stored = repository.insert(std::move(record));
    if (stored) {
        revision_ = revision_.next();
    }
    return stored;
}

core::Result<std::vector<persistence::ResourceRecord>> Workspace::listResources() const
{
    persistence::ResourceRepository repository(*connection_);
    return repository.list();
}

core::Result<persistence::ResourceAvailabilityRecord>
Workspace::addResourceAvailability(persistence::ResourceAvailabilityRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ResourceAvailabilityRepository repository(*connection_);
    auto stored = repository.insert(std::move(record));
    if (stored) {
        revision_ = revision_.next();
    }
    return stored;
}

core::Result<std::vector<persistence::ResourceAvailabilityRecord>>
Workspace::listResourceAvailability(core::Instant from, core::Instant to) const
{
    persistence::ResourceAvailabilityRepository repository(*connection_);
    return repository.listOverlapping(from, to);
}

core::Status Workspace::addResourceBookings(std::vector<persistence::ResourceBookingRecord> bookings)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    auto transaction = persistence::Transaction::begin(*connection_, persistence::TransactionMode::Immediate);
    if (!transaction) {
        return transaction.error();
    }
    persistence::ResourceBookingRepository repository(*connection_);
    for (auto& booking : bookings) {
        auto stored = repository.insert(std::move(booking));
        if (!stored) {
            return stored.error();
        }
    }
    if (auto committed = transaction.value().commit(); !committed) {
        return committed;
    }
    revision_ = revision_.next();
    return core::Status{};
}

core::Result<std::vector<persistence::ResourceBookingRecord>> Workspace::listResourceBookings(core::Instant from,
                                                                                              core::Instant to) const
{
    persistence::ResourceBookingRepository repository(*connection_);
    return repository.listOverlapping(from, to);
}

// --- assessments and grade records -----------------------------------------

core::Result<std::vector<persistence::AssessmentRecord>> Workspace::listAssessments(const std::string& courseId) const
{
    persistence::AssessmentRepository repository(*connection_);
    return repository.listByCourse(courseId);
}

core::Result<persistence::AssessmentRecord> Workspace::addAssessment(persistence::AssessmentRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::AssessmentRepository repository(*connection_);
    auto inserted = repository.insert(std::move(record));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

core::Status Workspace::updateAssessment(const persistence::AssessmentRecord& record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::AssessmentRepository repository(*connection_);
    const auto updated = repository.update(record);
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

core::Result<std::vector<persistence::GradeRecordRecord>> Workspace::listGradeRecords(const std::string& courseId) const
{
    persistence::GradeRecordRepository repository(*connection_);
    return repository.listRecordedByCourse(courseId);
}

core::Result<persistence::GradeRecordRecord> Workspace::addGradeRecord(persistence::GradeRecordRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::GradeRecordRepository repository(*connection_);
    auto inserted = repository.insert(std::move(record));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

// --- decision runs ---------------------------------------------------------

core::Result<std::vector<persistence::DecisionRunRecord>> Workspace::listDecisionRuns() const
{
    persistence::DecisionRunRepository repository(*connection_);
    return repository.list();
}

core::Result<std::vector<persistence::DecisionResultRecord>>
Workspace::listDecisionResults(const std::string& runId) const
{
    persistence::DecisionResultRepository repository(*connection_);
    return repository.listByRun(runId);
}

// --- benefit models --------------------------------------------------------

core::Result<std::vector<persistence::BenefitModelRecord>> Workspace::listBenefitModels() const
{
    persistence::BenefitModelRepository repository(*connection_);
    return repository.list();
}

core::Result<std::optional<persistence::BenefitModelRecord>> Workspace::benefitModel(const std::string& id) const
{
    persistence::BenefitModelRepository repository(*connection_);
    return repository.get(id);
}

core::Result<persistence::BenefitModelRecord> Workspace::saveBenefitModel(persistence::BenefitModelRecord record)
{
    persistence::BenefitModelRepository repository(*connection_);
    if (record.id.empty()) {
        if (const auto writable = requireWritable(); !writable) {
            return writable.error();
        }
        auto inserted = repository.insert(std::move(record));
        if (inserted) {
            revision_ = revision_.next();
        }
        return inserted;
    }
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    const auto updated = repository.update(record);
    if (!updated) {
        return updated.error();
    }
    revision_ = revision_.next();
    return record;
}

core::Status Workspace::removeBenefitModel(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::BenefitModelRepository repository(*connection_);
    const auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

// --- sessions --------------------------------------------------------------

core::Result<std::vector<persistence::PlannedSessionRecord>> Workspace::listPlannedSessions(core::Instant from,
                                                                                            core::Instant to) const
{
    persistence::PlannedSessionRepository repository(*connection_);
    return repository.listInRange(from, to);
}

core::Result<std::vector<persistence::ActualSessionRecord>> Workspace::listActualSessions(core::Instant from,
                                                                                          core::Instant to) const
{
    persistence::ActualSessionRepository repository(*connection_);
    return repository.listInRange(from, to);
}

core::Result<std::optional<persistence::PlannedSessionRecord>> Workspace::plannedSession(const std::string& id) const
{
    persistence::PlannedSessionRepository repository(*connection_);
    return repository.get(id);
}

core::Result<persistence::ActualSessionRecord>
Workspace::startActualSession(const std::string& responsibilityId, std::optional<std::string> plannedSessionId,
                              core::Instant startedAt)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::ActualSessionRepository repository(*connection_);
    persistence::ActualSessionRecord record;
    record.responsibilityId = responsibilityId;
    record.plannedSessionId = std::move(plannedSessionId);
    record.startedAt = startedAt;
    record.outcome = "in-progress";
    auto inserted = repository.insert(record);
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

core::Status Workspace::finishActualSession(const std::string& sessionId, core::Instant endedAt,
                                            double progressFraction, const std::string& outcome)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ActualSessionRepository repository(*connection_);
    auto existing = repository.get(sessionId);
    if (!existing) {
        return existing.error();
    }
    if (!existing.value()) {
        return core::Status{core::makeError(core::ErrorCode::NotFound, "session not found", sessionId)};
    }
    persistence::ActualSessionRecord record = *existing.value();
    if (record.endedAt) {
        return core::Status{core::makeError(core::ErrorCode::Conflict, "session is already finished", sessionId)};
    }
    // Timestamps have second resolution and a session must be strictly
    // positive, so a session finished within its first second ends one second
    // after it started instead of being rejected.
    const core::Instant effectiveEnd =
        endedAt <= record.startedAt ? record.startedAt + std::chrono::seconds(1) : endedAt;
    record.endedAt = effectiveEnd;
    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(effectiveEnd - record.startedAt).count();
    record.minutes = elapsed > 0 ? elapsed / 60 : 0;
    record.progressFraction = progressFraction < 0.0 ? 0.0 : (progressFraction > 1.0 ? 1.0 : progressFraction);
    record.outcome = outcome;
    record.updatedAt = effectiveEnd;
    const auto updated = repository.update(record);
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

core::Result<std::optional<persistence::ActualSessionRecord>> Workspace::openActualSession() const
{
    persistence::ActualSessionRepository repository(*connection_);
    auto sessions = repository.listInRange(core::Instant(std::chrono::seconds(0)),
                                           core::Instant(std::chrono::seconds(4102444800LL)));
    if (!sessions) {
        return sessions.error();
    }
    for (const auto& session : sessions.value()) {
        if (!session.endedAt) {
            return std::optional<persistence::ActualSessionRecord>{session};
        }
    }
    return std::optional<persistence::ActualSessionRecord>{};
}

core::Result<std::optional<persistence::ActualSessionRecord>> Workspace::actualSession(const std::string& id) const
{
    persistence::ActualSessionRepository repository(*connection_);
    return repository.get(id);
}

core::Status Workspace::updateActualSession(const persistence::ActualSessionRecord& record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::ActualSessionRepository repository(*connection_);
    const auto updated = repository.update(record);
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

core::Result<persistence::PlannedSessionRecord> Workspace::addPlannedSession(persistence::PlannedSessionRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    persistence::PlannedSessionRepository repository(*connection_);
    auto inserted = repository.insert(std::move(record));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

core::Status Workspace::updatePlannedSession(const persistence::PlannedSessionRecord& record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::PlannedSessionRepository repository(*connection_);
    const auto updated = repository.update(record);
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

// --- reminders -------------------------------------------------------------

core::Result<std::vector<Workspace::ReminderRecord>> Workspace::listReminders(core::Instant from,
                                                                              core::Instant to) const
{
    auto statement = connection_->prepare(
        "SELECT id, responsibility_id, event_id, remind_at, channel, status, created_at, updated_at "
        "FROM reminders WHERE remind_at >= ? AND remind_at < ? ORDER BY remind_at, id");
    if (!statement) {
        return statement.error();
    }
    if (const auto bound = statement.value().bind(1, static_cast<std::int64_t>(from.time_since_epoch().count()));
        !bound) {
        return bound.error();
    }
    if (const auto bound = statement.value().bind(2, static_cast<std::int64_t>(to.time_since_epoch().count()));
        !bound) {
        return bound.error();
    }
    std::vector<ReminderRecord> reminders;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == persistence::StepResult::Done) {
            break;
        }
        ReminderRecord record;
        record.id = statement.value().columnText(0);
        record.responsibilityId = statement.value().columnTextOptional(1);
        record.eventId = statement.value().columnTextOptional(2);
        record.remindAt = core::Instant(std::chrono::seconds(statement.value().columnInt64(3)));
        record.channel = statement.value().columnText(4);
        record.status = statement.value().columnText(5);
        record.createdAt = core::Instant(std::chrono::seconds(statement.value().columnInt64(6)));
        record.updatedAt = core::Instant(std::chrono::seconds(statement.value().columnInt64(7)));
        reminders.push_back(std::move(record));
    }
    return reminders;
}

core::Result<Workspace::ReminderRecord> Workspace::addReminder(ReminderRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    if (record.responsibilityId.has_value() == record.eventId.has_value()) {
        return core::makeError(core::ErrorCode::Validation, "a reminder targets exactly one responsibility or event");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    auto statement =
        connection_->prepare("INSERT INTO reminders(id, responsibility_id, event_id, remind_at, channel, status) "
                             "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    auto& prepared = statement.value();
    if (const auto bound = prepared.bind(1, record.id); !bound) {
        return bound.error();
    }
    if (const auto bound = prepared.bind(2, record.responsibilityId); !bound) {
        return bound.error();
    }
    if (const auto bound = prepared.bind(3, record.eventId); !bound) {
        return bound.error();
    }
    if (const auto bound = prepared.bind(4, static_cast<std::int64_t>(record.remindAt.time_since_epoch().count()));
        !bound) {
        return bound.error();
    }
    if (const auto bound = prepared.bind(5, record.channel); !bound) {
        return bound.error();
    }
    if (const auto bound = prepared.bind(6, record.status); !bound) {
        return bound.error();
    }
    const auto stepped = prepared.step();
    if (!stepped) {
        return stepped.error();
    }
    revision_ = revision_.next();
    const auto nowSeconds = std::chrono::duration_cast<std::chrono::seconds>(now().time_since_epoch()).count();
    record.createdAt = core::Instant(std::chrono::seconds(nowSeconds));
    record.updatedAt = record.createdAt;
    return record;
}

core::Status Workspace::updateReminder(const ReminderRecord& record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    auto statement = connection_->prepare(
        "UPDATE reminders SET remind_at = ?, status = ?, channel = ?, updated_at = unixepoch() WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    auto& prepared = statement.value();
    if (const auto bound = prepared.bind(1, static_cast<std::int64_t>(record.remindAt.time_since_epoch().count()));
        !bound) {
        return bound;
    }
    if (const auto bound = prepared.bind(2, record.status); !bound) {
        return bound;
    }
    if (const auto bound = prepared.bind(3, record.channel); !bound) {
        return bound;
    }
    if (const auto bound = prepared.bind(4, record.id); !bound) {
        return bound;
    }
    const auto stepped = prepared.step();
    if (!stepped) {
        return stepped.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "reminder not found", record.id);
    }
    revision_ = revision_.next();
    return {};
}

core::Status Workspace::removeReminder(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    auto statement = connection_->prepare("DELETE FROM reminders WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (const auto bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    const auto stepped = statement.value().step();
    if (!stepped) {
        return stepped.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "reminder not found", id);
    }
    revision_ = revision_.next();
    return {};
}

// --- follow-ups ------------------------------------------------------------

core::Result<std::vector<persistence::FollowUpRecord>> Workspace::listFollowUps(core::Instant from,
                                                                                core::Instant to) const
{
    persistence::FollowUpRepository repository(*connection_);
    return repository.listInRange(from, to);
}

core::Result<std::vector<persistence::FollowUpRecord>> Workspace::listOpenFollowUps() const
{
    persistence::FollowUpRepository repository(*connection_);
    return repository.listOpen();
}

core::Result<persistence::FollowUpRecord> Workspace::addFollowUp(persistence::FollowUpRecord record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable.error();
    }
    if (record.responsibilityId.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a follow-up needs a responsibility");
    }
    if (record.dueAt.time_since_epoch().count() <= 0) {
        return core::makeError(core::ErrorCode::Validation, "a follow-up needs a due time");
    }
    if (!isSupportedRecurrence(record.recurrence)) {
        return core::makeError(core::ErrorCode::Validation, "unsupported recurrence '" + record.recurrence + "'");
    }
    persistence::FollowUpRepository repository(*connection_);
    auto inserted = repository.insert(std::move(record));
    if (inserted) {
        revision_ = revision_.next();
    }
    return inserted;
}

core::Status Workspace::transitionFollowUp(const std::string& id, const std::string& state, core::Instant at)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    const auto target = followUpStateFrom(state);
    if (!target) {
        return core::makeError(core::ErrorCode::Validation, "unknown follow-up state '" + state + "'", id);
    }
    persistence::FollowUpRepository repository(*connection_);
    auto existing = repository.get(id);
    if (!existing) {
        return existing.error();
    }
    if (!existing.value()) {
        return core::makeError(core::ErrorCode::NotFound, "no such follow-up", id);
    }
    persistence::FollowUpRecord record = existing.value().value();
    const FollowUpState current = followUpStateFrom(record.state).value_or(FollowUpState::Pending);
    if (!canTransition(current, *target)) {
        return core::makeError(
            core::ErrorCode::Validation,
            std::string("a follow-up cannot move from '") + toString(current) + "' to '" + toString(*target) + "'", id);
    }
    if (current == *target) {
        return core::Status{};
    }

    auto transaction = persistence::Transaction::begin(*connection_);
    if (!transaction) {
        return transaction.error();
    }
    record.state = toString(*target);
    if (*target == FollowUpState::Acknowledged) {
        record.acknowledgedAt = at;
    } else if (*target == FollowUpState::Dismissed) {
        record.dismissedAt = at;
    } else if (*target == FollowUpState::Completed) {
        record.completedAt = at;
    } else if (*target == FollowUpState::Pending) {
        record.dismissedAt.reset();
        record.acknowledgedAt.reset();
    }
    if (const auto updated = repository.update(record); !updated) {
        return updated;
    }

    if (*target == FollowUpState::Completed) {
        const auto next =
            nextFollowUpOccurrence(record.dueAt, record.recurrence, static_cast<int>(record.recurrenceInterval));
        if (next) {
            persistence::FollowUpRecord occurrence = record;
            occurrence.id.clear();
            occurrence.dueAt = *next;
            occurrence.state = toString(FollowUpState::Pending);
            occurrence.acknowledgedAt.reset();
            occurrence.dismissedAt.reset();
            occurrence.completedAt.reset();
            occurrence.rescheduledFrom.reset();
            occurrence.revision = 1;
            if (const auto stored = repository.insert(std::move(occurrence)); !stored) {
                return stored.error();
            }
        }
    }
    if (const auto committed = transaction.value().commit(); !committed) {
        return committed;
    }
    revision_ = revision_.next();
    return {};
}

core::Status Workspace::rescheduleFollowUp(const std::string& id, core::Instant dueAt)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    if (dueAt.time_since_epoch().count() <= 0) {
        return core::makeError(core::ErrorCode::Validation, "a follow-up needs a due time", id);
    }
    persistence::FollowUpRepository repository(*connection_);
    auto existing = repository.get(id);
    if (!existing) {
        return existing.error();
    }
    if (!existing.value()) {
        return core::makeError(core::ErrorCode::NotFound, "no such follow-up", id);
    }
    persistence::FollowUpRecord record = existing.value().value();
    const FollowUpState current = followUpStateFrom(record.state).value_or(FollowUpState::Pending);
    if (current == FollowUpState::Completed) {
        return core::makeError(core::ErrorCode::Validation, "a completed follow-up cannot be rescheduled", id);
    }
    record.rescheduledFrom = record.dueAt;
    record.dueAt = dueAt;
    record.state = toString(FollowUpState::Pending);
    record.acknowledgedAt.reset();
    record.dismissedAt.reset();
    const auto updated = repository.update(record);
    if (updated) {
        revision_ = revision_.next();
    }
    return updated;
}

core::Status Workspace::removeFollowUp(const std::string& id)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::FollowUpRepository repository(*connection_);
    const auto removed = repository.remove(id);
    if (removed) {
        revision_ = revision_.next();
    }
    return removed;
}

// --- grading policy --------------------------------------------------------

core::Result<std::vector<Workspace::GradingCategoryInfo>>
Workspace::listGradingCategories(const std::string& courseId) const
{
    auto statement = connection_->prepare("SELECT gc.name, gc.weight, gc.drop_lowest FROM grading_categories gc "
                                          "JOIN grading_policies gp ON gp.id = gc.policy_id "
                                          "WHERE gp.course_id = ? ORDER BY gc.name");
    if (!statement) {
        return statement.error();
    }
    if (const auto bound = statement.value().bind(1, courseId); !bound) {
        return bound.error();
    }
    std::vector<GradingCategoryInfo> categories;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == persistence::StepResult::Done) {
            break;
        }
        GradingCategoryInfo info;
        info.name = statement.value().columnText(0);
        info.weight = statement.value().columnDouble(1);
        if (!statement.value().columnIsNull(2)) {
            info.dropLowest = static_cast<int>(statement.value().columnInt64(2));
        }
        categories.push_back(std::move(info));
    }
    return categories;
}

core::Result<std::string> Workspace::gradingPolicyType(const std::string& courseId) const
{
    auto statement = connection_->prepare(
        "SELECT policy_type FROM grading_policies WHERE course_id = ? ORDER BY created_at DESC LIMIT 1");
    if (!statement) {
        return statement.error();
    }
    if (const auto bound = statement.value().bind(1, courseId); !bound) {
        return bound.error();
    }
    const auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == persistence::StepResult::Done) {
        return std::string{};
    }
    return statement.value().columnText(0);
}

// --- calibration -----------------------------------------------------------

core::Result<std::vector<persistence::CalibrationProposalRecord>> Workspace::listCalibrationProposals() const
{
    // The repository lists per model, so the distinct model ids are read first.
    auto statement = connection_->prepare(
        "SELECT DISTINCT calibration_model_id FROM calibration_proposals ORDER BY calibration_model_id");
    if (!statement) {
        return statement.error();
    }
    std::vector<std::string> modelIds;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == persistence::StepResult::Done) {
            break;
        }
        modelIds.push_back(statement.value().columnText(0));
    }
    persistence::CalibrationProposalRepository repository(*connection_);
    std::vector<persistence::CalibrationProposalRecord> proposals;
    for (const auto& modelId : modelIds) {
        auto listed = repository.listByModel(modelId);
        if (!listed) {
            return listed.error();
        }
        for (auto& record : listed.value()) {
            proposals.push_back(std::move(record));
        }
    }
    return proposals;
}

core::Result<std::optional<persistence::CalibrationProposalRecord>>
Workspace::calibrationProposal(const std::string& id) const
{
    persistence::CalibrationProposalRepository repository(*connection_);
    return repository.get(id);
}

core::Status Workspace::updateCalibrationProposal(const persistence::CalibrationProposalRecord& record)
{
    if (const auto writable = requireWritable(); !writable) {
        return writable;
    }
    persistence::CalibrationProposalRepository repository(*connection_);
    const auto stored = repository.update(record);
    if (stored) {
        revision_ = revision_.next();
    }
    return stored;
}

core::Result<std::vector<persistence::DurationObservationRecord>> Workspace::listDurationObservations() const
{
    persistence::DurationObservationRepository repository(*connection_);
    return repository.listForResponsibility(std::nullopt);
}

} // namespace equilorien::application
