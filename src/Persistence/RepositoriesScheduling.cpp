#include "Persistence/Repositories.h"

#include "Persistence/RepositorySupport.h"
#include "Persistence/Transaction.h"

namespace equilorien::persistence {

using namespace detail;

// ---------------------------------------------------------------------------
// CalendarRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kCalendarColumns = "id, name, time_zone, is_default, created_at, updated_at, archived_at";

CalendarRecord readCalendar(const Statement& statement)
{
    CalendarRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.timeZone = statement.columnText(2);
    record.isDefault = statement.columnInt64(3) != 0;
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(6));
    return record;
}

} // namespace

core::Result<CalendarRecord> CalendarRepository::insert(CalendarRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "calendar name must not be empty", "calendars");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "calendars"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO calendars(id, name, time_zone, is_default, created_at, updated_at, archived_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.timeZone)(record.isDefault)(toEpochSeconds(record.createdAt))
        (toEpochSeconds(record.updatedAt))(record.archivedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<CalendarRecord>> CalendarRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalendarColumns
                                          + " FROM calendars WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<CalendarRecord>{};
    }
    return std::optional<CalendarRecord>{readCalendar(statement.value())};
}

core::Result<std::vector<CalendarRecord>> CalendarRepository::list(bool includeArchived) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kCalendarColumns + " FROM calendars"
        + (includeArchived ? "" : " WHERE archived_at IS NULL") + " ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<CalendarRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readCalendar(statement.value()));
    }
    return records;
}

core::Status CalendarRepository::update(CalendarRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "calendar name must not be empty", "calendars");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE calendars SET name = ?, time_zone = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.timeZone)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "calendar", record.id);
}

core::Status CalendarRepository::setDefault(const std::string& id)
{
    auto transaction = Transaction::begin(*connection_);
    if (!transaction) {
        return transaction.error();
    }
    auto clear = connection_->prepare("UPDATE calendars SET is_default = 0 WHERE is_default = 1 AND id <> ?");
    if (!clear) {
        return clear.error();
    }
    if (core::Status bound = clear.value().bind(1, id); !bound) {
        return bound;
    }
    auto cleared = clear.value().step();
    if (!cleared) {
        return cleared.error();
    }
    auto set = connection_->prepare("UPDATE calendars SET is_default = 1 WHERE id = ?");
    if (!set) {
        return set.error();
    }
    if (core::Status bound = set.value().bind(1, id); !bound) {
        return bound;
    }
    auto setted = set.value().step();
    if (!setted) {
        return setted.error();
    }
    if (core::Status changed = requireChanged(*connection_, "calendar", id); !changed) {
        return changed;
    }
    return transaction.value().commit();
}

core::Status CalendarRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE calendars SET archived_at = ?, updated_at = ? WHERE id = ? AND archived_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(stamp)(stamp)(id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "calendar", id);
}

core::Status CalendarRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM calendars WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "calendar", id);
}

// ---------------------------------------------------------------------------
// AvailabilityWindowRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kAvailabilityWindowColumns =
    "id, calendar_id, weekday, start_minute_of_day, end_minute_of_day, effective_from, "
    "effective_to, created_at, updated_at";

AvailabilityWindowRecord readAvailabilityWindow(const Statement& statement)
{
    AvailabilityWindowRecord record;
    record.id = statement.columnText(0);
    record.calendarId = statement.columnTextOptional(1);
    record.weekday = static_cast<int>(statement.columnInt64(2));
    record.startMinuteOfDay = static_cast<int>(statement.columnInt64(3));
    record.endMinuteOfDay = static_cast<int>(statement.columnInt64(4));
    record.effectiveFrom = optionalInstant(statement.columnInt64Optional(5));
    record.effectiveTo = optionalInstant(statement.columnInt64Optional(6));
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    return record;
}

core::Status validateWindow(int weekday, int startMinute, int endMinute)
{
    if (weekday < 1 || weekday > 7) {
        return core::makeError(core::ErrorCode::Validation, "weekday must be 1..7",
                               "availability_windows");
    }
    if (startMinute < 0 || endMinute > 1440 || endMinute <= startMinute) {
        return core::makeError(core::ErrorCode::Validation,
                               "minutes must be within 0..1440 and end after start",
                               "availability_windows");
    }
    return core::Status{};
}

} // namespace

core::Result<AvailabilityWindowRecord>
AvailabilityWindowRepository::insert(AvailabilityWindowRecord record)
{
    if (core::Status valid = validateWindow(record.weekday, record.startMinuteOfDay,
                                            record.endMinuteOfDay);
        !valid) {
        return valid.error();
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "availability_windows"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO availability_windows(id, calendar_id, weekday, start_minute_of_day, "
        "end_minute_of_day, effective_from, effective_to, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.calendarId)(record.weekday)(record.startMinuteOfDay)
        (record.endMinuteOfDay)(record.effectiveFrom)(record.effectiveTo)
        (toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<AvailabilityWindowRecord>>
AvailabilityWindowRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAvailabilityWindowColumns
                                          + " FROM availability_windows WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<AvailabilityWindowRecord>{};
    }
    return std::optional<AvailabilityWindowRecord>{readAvailabilityWindow(statement.value())};
}

core::Result<std::vector<AvailabilityWindowRecord>> AvailabilityWindowRepository::listAll() const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kAvailabilityWindowColumns
        + " FROM availability_windows ORDER BY weekday, start_minute_of_day, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<AvailabilityWindowRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAvailabilityWindow(statement.value()));
    }
    return records;
}

core::Result<std::vector<AvailabilityWindowRecord>>
AvailabilityWindowRepository::listForCalendar(const std::string& calendarId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kAvailabilityWindowColumns
        + " FROM availability_windows WHERE calendar_id = ? "
          "ORDER BY weekday, start_minute_of_day, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, calendarId); !bound) {
        return bound.error();
    }
    std::vector<AvailabilityWindowRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAvailabilityWindow(statement.value()));
    }
    return records;
}

core::Status AvailabilityWindowRepository::update(AvailabilityWindowRecord record)
{
    if (core::Status valid = validateWindow(record.weekday, record.startMinuteOfDay,
                                            record.endMinuteOfDay);
        !valid) {
        return valid;
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE availability_windows SET calendar_id = ?, weekday = ?, start_minute_of_day = ?, "
        "end_minute_of_day = ?, effective_from = ?, effective_to = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.calendarId)(record.weekday)(record.startMinuteOfDay)(record.endMinuteOfDay)
        (record.effectiveFrom)(record.effectiveTo)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "availability window", record.id);
}

core::Status AvailabilityWindowRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM availability_windows WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "availability window", id);
}

// ---------------------------------------------------------------------------
// TimeConstraintRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kTimeConstraintColumns =
    "id, responsibility_id, constraint_kind, starts_at, ends_at, created_at, updated_at";

TimeConstraintRecord readTimeConstraint(const Statement& statement)
{
    TimeConstraintRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnTextOptional(1);
    record.constraintKind = statement.columnText(2);
    record.startsAt = fromEpochSeconds(statement.columnInt64(3));
    record.endsAt = fromEpochSeconds(statement.columnInt64(4));
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

} // namespace

core::Result<TimeConstraintRecord> TimeConstraintRepository::insert(TimeConstraintRecord record)
{
    if (record.endsAt <= record.startsAt) {
        return core::makeError(core::ErrorCode::Validation, "ends_at must be after starts_at",
                               "time_constraints");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "time_constraints"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO time_constraints(id, responsibility_id, constraint_kind, starts_at, ends_at, "
        "created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.constraintKind)(toEpochSeconds(record.startsAt))
        (toEpochSeconds(record.endsAt))(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<TimeConstraintRecord>>
TimeConstraintRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kTimeConstraintColumns
                                          + " FROM time_constraints WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<TimeConstraintRecord>{};
    }
    return std::optional<TimeConstraintRecord>{readTimeConstraint(statement.value())};
}

core::Result<std::vector<TimeConstraintRecord>>
TimeConstraintRepository::listForResponsibility(const std::string& responsibilityId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kTimeConstraintColumns
        + " FROM time_constraints WHERE responsibility_id = ? ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, responsibilityId); !bound) {
        return bound.error();
    }
    std::vector<TimeConstraintRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readTimeConstraint(statement.value()));
    }
    return records;
}

core::Result<std::vector<TimeConstraintRecord>>
TimeConstraintRepository::listOverlapping(core::Instant from, core::Instant to) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kTimeConstraintColumns
        + " FROM time_constraints WHERE starts_at < ? AND ends_at > ? ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<TimeConstraintRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readTimeConstraint(statement.value()));
    }
    return records;
}

core::Status TimeConstraintRepository::update(TimeConstraintRecord record)
{
    if (record.endsAt <= record.startsAt) {
        return core::makeError(core::ErrorCode::Validation, "ends_at must be after starts_at",
                               "time_constraints");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE time_constraints SET responsibility_id = ?, constraint_kind = ?, starts_at = ?, "
        "ends_at = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.responsibilityId)(record.constraintKind)(toEpochSeconds(record.startsAt))
        (toEpochSeconds(record.endsAt))(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "time constraint", record.id);
}

core::Status TimeConstraintRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM time_constraints WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "time constraint", id);
}

// ---------------------------------------------------------------------------
// ProtectedWindowRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kProtectedWindowColumns =
    "id, calendar_id, title, starts_at, ends_at, protection_level, created_at, updated_at";

ProtectedWindowRecord readProtectedWindow(const Statement& statement)
{
    ProtectedWindowRecord record;
    record.id = statement.columnText(0);
    record.calendarId = statement.columnTextOptional(1);
    record.title = statement.columnText(2);
    record.startsAt = fromEpochSeconds(statement.columnInt64(3));
    record.endsAt = fromEpochSeconds(statement.columnInt64(4));
    record.protectionLevel = statement.columnText(5);
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(7));
    return record;
}

} // namespace

core::Result<ProtectedWindowRecord> ProtectedWindowRepository::insert(ProtectedWindowRecord record)
{
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "protected window needs a title",
                               "protected_windows");
    }
    if (record.endsAt <= record.startsAt) {
        return core::makeError(core::ErrorCode::Validation, "ends_at must be after starts_at",
                               "protected_windows");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "protected_windows"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO protected_windows(id, calendar_id, title, starts_at, ends_at, protection_level, "
        "created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.calendarId)(record.title)(toEpochSeconds(record.startsAt))
        (toEpochSeconds(record.endsAt))(record.protectionLevel)(toEpochSeconds(record.createdAt))
        (toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ProtectedWindowRecord>>
ProtectedWindowRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kProtectedWindowColumns
                                          + " FROM protected_windows WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<ProtectedWindowRecord>{};
    }
    return std::optional<ProtectedWindowRecord>{readProtectedWindow(statement.value())};
}

core::Result<std::vector<ProtectedWindowRecord>> ProtectedWindowRepository::listAll() const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kProtectedWindowColumns
        + " FROM protected_windows ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ProtectedWindowRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readProtectedWindow(statement.value()));
    }
    return records;
}

core::Result<std::vector<ProtectedWindowRecord>>
ProtectedWindowRepository::listOverlapping(core::Instant from, core::Instant to) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kProtectedWindowColumns
        + " FROM protected_windows WHERE starts_at < ? AND ends_at > ? ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<ProtectedWindowRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readProtectedWindow(statement.value()));
    }
    return records;
}

core::Status ProtectedWindowRepository::update(ProtectedWindowRecord record)
{
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "protected window needs a title",
                               "protected_windows");
    }
    if (record.endsAt <= record.startsAt) {
        return core::makeError(core::ErrorCode::Validation, "ends_at must be after starts_at",
                               "protected_windows");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE protected_windows SET calendar_id = ?, title = ?, starts_at = ?, ends_at = ?, "
        "protection_level = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.calendarId)(record.title)(toEpochSeconds(record.startsAt))
        (toEpochSeconds(record.endsAt))(record.protectionLevel)(toEpochSeconds(record.updatedAt))
        (record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "protected window", record.id);
}

core::Status ProtectedWindowRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM protected_windows WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "protected window", id);
}

// ---------------------------------------------------------------------------
// PlanRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kPlanColumns =
    "id, name, status, solver_status, objective_value, created_at, updated_at, archived_at";

PlanRecord readPlan(const Statement& statement)
{
    PlanRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.status = statement.columnText(2);
    record.solverStatus = statement.columnText(3);
    record.objectiveValue = optionalDouble(statement, 4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(6));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(7));
    return record;
}

constexpr const char* kPlanEntryColumns =
    "id, plan_id, responsibility_id, starts_at, ends_at, planned_minutes, sequence, created_at";

PlanEntryRecord readPlanEntry(const Statement& statement)
{
    PlanEntryRecord record;
    record.id = statement.columnText(0);
    record.planId = statement.columnText(1);
    record.responsibilityId = statement.columnText(2);
    record.startsAt = fromEpochSeconds(statement.columnInt64(3));
    record.endsAt = fromEpochSeconds(statement.columnInt64(4));
    record.plannedMinutes = statement.columnInt64(5);
    record.sequence = statement.columnInt64(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    return record;
}

constexpr const char* kScheduleRevisionColumns = "id, plan_id, revision, reason, created_at";

ScheduleRevisionRecord readScheduleRevision(const Statement& statement)
{
    ScheduleRevisionRecord record;
    record.id = statement.columnText(0);
    record.planId = statement.columnText(1);
    record.revision = statement.columnInt64(2);
    record.reason = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

} // namespace

core::Result<PlanRecord> PlanRepository::insert(PlanRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "plan name must not be empty", "plans");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "plans"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO plans(id, name, status, solver_status, objective_value, created_at, updated_at, "
        "archived_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.status)(record.solverStatus)(record.objectiveValue)
        (toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt))(record.archivedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<PlanRecord>> PlanRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kPlanColumns + " FROM plans WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<PlanRecord>{};
    }
    return std::optional<PlanRecord>{readPlan(statement.value())};
}

core::Result<std::vector<PlanRecord>> PlanRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kPlanColumns
                                          + " FROM plans WHERE archived_at IS NULL ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<PlanRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readPlan(statement.value()));
    }
    return records;
}

core::Status PlanRepository::update(PlanRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "plan name must not be empty", "plans");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE plans SET name = ?, status = ?, solver_status = ?, objective_value = ?, updated_at = ? "
        "WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.status)(record.solverStatus)(record.objectiveValue)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "plan", record.id);
}

core::Status PlanRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE plans SET archived_at = ?, updated_at = ? WHERE id = ? AND archived_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(stamp)(stamp)(id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "plan", id);
}

core::Status PlanRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM plans WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "plan", id);
}

core::Result<PlanEntryRecord> PlanRepository::addEntry(PlanEntryRecord record)
{
    if (record.endsAt <= record.startsAt) {
        return core::makeError(core::ErrorCode::Validation, "ends_at must be after starts_at",
                               "plan_entries");
    }
    if (record.plannedMinutes < 0) {
        return core::makeError(core::ErrorCode::Validation, "planned minutes must not be negative",
                               "plan_entries");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "plan_entries"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO plan_entries(id, plan_id, responsibility_id, starts_at, ends_at, planned_minutes, "
        "sequence, created_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.planId)(record.responsibilityId)(toEpochSeconds(record.startsAt))
        (toEpochSeconds(record.endsAt))(record.plannedMinutes)(record.sequence)
        (toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<PlanEntryRecord>> PlanRepository::listEntries(const std::string& planId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kPlanEntryColumns
        + " FROM plan_entries WHERE plan_id = ? ORDER BY sequence, starts_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, planId); !bound) {
        return bound.error();
    }
    std::vector<PlanEntryRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readPlanEntry(statement.value()));
    }
    return records;
}

core::Status PlanRepository::removeEntry(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM plan_entries WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "plan entry", id);
}

core::Result<ScheduleRevisionRecord> PlanRepository::addRevision(ScheduleRevisionRecord record)
{
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "schedule_revisions"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO schedule_revisions(id, plan_id, revision, reason, created_at) "
        "VALUES(?, ?, CASE WHEN ? > 0 THEN ? ELSE COALESCE((SELECT MAX(revision) FROM schedule_revisions "
        "WHERE plan_id = ?), 0) + 1 END, ?, ?) RETURNING revision");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.planId)(record.revision)(record.revision)(record.planId)(record.reason)
        (toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "insert returned no row", "schedule_revisions");
    }
    record.revision = statement.value().columnInt64(0);
    return record;
}

core::Result<std::vector<ScheduleRevisionRecord>>
PlanRepository::listRevisions(const std::string& planId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kScheduleRevisionColumns
        + " FROM schedule_revisions WHERE plan_id = ? ORDER BY revision");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, planId); !bound) {
        return bound.error();
    }
    std::vector<ScheduleRevisionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readScheduleRevision(statement.value()));
    }
    return records;
}

// ---------------------------------------------------------------------------
// ReminderRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kReminderColumns =
    "id, responsibility_id, event_id, remind_at, channel, status, created_at, updated_at";

ReminderRecord readReminder(const Statement& statement)
{
    ReminderRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnTextOptional(1);
    record.eventId = statement.columnTextOptional(2);
    record.remindAt = fromEpochSeconds(statement.columnInt64(3));
    record.channel = statement.columnText(4);
    record.status = statement.columnText(5);
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(7));
    return record;
}

} // namespace

core::Result<ReminderRecord> ReminderRepository::insert(ReminderRecord record)
{
    if (record.responsibilityId.has_value() == record.eventId.has_value()) {
        return core::makeError(core::ErrorCode::Validation,
                               "a reminder targets exactly one of a responsibility or an event",
                               "reminders");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "reminders"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO reminders(id, responsibility_id, event_id, remind_at, channel, status, created_at, "
        "updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.eventId)(toEpochSeconds(record.remindAt))
        (record.channel)(record.status)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ReminderRecord>> ReminderRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kReminderColumns
                                          + " FROM reminders WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<ReminderRecord>{};
    }
    return std::optional<ReminderRecord>{readReminder(statement.value())};
}

core::Result<std::vector<ReminderRecord>> ReminderRepository::listDue(core::Instant upTo) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kReminderColumns
        + " FROM reminders WHERE status = 'pending' AND remind_at <= ? ORDER BY remind_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, toEpochSeconds(upTo)); !bound) {
        return bound.error();
    }
    std::vector<ReminderRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readReminder(statement.value()));
    }
    return records;
}

core::Status ReminderRepository::update(ReminderRecord record)
{
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE reminders SET remind_at = ?, channel = ?, status = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(record.remindAt))(record.channel)(record.status)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "reminder", record.id);
}

core::Status ReminderRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM reminders WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "reminder", id);
}

// ---------------------------------------------------------------------------
// AppointmentRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kAppointmentColumns =
    "id, title, starts_at, ends_at, kind, location, required_preparation_minutes, travel_minutes, "
    "attendance_required, cancellation_notice_minutes, reschedulable, participant_inconvenience, "
    "alternative_arrangements, confirmation_state, created_at, updated_at";

AppointmentRecord readAppointment(const Statement& statement)
{
    AppointmentRecord record;
    record.id = statement.columnText(0);
    record.title = statement.columnText(1);
    record.startsAt = fromEpochSeconds(statement.columnInt64(2));
    record.endsAt = fromEpochSeconds(statement.columnInt64(3));
    record.kind = statement.columnText(4);
    record.location = statement.columnText(5);
    record.requiredPreparationMinutes = statement.columnInt64(6);
    record.travelMinutes = statement.columnInt64(7);
    record.attendanceRequired = statement.columnInt64(8) != 0;
    record.cancellationNoticeMinutes = statement.columnInt64(9);
    record.reschedulable = statement.columnInt64(10) != 0;
    record.participantInconvenience = static_cast<int>(statement.columnInt64(11));
    record.alternativeArrangements = statement.columnText(12);
    record.confirmationState = statement.columnText(13);
    record.createdAt = fromEpochSeconds(statement.columnInt64(14));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(15));
    return record;
}

core::Result<std::vector<std::string>> participantsOf(Connection& connection, const std::string& appointmentId)
{
    auto statement = connection.prepare(
        "SELECT participant_id FROM appointment_participants WHERE appointment_id = ? ORDER BY participant_id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, appointmentId); !bound) {
        return bound.error();
    }
    std::vector<std::string> participants;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        participants.push_back(statement.value().columnText(0));
    }
    return participants;
}

core::Status replaceParticipants(Connection& connection, const std::string& appointmentId,
                                 const std::vector<std::string>& participantIds)
{
    auto remove = connection.prepare("DELETE FROM appointment_participants WHERE appointment_id = ?");
    if (!remove) {
        return remove.error();
    }
    if (core::Status bound = remove.value().bind(1, appointmentId); !bound) {
        return bound;
    }
    auto removed = remove.value().step();
    if (!removed) {
        return removed.error();
    }
    for (const std::string& participantId : participantIds) {
        auto insert = connection.prepare(
            "INSERT OR IGNORE INTO appointment_participants(appointment_id, participant_id) VALUES(?, ?)");
        if (!insert) {
            return insert.error();
        }
        if (core::Status bound = insert.value().bind(1, appointmentId); !bound) {
            return bound;
        }
        if (core::Status bound = insert.value().bind(2, participantId); !bound) {
            return bound;
        }
        auto inserted = insert.value().step();
        if (!inserted) {
            return inserted.error();
        }
    }
    return {};
}

core::Status validateAppointment(const AppointmentRecord& record)
{
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "appointment title must not be empty", "appointments");
    }
    if (record.endsAt < record.startsAt) {
        return core::makeError(core::ErrorCode::Validation, "appointment ends before it starts", "appointments");
    }
    return {};
}

} // namespace

core::Result<AppointmentRecord> AppointmentRepository::insert(AppointmentRecord record)
{
    if (core::Status valid = validateAppointment(record); !valid) {
        return valid.error();
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "appointments"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();

    auto transaction = Transaction::begin(*connection_);
    if (!transaction) {
        return transaction.error();
    }
    auto statement = connection_->prepare(
        "INSERT INTO appointments(id, title, starts_at, ends_at, kind, location, required_preparation_minutes, "
        "travel_minutes, attendance_required, cancellation_notice_minutes, reschedulable, "
        "participant_inconvenience, alternative_arrangements, confirmation_state, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.title)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))(record.kind)
        (record.location)(record.requiredPreparationMinutes)(record.travelMinutes)(record.attendanceRequired)
        (record.cancellationNoticeMinutes)(record.reschedulable)(record.participantInconvenience)
        (record.alternativeArrangements)(record.confirmationState)(toEpochSeconds(record.createdAt))
        (toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (core::Status participants = replaceParticipants(*connection_, record.id, record.participantIds);
        !participants) {
        return participants.error();
    }
    if (core::Status committed = transaction.value().commit(); !committed) {
        return committed.error();
    }
    return record;
}

core::Result<std::optional<AppointmentRecord>> AppointmentRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAppointmentColumns
                                          + " FROM appointments WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<AppointmentRecord>{};
    }
    AppointmentRecord record = readAppointment(statement.value());
    auto participants = participantsOf(*connection_, record.id);
    if (!participants) {
        return participants.error();
    }
    record.participantIds = std::move(participants.value());
    return std::optional<AppointmentRecord>{std::move(record)};
}

core::Result<std::vector<AppointmentRecord>> AppointmentRepository::listInRange(core::Instant from,
                                                                                core::Instant to) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAppointmentColumns
                                          + " FROM appointments WHERE starts_at < ? AND ends_at > ? "
                                            "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, toEpochSeconds(to)); !bound) {
        return bound.error();
    }
    if (core::Status bound = statement.value().bind(2, toEpochSeconds(from)); !bound) {
        return bound.error();
    }
    std::vector<AppointmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        AppointmentRecord record = readAppointment(statement.value());
        auto participants = participantsOf(*connection_, record.id);
        if (!participants) {
            return participants.error();
        }
        record.participantIds = std::move(participants.value());
        records.push_back(std::move(record));
    }
    return records;
}

core::Status AppointmentRepository::update(AppointmentRecord record)
{
    if (core::Status valid = validateAppointment(record); !valid) {
        return valid;
    }
    record.updatedAt = now();

    auto transaction = Transaction::begin(*connection_);
    if (!transaction) {
        return transaction.error();
    }
    auto statement = connection_->prepare(
        "UPDATE appointments SET title = ?, starts_at = ?, ends_at = ?, kind = ?, location = ?, "
        "required_preparation_minutes = ?, travel_minutes = ?, attendance_required = ?, "
        "cancellation_notice_minutes = ?, reschedulable = ?, participant_inconvenience = ?, "
        "alternative_arrangements = ?, confirmation_state = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.title)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))(record.kind)
        (record.location)(record.requiredPreparationMinutes)(record.travelMinutes)(record.attendanceRequired)
        (record.cancellationNoticeMinutes)(record.reschedulable)(record.participantInconvenience)
        (record.alternativeArrangements)(record.confirmationState)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (core::Status participants = replaceParticipants(*connection_, record.id, record.participantIds);
        !participants) {
        return participants;
    }
    if (core::Status changed = requireChanged(*connection_, "appointment", record.id); !changed) {
        return changed;
    }
    return transaction.value().commit();
}

core::Status AppointmentRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM appointments WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "appointment", id);
}

// ---------------------------------------------------------------------------
// DeadlineRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kDeadlineColumns =
    "id, label, at, kind, subject_kind, subject_id, affects_eligibility, grace_minutes, time_zone, "
    "created_at, updated_at";

DeadlineRecord readDeadline(const Statement& statement)
{
    DeadlineRecord record;
    record.id = statement.columnText(0);
    record.label = statement.columnText(1);
    record.at = fromEpochSeconds(statement.columnInt64(2));
    record.kind = statement.columnText(3);
    record.subjectKind = statement.columnText(4);
    record.subjectId = statement.columnText(5);
    record.affectsEligibility = statement.columnInt64(6) != 0;
    record.graceMinutes = statement.columnInt64Optional(7);
    record.timeZone = statement.columnText(8);
    record.createdAt = fromEpochSeconds(statement.columnInt64(9));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(10));
    return record;
}

} // namespace

core::Result<DeadlineRecord> DeadlineRepository::insert(DeadlineRecord record)
{
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "deadlines"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO deadlines(id, label, at, kind, subject_kind, subject_id, affects_eligibility, "
        "grace_minutes, time_zone, created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.label)(toEpochSeconds(record.at))(record.kind)(record.subjectKind)(record.subjectId)
        (record.affectsEligibility)(record.graceMinutes)(record.timeZone)(toEpochSeconds(record.createdAt))
        (toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<DeadlineRecord>> DeadlineRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDeadlineColumns
                                          + " FROM deadlines WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<DeadlineRecord>{};
    }
    return std::optional<DeadlineRecord>{readDeadline(statement.value())};
}

core::Result<std::vector<DeadlineRecord>> DeadlineRepository::listForSubject(const std::string& subjectKind,
                                                                              const std::string& subjectId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDeadlineColumns
                                          + " FROM deadlines WHERE subject_kind = ? AND subject_id = ? "
                                            "ORDER BY at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, subjectKind); !bound) {
        return bound.error();
    }
    if (core::Status bound = statement.value().bind(2, subjectId); !bound) {
        return bound.error();
    }
    std::vector<DeadlineRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDeadline(statement.value()));
    }
    return records;
}

core::Result<std::vector<DeadlineRecord>> DeadlineRepository::listUpTo(core::Instant limit) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDeadlineColumns
                                          + " FROM deadlines WHERE at <= ? ORDER BY at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, toEpochSeconds(limit)); !bound) {
        return bound.error();
    }
    std::vector<DeadlineRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDeadline(statement.value()));
    }
    return records;
}

core::Status DeadlineRepository::update(DeadlineRecord record)
{
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE deadlines SET label = ?, at = ?, kind = ?, subject_kind = ?, subject_id = ?, "
        "affects_eligibility = ?, grace_minutes = ?, time_zone = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.label)(toEpochSeconds(record.at))(record.kind)(record.subjectKind)(record.subjectId)
        (record.affectsEligibility)(record.graceMinutes)(record.timeZone)(toEpochSeconds(record.updatedAt))
        (record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "deadline", record.id);
}

core::Status DeadlineRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM deadlines WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "deadline", id);
}

} // namespace equilorien::persistence
