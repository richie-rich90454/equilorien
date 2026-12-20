#include "Persistence/Repositories.h"

#include "Core/Uuid.h"
#include "Persistence/Internal.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include <optional>
#include <utility>

namespace equilorien::persistence {

namespace {

using detail::fromEpochSeconds;
using detail::now;
using detail::toEpochSeconds;

core::Instant ensureTimestamp(core::Instant value)
{
    return value.time_since_epoch().count() == 0 ? now() : value;
}

std::optional<std::int64_t> optionalSeconds(const std::optional<core::Instant>& value)
{
    if (!value) {
        return std::nullopt;
    }
    return toEpochSeconds(*value);
}

std::optional<core::Instant> optionalInstant(const std::optional<std::int64_t>& value)
{
    if (!value) {
        return std::nullopt;
    }
    return fromEpochSeconds(*value);
}

// NULL and 0.0 are different answers; keep them apart.
std::optional<double> optionalDouble(const Statement& statement, int index)
{
    if (statement.columnIsNull(index)) {
        return std::nullopt;
    }
    return statement.columnDouble(index);
}

// Sequential, 1-based parameter binding that reports the first failure.
class Binder {
public:
    explicit Binder(Statement& statement) : statement_(&statement) {}

    Binder& operator()(const std::string& value) { forward(statement_->bind(index_++, value)); return *this; }
    Binder& operator()(const char* value) { forward(statement_->bind(index_++, value)); return *this; }
    Binder& operator()(std::int64_t value) { forward(statement_->bind(index_++, value)); return *this; }
    Binder& operator()(int value) { forward(statement_->bind(index_++, value)); return *this; }
    Binder& operator()(double value) { forward(statement_->bind(index_++, value)); return *this; }
    Binder& operator()(bool value) { forward(statement_->bind(index_++, value)); return *this; }
    Binder& operator()(const std::optional<std::string>& value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(const std::optional<std::int64_t>& value)
    {
        forward(statement_->bind(index_++, value));
        return *this;
    }
    Binder& operator()(const std::optional<core::Instant>& value)
    {
        forward(statement_->bind(index_++, optionalSeconds(value)));
        return *this;
    }
    Binder& operator()(const std::optional<double>& value)
    {
        forward(value ? statement_->bind(index_++, *value) : statement_->bindNull(index_++));
        return *this;
    }

    [[nodiscard]] bool ok() const { return error_.has_value() == false; }
    [[nodiscard]] const core::Error& error() const { return *error_; }

private:
    void forward(core::Status status)
    {
        if (!status && !error_) {
            error_ = status.error();
        }
    }

    Statement* statement_;
    int index_{1};
    std::optional<core::Error> error_;
};

core::Status validateUuid(const std::string& id, const char* table)
{
    if (!core::isUuid(id)) {
        return core::makeError(core::ErrorCode::InvalidArgument, "identifier is not a UUID", table);
    }
    return core::Status{};
}

// --- preferences ------------------------------------------------------------
constexpr const char* kPreferenceColumns = "key, value, updated_at, revision";

PreferenceRecord readPreference(const Statement& statement)
{
    PreferenceRecord record;
    record.key = statement.columnText(0);
    record.value = statement.columnText(1);
    record.updatedAt = fromEpochSeconds(statement.columnInt64(2));
    record.revision = statement.columnInt64(3);
    return record;
}

// --- responsibilities -------------------------------------------------------
constexpr const char* kResponsibilityColumns =
    "id, title, description, type_id, category_id, domain_id, parent_id, owner_id, status, "
    "scheduling_behavior, notes, earliest_start, target_date, deadline, deadline_type, "
    "created_at, updated_at, archived_at, revision";

ResponsibilityRecord readResponsibility(const Statement& statement)
{
    ResponsibilityRecord record;
    record.id = statement.columnText(0);
    record.title = statement.columnText(1);
    record.description = statement.columnText(2);
    record.typeId = statement.columnTextOptional(3);
    record.categoryId = statement.columnTextOptional(4);
    record.domainId = statement.columnTextOptional(5);
    record.parentId = statement.columnTextOptional(6);
    record.ownerId = statement.columnText(7);
    record.status = statement.columnText(8);
    record.schedulingBehavior = statement.columnText(9);
    record.notes = statement.columnText(10);
    record.earliestStart = optionalInstant(statement.columnInt64Optional(11));
    record.targetDate = optionalInstant(statement.columnInt64Optional(12));
    record.deadline = optionalInstant(statement.columnInt64Optional(13));
    record.deadlineType = statement.columnText(14);
    record.createdAt = fromEpochSeconds(statement.columnInt64(15));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(16));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(17));
    record.revision = statement.columnInt64(18);
    return record;
}

// --- courses ----------------------------------------------------------------
constexpr const char* kCourseColumns =
    "id, term_id, code, title, instructor, credits, status, created_at, updated_at, archived_at, revision";

CourseRecord readCourse(const Statement& statement)
{
    CourseRecord record;
    record.id = statement.columnText(0);
    record.termId = statement.columnTextOptional(1);
    record.code = statement.columnText(2);
    record.title = statement.columnText(3);
    record.instructor = statement.columnText(4);
    record.credits = statement.columnDouble(5);
    record.status = statement.columnText(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(9));
    record.revision = statement.columnInt64(10);
    return record;
}

// --- calendar events --------------------------------------------------------
constexpr const char* kCalendarEventColumns =
    "id, calendar_id, title, description, starts_at, ends_at, all_day, location, status, "
    "created_at, updated_at, deleted_at, revision, external_uid, external_recurrence_id, "
    "external_sequence, external_last_modified, external_dtstamp, external_source";

CalendarEventRecord readCalendarEvent(const Statement& statement)
{
    CalendarEventRecord record;
    record.id = statement.columnText(0);
    record.calendarId = statement.columnText(1);
    record.title = statement.columnText(2);
    record.description = statement.columnText(3);
    record.startsAt = fromEpochSeconds(statement.columnInt64(4));
    record.endsAt = fromEpochSeconds(statement.columnInt64(5));
    record.allDay = statement.columnInt64(6) != 0;
    record.location = statement.columnText(7);
    record.status = statement.columnText(8);
    record.createdAt = fromEpochSeconds(statement.columnInt64(9));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(10));
    record.deletedAt = optionalInstant(statement.columnInt64Optional(11));
    record.revision = statement.columnInt64(12);
    record.externalUid = statement.columnText(13);
    record.externalRecurrenceId = statement.columnText(14);
    record.externalSequence = statement.columnInt64(15);
    record.externalLastModified = statement.columnText(16);
    record.externalDtstamp = statement.columnText(17);
    record.externalSource = statement.columnText(18);
    return record;
}

} // namespace

// ---------------------------------------------------------------------------
// PreferenceRepository
// ---------------------------------------------------------------------------
core::Status PreferenceRepository::upsert(PreferenceRecord& record)
{
    if (record.key.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "preference key must not be empty", "preferences");
    }
    record.updatedAt = now();
    auto statement =
        connection_->prepare("INSERT INTO preferences(key, value, updated_at, revision) VALUES(?, ?, ?, 1) "
                             "ON CONFLICT(key) DO UPDATE SET value = excluded.value, "
                             "updated_at = excluded.updated_at, revision = preferences.revision + 1 "
                             "RETURNING revision");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.key)(record.value)(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "upsert returned no row", "preferences");
    }
    record.revision = statement.value().columnInt64(0);
    return core::Status{};
}

core::Result<std::optional<PreferenceRecord>> PreferenceRepository::get(const std::string& key) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kPreferenceColumns
                                          + " FROM preferences WHERE key = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, key); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<PreferenceRecord>{};
    }
    return std::optional<PreferenceRecord>{readPreference(statement.value())};
}

core::Result<std::vector<PreferenceRecord>> PreferenceRepository::list() const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kPreferenceColumns + " FROM preferences ORDER BY key");
    if (!statement) {
        return statement.error();
    }
    std::vector<PreferenceRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readPreference(statement.value()));
    }
    return records;
}

core::Status PreferenceRepository::remove(const std::string& key)
{
    auto statement = connection_->prepare("DELETE FROM preferences WHERE key = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, key); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such preference", key);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// ResponsibilityRepository
// ---------------------------------------------------------------------------
core::Result<ResponsibilityRecord> ResponsibilityRepository::insert(ResponsibilityRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "responsibilities"); !valid) {
        return valid.error();
    }
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "title must not be empty", "responsibilities");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO responsibilities(id, title, description, type_id, category_id, domain_id, parent_id, "
        "owner_id, status, scheduling_behavior, notes, earliest_start, target_date, deadline, deadline_type, "
        "created_at, updated_at, archived_at, revision) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.title)(record.description)(record.typeId)(record.categoryId)(record.domainId)
        (record.parentId)(record.ownerId)(record.status)(record.schedulingBehavior)(record.notes)
        (record.earliestStart)(record.targetDate)(record.deadline)(record.deadlineType)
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

core::Result<std::optional<ResponsibilityRecord>> ResponsibilityRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResponsibilityColumns
                                          + " FROM responsibilities WHERE id = ? AND deleted_at IS NULL");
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
        return std::optional<ResponsibilityRecord>{};
    }
    return std::optional<ResponsibilityRecord>{readResponsibility(statement.value())};
}

core::Result<Page<ResponsibilityRecord>> ResponsibilityRepository::list(const std::string& statusFilter,
                                                                       std::int64_t limit,
                                                                       std::int64_t offset) const
{
    const bool filtered = !statusFilter.empty();
    const std::string where = filtered ? " WHERE deleted_at IS NULL AND status = ?" : " WHERE deleted_at IS NULL";

    auto count = connection_->prepare("SELECT COUNT(*) FROM responsibilities" + where);
    if (!count) {
        return count.error();
    }
    if (filtered) {
        if (core::Status bound = count.value().bind(1, statusFilter); !bound) {
            return bound.error();
        }
    }
    auto countRow = count.value().step();
    if (!countRow) {
        return countRow.error();
    }

    auto statement = connection_->prepare(std::string("SELECT ") + kResponsibilityColumns
                                          + " FROM responsibilities" + where
                                          + " ORDER BY created_at, id LIMIT ? OFFSET ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    if (filtered) {
        binder(statusFilter);
    }
    binder(limit)(offset);
    if (!binder.ok()) {
        return binder.error();
    }

    Page<ResponsibilityRecord> page;
    page.total = count.value().columnInt64(0);
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        page.items.push_back(readResponsibility(statement.value()));
    }
    return page;
}

core::Status ResponsibilityRepository::update(ResponsibilityRecord record)
{
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "title must not be empty", "responsibilities");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE responsibilities SET title = ?, description = ?, type_id = ?, category_id = ?, "
        "domain_id = ?, parent_id = ?, owner_id = ?, status = ?, scheduling_behavior = ?, notes = ?, "
        "earliest_start = ?, target_date = ?, deadline = ?, deadline_type = ?, updated_at = ?, "
        "revision = revision + 1 "
        "WHERE id = ? AND revision = ? AND deleted_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.title)(record.description)(record.typeId)(record.categoryId)(record.domainId)
        (record.parentId)(record.ownerId)(record.status)(record.schedulingBehavior)(record.notes)
        (record.earliestStart)(record.targetDate)(record.deadline)(record.deadlineType)
        (toEpochSeconds(record.updatedAt))(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such responsibility", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status ResponsibilityRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE responsibilities SET status = 'archived', archived_at = ?, updated_at = ?, "
        "revision = revision + 1 WHERE id = ? AND deleted_at IS NULL");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such responsibility", id);
    }
    return core::Status{};
}

core::Status ResponsibilityRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibilities WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such responsibility", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// CourseRepository
// ---------------------------------------------------------------------------
core::Result<CourseRecord> CourseRepository::insert(CourseRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "courses"); !valid) {
        return valid.error();
    }
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "course title must not be empty", "courses");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO courses(id, term_id, code, title, instructor, credits, status, created_at, "
        "updated_at, archived_at, revision) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.termId)(record.code)(record.title)(record.instructor)(record.credits)
        (record.status)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt))(record.archivedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<CourseRecord>> CourseRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCourseColumns
                                          + " FROM courses WHERE id = ?");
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
        return std::optional<CourseRecord>{};
    }
    return std::optional<CourseRecord>{readCourse(statement.value())};
}

core::Result<Page<CourseRecord>> CourseRepository::list(std::int64_t limit, std::int64_t offset) const
{
    auto count = connection_->prepare("SELECT COUNT(*) FROM courses");
    if (!count) {
        return count.error();
    }
    auto countRow = count.value().step();
    if (!countRow) {
        return countRow.error();
    }

    auto statement = connection_->prepare(std::string("SELECT ") + kCourseColumns
                                          + " FROM courses ORDER BY created_at, id LIMIT ? OFFSET ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(limit)(offset);
    if (!binder.ok()) {
        return binder.error();
    }

    Page<CourseRecord> page;
    page.total = count.value().columnInt64(0);
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        page.items.push_back(readCourse(statement.value()));
    }
    return page;
}

core::Status CourseRepository::update(CourseRecord record)
{
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE courses SET term_id = ?, code = ?, title = ?, instructor = ?, credits = ?, "
        "status = ?, updated_at = ?, revision = revision + 1 WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.termId)(record.code)(record.title)(record.instructor)(record.credits)(record.status)
        (toEpochSeconds(record.updatedAt))(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such course", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status CourseRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE courses SET status = 'archived', archived_at = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such course", id);
    }
    return core::Status{};
}

core::Status CourseRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM courses WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such course", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// CalendarEventRepository
// ---------------------------------------------------------------------------
core::Result<CalendarEventRecord> CalendarEventRepository::insert(CalendarEventRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "calendar_events"); !valid) {
        return valid.error();
    }
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "event title must not be empty", "calendar_events");
    }
    if (record.endsAt < record.startsAt) {
        return core::makeError(core::ErrorCode::Validation, "event ends before it starts", "calendar_events");
    }
    if (record.calendarId.empty()) {
        auto calendar = defaultCalendarId(*connection_, true);
        if (!calendar) {
            return calendar.error();
        }
        record.calendarId = calendar.value();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO calendar_events(id, calendar_id, title, description, starts_at, ends_at, "
        "all_day, location, status, created_at, updated_at, deleted_at, revision, external_uid, "
        "external_recurrence_id, external_sequence, external_last_modified, external_dtstamp, "
        "external_source) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.calendarId)(record.title)(record.description)(toEpochSeconds(record.startsAt))
        (toEpochSeconds(record.endsAt))(record.allDay)(record.location)(record.status)
        (toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt))(record.deletedAt)
        (record.externalUid)(record.externalRecurrenceId)(record.externalSequence)
        (record.externalLastModified)(record.externalDtstamp)(record.externalSource);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<CalendarEventRecord>> CalendarEventRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalendarEventColumns
                                          + " FROM calendar_events WHERE id = ? AND deleted_at IS NULL");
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
        return std::optional<CalendarEventRecord>{};
    }
    return std::optional<CalendarEventRecord>{readCalendarEvent(statement.value())};
}

core::Result<std::optional<CalendarEventRecord>> CalendarEventRepository::findByExternalIdentity(
    const std::string& calendarId, const std::string& uid, const std::string& recurrenceId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalendarEventColumns
                                          + " FROM calendar_events WHERE calendar_id = ? AND external_uid = ? "
                                            "AND external_recurrence_id = ? AND deleted_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, calendarId); !bound) {
        return bound.error();
    }
    if (core::Status bound = statement.value().bind(2, uid); !bound) {
        return bound.error();
    }
    if (core::Status bound = statement.value().bind(3, recurrenceId); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<CalendarEventRecord>{};
    }
    return std::optional<CalendarEventRecord>{readCalendarEvent(statement.value())};
}

core::Result<Page<CalendarEventRecord>> CalendarEventRepository::listInRange(core::Instant from,
                                                                             core::Instant to,
                                                                             std::int64_t limit,
                                                                             std::int64_t offset) const
{
    const auto fromSeconds = toEpochSeconds(from);
    const auto toSeconds = toEpochSeconds(to);

    auto count = connection_->prepare(
        "SELECT COUNT(*) FROM calendar_events WHERE deleted_at IS NULL AND starts_at < ? AND ends_at > ?");
    if (!count) {
        return count.error();
    }
    {
        Binder binder(count.value());
        binder(toSeconds)(fromSeconds);
        if (!binder.ok()) {
            return binder.error();
        }
    }
    auto countRow = count.value().step();
    if (!countRow) {
        return countRow.error();
    }

    auto statement = connection_->prepare(std::string("SELECT ") + kCalendarEventColumns
                                          + " FROM calendar_events WHERE deleted_at IS NULL "
                                            "AND starts_at < ? AND ends_at > ? "
                                            "ORDER BY starts_at, id LIMIT ? OFFSET ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toSeconds)(fromSeconds)(limit)(offset);
    if (!binder.ok()) {
        return binder.error();
    }

    Page<CalendarEventRecord> page;
    page.total = count.value().columnInt64(0);
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        page.items.push_back(readCalendarEvent(statement.value()));
    }
    return page;
}

core::Status CalendarEventRepository::update(CalendarEventRecord record)
{
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE calendar_events SET calendar_id = ?, title = ?, description = ?, starts_at = ?, "
        "ends_at = ?, all_day = ?, location = ?, status = ?, updated_at = ?, revision = revision + 1, "
        "external_uid = ?, external_recurrence_id = ?, external_sequence = ?, external_last_modified = ?, "
        "external_dtstamp = ?, external_source = ? "
        "WHERE id = ? AND revision = ? AND deleted_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.calendarId)(record.title)(record.description)(toEpochSeconds(record.startsAt))
        (toEpochSeconds(record.endsAt))(record.allDay)(record.location)(record.status)
        (toEpochSeconds(record.updatedAt))(record.externalUid)(record.externalRecurrenceId)
        (record.externalSequence)(record.externalLastModified)(record.externalDtstamp)
        (record.externalSource)(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such calendar event", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status CalendarEventRepository::remove(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE calendar_events SET deleted_at = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND deleted_at IS NULL");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such calendar event", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// Default calendar helper
// ---------------------------------------------------------------------------
core::Result<std::string> defaultCalendarId(Connection& connection, bool createIfMissing)
{
    auto select = [&connection]() -> core::Result<std::optional<std::string>> {
        auto statement = connection.prepare(
            "SELECT id FROM calendars WHERE is_default = 1 AND archived_at IS NULL LIMIT 1");
        if (!statement) {
            return statement.error();
        }
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            return std::optional<std::string>{};
        }
        return std::optional<std::string>{statement.value().columnText(0)};
    };

    auto existing = select();
    if (!existing) {
        return existing.error();
    }
    if (existing.value()) {
        return existing.value().value();
    }
    if (!createIfMissing) {
        return core::makeError(core::ErrorCode::NotFound, "no default calendar", "calendars");
    }

    const std::string id = core::generateUuidV4();
    {
        auto statement = connection.prepare(
            "INSERT OR IGNORE INTO calendars(id, name, time_zone, is_default) VALUES(?, 'Default', 'UTC', 1)");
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
    }
    auto created = select();
    if (!created) {
        return created.error();
    }
    if (!created.value()) {
        return core::makeError(core::ErrorCode::Database, "failed to create the default calendar", "calendars");
    }
    return created.value().value();
}

// ---------------------------------------------------------------------------
// Extended repositories
// ---------------------------------------------------------------------------

namespace {

constexpr const char* kResponsibilityMetricColumns =
    "id, responsibility_id, metric_key, metric_value, metric_text, unit, availability, "
    "provenance_source, provenance_author, observed_at, model_version, overridden, "
    "created_at, updated_at, revision";

ResponsibilityMetricRecord readResponsibilityMetric(const Statement& statement)
{
    ResponsibilityMetricRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.metricKey = statement.columnText(2);
    record.numericValue = optionalDouble(statement, 3);
    record.textValue = statement.columnTextOptional(4);
    record.unit = statement.columnText(5);
    record.availability = statement.columnText(6);
    record.provenanceSource = statement.columnText(7);
    record.provenanceAuthor = statement.columnText(8);
    record.observedAt = optionalInstant(statement.columnInt64Optional(9));
    record.modelVersion = statement.columnText(10);
    record.overridden = statement.columnInt64(11) != 0;
    record.createdAt = fromEpochSeconds(statement.columnInt64(12));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(13));
    record.revision = statement.columnInt64(14);
    return record;
}

constexpr const char* kAssessmentColumns =
    "id, course_id, title, kind, classification, category, available_at, due_at, max_points, "
    "weight, status, preparedness, expected_percentage, target_percentage, ceiling_percentage, "
    "preparation_minutes, recovery_policy_id, extra_credit, recorded_score, created_at, "
    "updated_at, archived_at, revision";

AssessmentRecord readAssessment(const Statement& statement)
{
    AssessmentRecord record;
    record.id = statement.columnText(0);
    record.courseId = statement.columnText(1);
    record.title = statement.columnText(2);
    record.kind = statement.columnText(3);
    record.classification = statement.columnText(4);
    record.category = statement.columnText(5);
    record.availableAt = optionalInstant(statement.columnInt64Optional(6));
    record.dueAt = optionalInstant(statement.columnInt64Optional(7));
    record.maxPoints = optionalDouble(statement, 8);
    record.weight = statement.columnDouble(9);
    record.status = statement.columnText(10);
    record.preparedness = optionalDouble(statement, 11);
    record.expectedPercentage = optionalDouble(statement, 12);
    record.targetPercentage = optionalDouble(statement, 13);
    record.ceilingPercentage = optionalDouble(statement, 14);
    record.preparationMinutes = statement.columnInt64(15);
    record.recoveryPolicyId = statement.columnTextOptional(16);
    record.extraCredit = statement.columnInt64(17) != 0;
    record.recordedScore = optionalDouble(statement, 18);
    record.createdAt = fromEpochSeconds(statement.columnInt64(19));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(20));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(21));
    record.revision = statement.columnInt64(22);
    return record;
}

constexpr const char* kGradeRecordColumns =
    "id, course_id, assessment_id, attempt_id, points_earned, points_possible, percentage, "
    "letter_grade, exempt, extra_credit, recorded_at, created_at";

GradeRecordRecord readGradeRecord(const Statement& statement)
{
    GradeRecordRecord record;
    record.id = statement.columnText(0);
    record.courseId = statement.columnText(1);
    record.assessmentId = statement.columnTextOptional(2);
    record.attemptId = statement.columnTextOptional(3);
    record.pointsEarned = statement.columnDouble(4);
    record.pointsPossible = statement.columnDouble(5);
    record.percentage = optionalDouble(statement, 6);
    record.letterGrade = statement.columnText(7);
    record.exempt = statement.columnInt64(8) != 0;
    record.extraCredit = statement.columnInt64(9) != 0;
    record.recordedAt = fromEpochSeconds(statement.columnInt64(10));
    record.createdAt = fromEpochSeconds(statement.columnInt64(11));
    return record;
}

constexpr const char* kScenarioColumns =
    "id, name, description, base_plan_id, baseline_revision, status, created_at, updated_at, revision";

ScenarioRecord readScenario(const Statement& statement)
{
    ScenarioRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.description = statement.columnText(2);
    record.basePlanId = statement.columnTextOptional(3);
    record.baselineRevision = statement.columnInt64(4);
    record.status = statement.columnText(5);
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(7));
    record.revision = statement.columnInt64(8);
    return record;
}

constexpr const char* kScenarioChangeColumns =
    "id, scenario_id, entity_kind, entity_id, change_kind, field_name, old_value, new_value, "
    "value_kind, payload, created_at";

ScenarioChangeRecord readScenarioChange(const Statement& statement)
{
    ScenarioChangeRecord record;
    record.id = statement.columnText(0);
    record.scenarioId = statement.columnText(1);
    record.entityKind = statement.columnText(2);
    record.entityId = statement.columnText(3);
    record.changeKind = statement.columnText(4);
    record.fieldName = statement.columnText(5);
    record.oldValue = statement.columnTextOptional(6);
    record.newValue = statement.columnTextOptional(7);
    record.valueKind = statement.columnText(8);
    record.payload = statement.columnText(9);
    record.createdAt = fromEpochSeconds(statement.columnInt64(10));
    return record;
}

constexpr const char* kParticipantColumns =
    "id, name, email, time_zone, email_visibility, contact_visibility, capacity_minutes, "
    "created_at, updated_at, archived_at, revision";

ParticipantRecord readParticipant(const Statement& statement)
{
    ParticipantRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.email = statement.columnText(2);
    record.timeZone = statement.columnText(3);
    record.emailVisibility = statement.columnText(4);
    record.contactVisibility = statement.columnText(5);
    record.capacityMinutes = statement.columnInt64(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(9));
    record.revision = statement.columnInt64(10);
    return record;
}

constexpr const char* kParticipantAvailabilityColumns =
    "id, participant_id, starts_at, ends_at, status, source, confirmed_at, shareable, privacy, "
    "recurrence_descriptor, created_at, revision";

ParticipantAvailabilityRecord readParticipantAvailability(const Statement& statement)
{
    ParticipantAvailabilityRecord record;
    record.id = statement.columnText(0);
    record.participantId = statement.columnText(1);
    record.startsAt = fromEpochSeconds(statement.columnInt64(2));
    record.endsAt = fromEpochSeconds(statement.columnInt64(3));
    record.status = statement.columnText(4);
    record.source = statement.columnText(5);
    record.confirmedAt = optionalInstant(statement.columnInt64Optional(6));
    record.shareable = statement.columnInt64(7) != 0;
    record.privacy = statement.columnText(8);
    record.recurrenceDescriptor = statement.columnText(9);
    record.createdAt = fromEpochSeconds(statement.columnInt64(10));
    record.revision = statement.columnInt64(11);
    return record;
}

constexpr const char* kPlannedSessionColumns =
    "id, responsibility_id, starts_at, ends_at, planned_minutes, status, created_at, updated_at, revision";

PlannedSessionRecord readPlannedSession(const Statement& statement)
{
    PlannedSessionRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.startsAt = fromEpochSeconds(statement.columnInt64(2));
    record.endsAt = fromEpochSeconds(statement.columnInt64(3));
    record.plannedMinutes = statement.columnInt64(4);
    record.status = statement.columnText(5);
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(7));
    record.revision = statement.columnInt64(8);
    return record;
}

constexpr const char* kActualSessionColumns =
    "id, responsibility_id, planned_session_id, started_at, ended_at, minutes, notes, "
    "progress_fraction, interrupted, outcome, created_at, updated_at, revision";

ActualSessionRecord readActualSession(const Statement& statement)
{
    ActualSessionRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.plannedSessionId = statement.columnTextOptional(2);
    record.startedAt = fromEpochSeconds(statement.columnInt64(3));
    record.endedAt = optionalInstant(statement.columnInt64Optional(4));
    record.minutes = statement.columnInt64(5);
    record.notes = statement.columnText(6);
    record.progressFraction = statement.columnDouble(7);
    record.interrupted = statement.columnInt64(8) != 0;
    record.outcome = statement.columnText(9);
    record.createdAt = fromEpochSeconds(statement.columnInt64(10));
    record.updatedAt = optionalInstant(statement.columnInt64Optional(11));
    record.revision = statement.columnInt64(12);
    return record;
}

constexpr const char* kDecisionRunColumns =
    "id, question, objective, model_version, status, solver_status, assumptions_json, "
    "created_at, updated_at, completed_at, revision";

DecisionRunRecord readDecisionRun(const Statement& statement)
{
    DecisionRunRecord record;
    record.id = statement.columnText(0);
    record.question = statement.columnText(1);
    record.objective = statement.columnText(2);
    record.modelVersion = statement.columnText(3);
    record.status = statement.columnText(4);
    record.solverStatus = statement.columnText(5);
    record.assumptionsJson = statement.columnText(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    record.completedAt = optionalInstant(statement.columnInt64Optional(9));
    record.revision = statement.columnInt64(10);
    return record;
}

constexpr const char* kDecisionResultColumns =
    "id, run_id, option_id, score, score_rank, rationale, created_at";

DecisionResultRecord readDecisionResult(const Statement& statement)
{
    DecisionResultRecord record;
    record.id = statement.columnText(0);
    record.runId = statement.columnText(1);
    record.optionId = statement.columnText(2);
    record.score = optionalDouble(statement, 3);
    record.scoreRank = statement.columnInt64Optional(4);
    record.rationale = statement.columnText(5);
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

constexpr const char* kDurationObservationColumns =
    "id, responsibility_id, context_key, observed_minutes, observed_at, created_at";

DurationObservationRecord readDurationObservation(const Statement& statement)
{
    DurationObservationRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnTextOptional(1);
    record.contextKey = statement.columnText(2);
    record.observedMinutes = statement.columnDouble(3);
    record.observedAt = fromEpochSeconds(statement.columnInt64(4));
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

constexpr const char* kCalibrationProposalColumns =
    "id, calibration_model_id, proposed_at, status, payload, rationale, supporting_observation_ids, "
    "created_at, updated_at, revision";

CalibrationProposalRecord readCalibrationProposal(const Statement& statement)
{
    CalibrationProposalRecord record;
    record.id = statement.columnText(0);
    record.calibrationModelId = statement.columnText(1);
    record.proposedAt = optionalInstant(statement.columnInt64Optional(2));
    record.status = statement.columnText(3);
    record.payload = statement.columnText(4);
    record.rationale = statement.columnText(5);
    record.supportingObservationIds = statement.columnText(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = optionalInstant(statement.columnInt64Optional(8));
    record.revision = statement.columnInt64(9);
    return record;
}

} // namespace

// ---------------------------------------------------------------------------
// ResponsibilityMetricRepository
// ---------------------------------------------------------------------------
core::Result<ResponsibilityMetricRecord> ResponsibilityMetricRepository::upsert(ResponsibilityMetricRecord record)
{
    if (record.responsibilityId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "responsibility id must not be empty",
                               "responsibility_metrics");
    }
    if (record.metricKey.empty()) {
        return core::makeError(core::ErrorCode::Validation, "metric key must not be empty",
                               "responsibility_metrics");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "responsibility_metrics"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO responsibility_metrics(id, responsibility_id, metric_key, metric_value, metric_text, "
        "unit, availability, provenance_source, provenance_author, observed_at, model_version, overridden, "
        "created_at, updated_at, revision) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1) "
        "ON CONFLICT(responsibility_id, metric_key) DO UPDATE SET metric_value = excluded.metric_value, "
        "metric_text = excluded.metric_text, unit = excluded.unit, availability = excluded.availability, "
        "provenance_source = excluded.provenance_source, provenance_author = excluded.provenance_author, "
        "observed_at = excluded.observed_at, model_version = excluded.model_version, "
        "overridden = excluded.overridden, updated_at = excluded.updated_at, "
        "revision = responsibility_metrics.revision + 1 "
        "RETURNING id, created_at, updated_at, revision");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.metricKey)(record.numericValue)(record.textValue)
        (record.unit)(record.availability)(record.provenanceSource)(record.provenanceAuthor)
        (record.observedAt)(record.modelVersion)(record.overridden)(toEpochSeconds(record.createdAt))
        (toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "metric upsert returned no row",
                               "responsibility_metrics");
    }
    record.id = statement.value().columnText(0);
    record.createdAt = fromEpochSeconds(statement.value().columnInt64(1));
    record.updatedAt = fromEpochSeconds(statement.value().columnInt64(2));
    record.revision = statement.value().columnInt64(3);
    return record;
}

core::Result<std::vector<ResponsibilityMetricRecord>>
ResponsibilityMetricRepository::listForResponsibility(const std::string& responsibilityId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResponsibilityMetricColumns
                                          + " FROM responsibility_metrics WHERE responsibility_id = ? "
                                            "ORDER BY metric_key, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, responsibilityId); !bound) {
        return bound.error();
    }
    std::vector<ResponsibilityMetricRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityMetric(statement.value()));
    }
    return records;
}

core::Status ResponsibilityMetricRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibility_metrics WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such metric", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// AssessmentRepository
// ---------------------------------------------------------------------------
core::Result<AssessmentRecord> AssessmentRepository::insert(AssessmentRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "assessments"); !valid) {
        return valid.error();
    }
    if (record.courseId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "course id must not be empty", "assessments");
    }
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "assessment title must not be empty", "assessments");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO assessments(id, course_id, title, kind, classification, category, available_at, due_at, "
        "max_points, weight, status, preparedness, expected_percentage, target_percentage, ceiling_percentage, "
        "preparation_minutes, recovery_policy_id, extra_credit, recorded_score, created_at, updated_at, "
        "archived_at, revision) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.courseId)(record.title)(record.kind)(record.classification)(record.category)
        (record.availableAt)(record.dueAt)(record.maxPoints)(record.weight)(record.status)(record.preparedness)
        (record.expectedPercentage)(record.targetPercentage)(record.ceilingPercentage)
        (record.preparationMinutes)(record.recoveryPolicyId)(record.extraCredit)(record.recordedScore)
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

core::Result<std::optional<AssessmentRecord>> AssessmentRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kAssessmentColumns + " FROM assessments WHERE id = ?");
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
        return std::optional<AssessmentRecord>{};
    }
    return std::optional<AssessmentRecord>{readAssessment(statement.value())};
}

core::Result<std::vector<AssessmentRecord>> AssessmentRepository::listByCourse(const std::string& courseId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAssessmentColumns
                                          + " FROM assessments WHERE course_id = ? ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, courseId); !bound) {
        return bound.error();
    }
    std::vector<AssessmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAssessment(statement.value()));
    }
    return records;
}

core::Status AssessmentRepository::update(AssessmentRecord record)
{
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "assessment title must not be empty", "assessments");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE assessments SET course_id = ?, title = ?, kind = ?, classification = ?, category = ?, "
        "available_at = ?, due_at = ?, max_points = ?, weight = ?, status = ?, preparedness = ?, "
        "expected_percentage = ?, target_percentage = ?, ceiling_percentage = ?, preparation_minutes = ?, "
        "recovery_policy_id = ?, extra_credit = ?, recorded_score = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.courseId)(record.title)(record.kind)(record.classification)(record.category)
        (record.availableAt)(record.dueAt)(record.maxPoints)(record.weight)(record.status)
        (record.preparedness)(record.expectedPercentage)(record.targetPercentage)
        (record.ceilingPercentage)(record.preparationMinutes)(record.recoveryPolicyId)
        (record.extraCredit)(record.recordedScore)(toEpochSeconds(record.updatedAt))(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such assessment", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status AssessmentRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE assessments SET status = 'archived', archived_at = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND archived_at IS NULL");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such assessment", id);
    }
    return core::Status{};
}

core::Status AssessmentRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM assessments WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such assessment", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// GradeRecordRepository
// ---------------------------------------------------------------------------
core::Result<GradeRecordRecord> GradeRecordRepository::insert(GradeRecordRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "grade_records"); !valid) {
        return valid.error();
    }
    if (record.courseId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "course id must not be empty", "grade_records");
    }
    record.recordedAt = ensureTimestamp(record.recordedAt);
    record.createdAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO grade_records(id, course_id, assessment_id, attempt_id, points_earned, points_possible, "
        "percentage, letter_grade, exempt, extra_credit, recorded_at, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.courseId)(record.assessmentId)(record.attemptId)(record.pointsEarned)
        (record.pointsPossible)(record.percentage)(record.letterGrade)(record.exempt)(record.extraCredit)
        (toEpochSeconds(record.recordedAt))(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<GradeRecordRecord>> GradeRecordRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kGradeRecordColumns + " FROM grade_records WHERE id = ?");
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
        return std::optional<GradeRecordRecord>{};
    }
    return std::optional<GradeRecordRecord>{readGradeRecord(statement.value())};
}

core::Result<std::vector<GradeRecordRecord>>
GradeRecordRepository::listRecordedByCourse(const std::string& courseId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kGradeRecordColumns
                                          + " FROM grade_records WHERE course_id = ? "
                                            "ORDER BY recorded_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, courseId); !bound) {
        return bound.error();
    }
    std::vector<GradeRecordRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readGradeRecord(statement.value()));
    }
    return records;
}

core::Result<std::vector<GradeRecordRecord>> GradeRecordRepository::listAll(std::int64_t limit,
                                                                            std::int64_t offset) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kGradeRecordColumns
                                          + " FROM grade_records ORDER BY recorded_at, id LIMIT ? OFFSET ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, limit); !bound) {
        return bound.error();
    }
    if (core::Status bound = statement.value().bind(2, offset); !bound) {
        return bound.error();
    }
    std::vector<GradeRecordRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readGradeRecord(statement.value()));
    }
    return records;
}

core::Status GradeRecordRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM grade_records WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such grade record", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// ScenarioRepository
// ---------------------------------------------------------------------------
core::Result<ScenarioRecord> ScenarioRepository::insert(ScenarioRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "scenarios"); !valid) {
        return valid.error();
    }
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "scenario name must not be empty", "scenarios");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO scenarios(id, name, description, base_plan_id, baseline_revision, status, created_at, "
        "updated_at, revision) VALUES(?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.description)(record.basePlanId)(record.baselineRevision)
        (record.status)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ScenarioRecord>> ScenarioRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kScenarioColumns + " FROM scenarios WHERE id = ?");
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
        return std::optional<ScenarioRecord>{};
    }
    return std::optional<ScenarioRecord>{readScenario(statement.value())};
}

core::Result<std::vector<ScenarioRecord>> ScenarioRepository::list() const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kScenarioColumns + " FROM scenarios ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ScenarioRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readScenario(statement.value()));
    }
    return records;
}

core::Status ScenarioRepository::update(ScenarioRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "scenario name must not be empty", "scenarios");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE scenarios SET name = ?, description = ?, base_plan_id = ?, baseline_revision = ?, status = ?, "
        "updated_at = ?, revision = revision + 1 WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.description)(record.basePlanId)(record.baselineRevision)(record.status)
        (toEpochSeconds(record.updatedAt))(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such scenario", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status ScenarioRepository::rename(const std::string& id, const std::string& name,
                                        std::int64_t expectedRevision)
{
    if (name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "scenario name must not be empty", "scenarios");
    }
    auto statement = connection_->prepare(
        "UPDATE scenarios SET name = ?, updated_at = ?, revision = revision + 1 WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(name)(toEpochSeconds(now()))(id)(expectedRevision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such scenario", id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", id);
    }
    return core::Status{};
}

core::Result<ScenarioRecord> ScenarioRepository::duplicate(const std::string& id)
{
    auto source = get(id);
    if (!source) {
        return source.error();
    }
    if (!source.value()) {
        return core::makeError(core::ErrorCode::NotFound, "no such scenario", id);
    }
    ScenarioRecord copy = source.value().value();
    copy.id = core::generateUuidV4();
    copy.name = copy.name + " (copy)";
    copy.createdAt = now();
    copy.updatedAt = copy.createdAt;
    copy.revision = 1;
    return insert(copy);
}

core::Status ScenarioRepository::discard(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM scenarios WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such scenario", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// ScenarioChangeRepository
// ---------------------------------------------------------------------------
core::Result<ScenarioChangeRecord> ScenarioChangeRepository::insert(ScenarioChangeRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "scenario_changes"); !valid) {
        return valid.error();
    }
    if (record.scenarioId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "scenario id must not be empty",
                               "scenario_changes");
    }
    if (record.entityKind.empty() || record.entityId.empty()) {
        return core::makeError(core::ErrorCode::Validation, "change must identify an entity",
                               "scenario_changes");
    }
    record.createdAt = ensureTimestamp(record.createdAt);

    auto statement = connection_->prepare(
        "INSERT INTO scenario_changes(id, scenario_id, entity_kind, entity_id, change_kind, field_name, "
        "old_value, new_value, value_kind, payload, created_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.scenarioId)(record.entityKind)(record.entityId)(record.changeKind)
        (record.fieldName)(record.oldValue)(record.newValue)(record.valueKind)(record.payload)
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

core::Result<std::vector<ScenarioChangeRecord>>
ScenarioChangeRepository::listForScenario(const std::string& scenarioId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kScenarioChangeColumns
                                          + " FROM scenario_changes WHERE scenario_id = ? ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, scenarioId); !bound) {
        return bound.error();
    }
    std::vector<ScenarioChangeRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readScenarioChange(statement.value()));
    }
    return records;
}

core::Status ScenarioChangeRepository::replaceForScenario(const std::string& scenarioId,
                                                          std::vector<ScenarioChangeRecord> changes)
{
    {
        auto exists = connection_->prepare("SELECT COUNT(*) FROM scenarios WHERE id = ?");
        if (!exists) {
            return exists.error();
        }
        if (core::Status bound = exists.value().bind(1, scenarioId); !bound) {
            return bound;
        }
        auto row = exists.value().step();
        if (!row) {
            return row.error();
        }
        if (exists.value().columnInt64(0) == 0) {
            return core::makeError(core::ErrorCode::NotFound, "no such scenario", scenarioId);
        }
    }

    auto transaction = Transaction::begin(*connection_, TransactionMode::Immediate);
    if (!transaction) {
        return transaction.error();
    }

    {
        auto remove = connection_->prepare("DELETE FROM scenario_changes WHERE scenario_id = ?");
        if (!remove) {
            return remove.error();
        }
        if (core::Status bound = remove.value().bind(1, scenarioId); !bound) {
            return bound;
        }
        auto row = remove.value().step();
        if (!row) {
            return row.error();
        }
    }

    for (auto& change : changes) {
        change.scenarioId = scenarioId;
        if (change.id.empty()) {
            change.id = core::generateUuidV4();
        }
        if (core::Status valid = validateUuid(change.id, "scenario_changes"); !valid) {
            return valid;
        }
        if (change.createdAt.time_since_epoch().count() == 0) {
            change.createdAt = now();
        }

        auto statement = connection_->prepare(
            "INSERT INTO scenario_changes(id, scenario_id, entity_kind, entity_id, change_kind, field_name, "
            "old_value, new_value, value_kind, payload, created_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
        if (!statement) {
            return statement.error();
        }
        Binder binder(statement.value());
        binder(change.id)(change.scenarioId)(change.entityKind)(change.entityId)(change.changeKind)
            (change.fieldName)(change.oldValue)(change.newValue)(change.valueKind)(change.payload)
            (toEpochSeconds(change.createdAt));
        if (!binder.ok()) {
            return binder.error();
        }
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
    }

    return transaction.value().commit();
}

core::Status ScenarioChangeRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM scenario_changes WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such scenario change", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// ParticipantRepository
// ---------------------------------------------------------------------------
core::Result<ParticipantRecord> ParticipantRepository::insert(ParticipantRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "participants"); !valid) {
        return valid.error();
    }
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "participant name must not be empty", "participants");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO participants(id, name, email, time_zone, email_visibility, contact_visibility, "
        "capacity_minutes, created_at, updated_at, archived_at, revision) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.email)(record.timeZone)(record.emailVisibility)
        (record.contactVisibility)(record.capacityMinutes)(toEpochSeconds(record.createdAt))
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

core::Result<std::optional<ParticipantRecord>> ParticipantRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kParticipantColumns + " FROM participants WHERE id = ?");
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
        return std::optional<ParticipantRecord>{};
    }
    return std::optional<ParticipantRecord>{readParticipant(statement.value())};
}

core::Result<std::vector<ParticipantRecord>> ParticipantRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantColumns
                                          + " FROM participants ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ParticipantRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipant(statement.value()));
    }
    return records;
}

core::Status ParticipantRepository::update(ParticipantRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "participant name must not be empty", "participants");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE participants SET name = ?, email = ?, time_zone = ?, email_visibility = ?, "
        "contact_visibility = ?, capacity_minutes = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.email)(record.timeZone)(record.emailVisibility)(record.contactVisibility)
        (record.capacityMinutes)(toEpochSeconds(record.updatedAt))(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such participant", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status ParticipantRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE participants SET archived_at = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND archived_at IS NULL");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such participant", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// ParticipantAvailabilityRepository
// ---------------------------------------------------------------------------
core::Result<ParticipantAvailabilityRecord>
ParticipantAvailabilityRepository::insert(ParticipantAvailabilityRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "participant_availability"); !valid) {
        return valid.error();
    }
    if (record.participantId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "participant id must not be empty",
                               "participant_availability");
    }
    if (!(record.startsAt < record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "availability ends before it starts",
                               "participant_availability");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO participant_availability(id, participant_id, starts_at, ends_at, status, source, "
        "confirmed_at, shareable, privacy, recurrence_descriptor, created_at, revision) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.participantId)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))
        (record.status)(record.source)(record.confirmedAt)(record.shareable)(record.privacy)
        (record.recurrenceDescriptor)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ParticipantAvailabilityRecord>>
ParticipantAvailabilityRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantAvailabilityColumns
                                          + " FROM participant_availability WHERE id = ?");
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
        return std::optional<ParticipantAvailabilityRecord>{};
    }
    return std::optional<ParticipantAvailabilityRecord>{readParticipantAvailability(statement.value())};
}

core::Status ParticipantAvailabilityRepository::update(ParticipantAvailabilityRecord record)
{
    if (!(record.startsAt < record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "availability ends before it starts",
                               "participant_availability");
    }
    auto statement = connection_->prepare(
        "UPDATE participant_availability SET participant_id = ?, starts_at = ?, ends_at = ?, status = ?, "
        "source = ?, confirmed_at = ?, shareable = ?, privacy = ?, recurrence_descriptor = ?, "
        "revision = revision + 1 WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.participantId)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))
        (record.status)(record.source)(record.confirmedAt)(record.shareable)(record.privacy)
        (record.recurrenceDescriptor)(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such availability window", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status ParticipantAvailabilityRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM participant_availability WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such availability window", id);
    }
    return core::Status{};
}

core::Result<std::vector<ParticipantAvailabilityRecord>>
ParticipantAvailabilityRepository::listOverlapping(core::Instant from, core::Instant to) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantAvailabilityColumns
                                          + " FROM participant_availability WHERE starts_at < ? AND ends_at > ? "
                                            "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<ParticipantAvailabilityRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipantAvailability(statement.value()));
    }
    return records;
}

// ---------------------------------------------------------------------------
// PlannedSessionRepository
// ---------------------------------------------------------------------------
core::Result<PlannedSessionRecord> PlannedSessionRepository::insert(PlannedSessionRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "planned_sessions"); !valid) {
        return valid.error();
    }
    if (record.responsibilityId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "responsibility id must not be empty",
                               "planned_sessions");
    }
    if (!(record.startsAt < record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "session ends before it starts", "planned_sessions");
    }
    if (record.plannedMinutes < 0) {
        return core::makeError(core::ErrorCode::Validation, "planned minutes must not be negative",
                               "planned_sessions");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO planned_sessions(id, responsibility_id, starts_at, ends_at, planned_minutes, status, "
        "created_at, updated_at, revision) VALUES(?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))
        (record.plannedMinutes)(record.status)(toEpochSeconds(record.createdAt))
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

core::Result<std::optional<PlannedSessionRecord>> PlannedSessionRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kPlannedSessionColumns
                                          + " FROM planned_sessions WHERE id = ?");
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
        return std::optional<PlannedSessionRecord>{};
    }
    return std::optional<PlannedSessionRecord>{readPlannedSession(statement.value())};
}

core::Result<std::vector<PlannedSessionRecord>>
PlannedSessionRepository::listInRange(core::Instant from, core::Instant to) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kPlannedSessionColumns
                                          + " FROM planned_sessions WHERE starts_at < ? AND ends_at > ? "
                                            "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<PlannedSessionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readPlannedSession(statement.value()));
    }
    return records;
}

core::Status PlannedSessionRepository::update(PlannedSessionRecord record)
{
    if (!(record.startsAt < record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "session ends before it starts", "planned_sessions");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE planned_sessions SET responsibility_id = ?, starts_at = ?, ends_at = ?, planned_minutes = ?, "
        "status = ?, updated_at = ?, revision = revision + 1 WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.responsibilityId)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))
        (record.plannedMinutes)(record.status)(toEpochSeconds(record.updatedAt))(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such planned session", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status PlannedSessionRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM planned_sessions WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such planned session", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// ActualSessionRepository
// ---------------------------------------------------------------------------
core::Result<ActualSessionRecord> ActualSessionRepository::insert(ActualSessionRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "actual_sessions"); !valid) {
        return valid.error();
    }
    if (record.responsibilityId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "responsibility id must not be empty",
                               "actual_sessions");
    }
    if (record.endedAt && !(record.startedAt < *record.endedAt)) {
        return core::makeError(core::ErrorCode::Validation, "session ends before it starts", "actual_sessions");
    }
    if (record.minutes < 0) {
        return core::makeError(core::ErrorCode::Validation, "minutes must not be negative", "actual_sessions");
    }
    if (record.progressFraction < 0.0 || record.progressFraction > 1.0) {
        return core::makeError(core::ErrorCode::Validation, "progress must be between 0 and 1",
                               "actual_sessions");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO actual_sessions(id, responsibility_id, planned_session_id, started_at, ended_at, minutes, "
        "notes, progress_fraction, interrupted, outcome, created_at, updated_at, revision) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.plannedSessionId)(toEpochSeconds(record.startedAt))
        (record.endedAt)(record.minutes)(record.notes)(record.progressFraction)(record.interrupted)
        (record.outcome)(toEpochSeconds(record.createdAt))(record.updatedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ActualSessionRecord>> ActualSessionRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kActualSessionColumns
                                          + " FROM actual_sessions WHERE id = ?");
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
        return std::optional<ActualSessionRecord>{};
    }
    return std::optional<ActualSessionRecord>{readActualSession(statement.value())};
}

core::Result<std::vector<ActualSessionRecord>>
ActualSessionRepository::listInRange(core::Instant from, core::Instant to) const
{
    // Open sessions (no end yet) still overlap anything after they started.
    auto statement = connection_->prepare(std::string("SELECT ") + kActualSessionColumns
                                          + " FROM actual_sessions WHERE started_at < ? "
                                            "AND (ended_at IS NULL OR ended_at > ?) ORDER BY started_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<ActualSessionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readActualSession(statement.value()));
    }
    return records;
}

core::Result<EffortTotals> ActualSessionRepository::effortTotals(core::Instant from, core::Instant to) const
{
    auto statement = connection_->prepare(
        "SELECT COALESCE(SUM(minutes), 0), COUNT(*) FROM actual_sessions WHERE started_at < ? "
        "AND (ended_at IS NULL OR ended_at > ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    EffortTotals totals;
    totals.totalMinutes = statement.value().columnInt64(0);
    totals.sessionCount = statement.value().columnInt64(1);
    return totals;
}

core::Status ActualSessionRepository::update(ActualSessionRecord record)
{
    if (record.endedAt && !(record.startedAt < *record.endedAt)) {
        return core::makeError(core::ErrorCode::Validation, "session ends before it starts", "actual_sessions");
    }
    if (record.progressFraction < 0.0 || record.progressFraction > 1.0) {
        return core::makeError(core::ErrorCode::Validation, "progress must be between 0 and 1",
                               "actual_sessions");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE actual_sessions SET responsibility_id = ?, planned_session_id = ?, started_at = ?, "
        "ended_at = ?, minutes = ?, notes = ?, progress_fraction = ?, interrupted = ?, outcome = ?, "
        "updated_at = ?, revision = revision + 1 WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.responsibilityId)(record.plannedSessionId)(toEpochSeconds(record.startedAt))
        (record.endedAt)(record.minutes)(record.notes)(record.progressFraction)(record.interrupted)
        (record.outcome)(record.updatedAt)(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such actual session", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status ActualSessionRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM actual_sessions WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such actual session", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// DecisionRunRepository
// ---------------------------------------------------------------------------
core::Result<DecisionRunRecord> DecisionRunRepository::insert(DecisionRunRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "decision_runs"); !valid) {
        return valid.error();
    }
    if (record.question.empty()) {
        return core::makeError(core::ErrorCode::Validation, "decision question must not be empty",
                               "decision_runs");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO decision_runs(id, question, objective, model_version, status, solver_status, "
        "assumptions_json, created_at, updated_at, completed_at, revision) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.question)(record.objective)(record.modelVersion)(record.status)
        (record.solverStatus)(record.assumptionsJson)(toEpochSeconds(record.createdAt))
        (toEpochSeconds(record.updatedAt))(record.completedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<DecisionRunRecord>> DecisionRunRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kDecisionRunColumns + " FROM decision_runs WHERE id = ?");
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
        return std::optional<DecisionRunRecord>{};
    }
    return std::optional<DecisionRunRecord>{readDecisionRun(statement.value())};
}

core::Result<std::vector<DecisionRunRecord>> DecisionRunRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionRunColumns
                                          + " FROM decision_runs ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<DecisionRunRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDecisionRun(statement.value()));
    }
    return records;
}

core::Status DecisionRunRepository::update(DecisionRunRecord record)
{
    if (record.question.empty()) {
        return core::makeError(core::ErrorCode::Validation, "decision question must not be empty",
                               "decision_runs");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE decision_runs SET question = ?, objective = ?, model_version = ?, status = ?, "
        "solver_status = ?, assumptions_json = ?, completed_at = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.question)(record.objective)(record.modelVersion)(record.status)(record.solverStatus)
        (record.assumptionsJson)(record.completedAt)(toEpochSeconds(record.updatedAt))(record.id)
        (record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such decision run", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status DecisionRunRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM decision_runs WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such decision run", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// DecisionResultRepository
// ---------------------------------------------------------------------------
core::Result<DecisionResultRecord> DecisionResultRepository::insert(DecisionResultRecord record)
{
    if (record.runId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "decision run id must not be empty",
                               "decision_results");
    }
    if (record.optionId.empty()) {
        if (record.optionLabel.empty()) {
            return core::makeError(core::ErrorCode::Validation, "result needs an option id or label",
                                   "decision_results");
        }
        record.optionId = core::generateUuidV4();
        auto option = connection_->prepare(
            "INSERT INTO decision_options(id, run_id, label) VALUES(?, ?, ?)");
        if (!option) {
            return option.error();
        }
        Binder optionBinder(option.value());
        optionBinder(record.optionId)(record.runId)(record.optionLabel);
        if (!optionBinder.ok()) {
            return optionBinder.error();
        }
        auto optionRow = option.value().step();
        if (!optionRow) {
            return optionRow.error();
        }
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "decision_results"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);

    auto statement = connection_->prepare(
        "INSERT INTO decision_results(id, run_id, option_id, score, score_rank, rationale, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.runId)(record.optionId)(record.score)(record.scoreRank)(record.rationale)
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

core::Result<std::optional<DecisionResultRecord>> DecisionResultRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionResultColumns
                                          + " FROM decision_results WHERE id = ?");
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
        return std::optional<DecisionResultRecord>{};
    }
    return std::optional<DecisionResultRecord>{readDecisionResult(statement.value())};
}

core::Result<std::vector<DecisionResultRecord>>
DecisionResultRepository::listByRun(const std::string& runId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionResultColumns
                                          + " FROM decision_results WHERE run_id = ? "
                                            "ORDER BY score_rank IS NULL, score_rank, score DESC, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, runId); !bound) {
        return bound.error();
    }
    std::vector<DecisionResultRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDecisionResult(statement.value()));
    }
    return records;
}

// ---------------------------------------------------------------------------
// DurationObservationRepository
// ---------------------------------------------------------------------------
core::Result<DurationObservationRecord> DurationObservationRepository::insert(DurationObservationRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "duration_observations"); !valid) {
        return valid.error();
    }
    if (record.observedMinutes < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "observed minutes must not be negative",
                               "duration_observations");
    }
    record.observedAt = ensureTimestamp(record.observedAt);
    record.createdAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO duration_observations(id, responsibility_id, context_key, observed_minutes, observed_at, "
        "created_at) VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.contextKey)(record.observedMinutes)
        (toEpochSeconds(record.observedAt))(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<DurationObservationRecord>>
DurationObservationRepository::listForResponsibility(const std::optional<std::string>& responsibilityId) const
{
    const bool filtered = responsibilityId.has_value();
    auto statement = connection_->prepare(std::string("SELECT ") + kDurationObservationColumns
                                          + " FROM duration_observations"
                                          + (filtered ? " WHERE responsibility_id = ?" : "")
                                          + " ORDER BY observed_at, id");
    if (!statement) {
        return statement.error();
    }
    if (filtered) {
        if (core::Status bound = statement.value().bind(1, *responsibilityId); !bound) {
            return bound.error();
        }
    }
    std::vector<DurationObservationRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDurationObservation(statement.value()));
    }
    return records;
}

core::Status DurationObservationRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM duration_observations WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such duration observation", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// CalibrationProposalRepository
// ---------------------------------------------------------------------------
core::Result<CalibrationProposalRecord> CalibrationProposalRepository::insert(CalibrationProposalRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "calibration_proposals"); !valid) {
        return valid.error();
    }
    if (record.calibrationModelId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "calibration model id must not be empty",
                               "calibration_proposals");
    }
    if (!record.proposedAt) {
        record.proposedAt = now();
    }
    record.createdAt = now();
    record.updatedAt = record.createdAt;
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO calibration_proposals(id, calibration_model_id, proposed_at, status, payload, rationale, "
        "supporting_observation_ids, created_at, updated_at, revision) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.calibrationModelId)(record.proposedAt)(record.status)(record.payload)
        (record.rationale)(record.supportingObservationIds)(toEpochSeconds(record.createdAt))
        (record.updatedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<CalibrationProposalRecord>>
CalibrationProposalRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalibrationProposalColumns
                                          + " FROM calibration_proposals WHERE id = ?");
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
        return std::optional<CalibrationProposalRecord>{};
    }
    return std::optional<CalibrationProposalRecord>{readCalibrationProposal(statement.value())};
}

core::Result<std::vector<CalibrationProposalRecord>>
CalibrationProposalRepository::listByModel(const std::string& calibrationModelId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalibrationProposalColumns
                                          + " FROM calibration_proposals WHERE calibration_model_id = ? "
                                            "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, calibrationModelId); !bound) {
        return bound.error();
    }
    std::vector<CalibrationProposalRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readCalibrationProposal(statement.value()));
    }
    return records;
}

core::Status CalibrationProposalRepository::update(CalibrationProposalRecord record)
{
    if (record.status.empty()) {
        return core::makeError(core::ErrorCode::Validation, "proposal state must not be empty",
                               "calibration_proposals");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE calibration_proposals SET proposed_at = ?, status = ?, payload = ?, rationale = ?, "
        "supporting_observation_ids = ?, updated_at = ?, revision = revision + 1 WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.proposedAt)(record.status)(record.payload)(record.rationale)
        (record.supportingObservationIds)(toEpochSeconds(*record.updatedAt))(record.id)(record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such calibration proposal", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status CalibrationProposalRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM calibration_proposals WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such calibration proposal", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// BenefitModelRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kBenefitModelColumns =
    "id, model_key, name, description, formula, created_at, updated_at";

BenefitModelRecord readBenefitModel(const Statement& statement)
{
    BenefitModelRecord record;
    record.id = statement.columnText(0);
    record.modelKey = statement.columnText(1);
    record.name = statement.columnText(2);
    record.description = statement.columnText(3);
    record.formula = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

} // namespace

core::Result<BenefitModelRecord> BenefitModelRepository::insert(BenefitModelRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "benefit_models"); !valid) {
        return valid.error();
    }
    if (record.modelKey.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a benefit model needs a key", "benefit_models");
    }
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a benefit model needs a name", "benefit_models");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO benefit_models(id, model_key, name, description, formula, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.modelKey)(record.name)(record.description)(record.formula)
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

core::Result<std::optional<BenefitModelRecord>> BenefitModelRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kBenefitModelColumns + " FROM benefit_models WHERE id = ?");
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
        return std::optional<BenefitModelRecord>{};
    }
    return std::optional<BenefitModelRecord>{readBenefitModel(statement.value())};
}

core::Result<std::optional<BenefitModelRecord>> BenefitModelRepository::findByKey(const std::string& modelKey) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kBenefitModelColumns
                                          + " FROM benefit_models WHERE model_key = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, modelKey); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<BenefitModelRecord>{};
    }
    return std::optional<BenefitModelRecord>{readBenefitModel(statement.value())};
}

core::Result<std::vector<BenefitModelRecord>> BenefitModelRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kBenefitModelColumns
                                          + " FROM benefit_models ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<BenefitModelRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readBenefitModel(statement.value()));
    }
    return records;
}

core::Status BenefitModelRepository::update(BenefitModelRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a benefit model needs a name", "benefit_models");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE benefit_models SET model_key = ?, name = ?, description = ?, formula = ?, updated_at = ? "
        "WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.modelKey)(record.name)(record.description)(record.formula)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such benefit model", record.id);
    }
    return core::Status{};
}

core::Status BenefitModelRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM benefit_models WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such benefit model", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// FollowUpRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kFollowUpColumns =
    "id, responsibility_id, origin_reminder_id, title, notes, due_at, state, recurrence, "
    "recurrence_interval, reminder_minutes, acknowledged_at, dismissed_at, completed_at, "
    "rescheduled_from, created_at, updated_at, revision";

FollowUpRecord readFollowUp(const Statement& statement)
{
    FollowUpRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.originReminderId = statement.columnTextOptional(2);
    record.title = statement.columnText(3);
    record.notes = statement.columnText(4);
    record.dueAt = fromEpochSeconds(statement.columnInt64(5));
    record.state = statement.columnText(6);
    record.recurrence = statement.columnText(7);
    record.recurrenceInterval = statement.columnInt64(8);
    record.reminderMinutes = statement.columnInt64(9);
    record.acknowledgedAt = optionalInstant(
        statement.columnIsNull(10) ? std::optional<std::int64_t>{} : std::optional<std::int64_t>{statement.columnInt64(10)});
    record.dismissedAt = optionalInstant(
        statement.columnIsNull(11) ? std::optional<std::int64_t>{} : std::optional<std::int64_t>{statement.columnInt64(11)});
    record.completedAt = optionalInstant(
        statement.columnIsNull(12) ? std::optional<std::int64_t>{} : std::optional<std::int64_t>{statement.columnInt64(12)});
    record.rescheduledFrom = optionalInstant(
        statement.columnIsNull(13) ? std::optional<std::int64_t>{} : std::optional<std::int64_t>{statement.columnInt64(13)});
    record.createdAt = fromEpochSeconds(statement.columnInt64(14));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(15));
    record.revision = statement.columnInt64(16);
    return record;
}

} // namespace

core::Result<FollowUpRecord> FollowUpRepository::insert(FollowUpRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "follow_ups"); !valid) {
        return valid.error();
    }
    if (record.responsibilityId.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a follow-up needs a responsibility", "follow_ups");
    }
    if (record.recurrenceInterval <= 0) {
        return core::makeError(core::ErrorCode::Validation, "recurrence interval must be positive",
                               "follow_ups");
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO follow_ups(id, responsibility_id, origin_reminder_id, title, notes, due_at, state, "
        "recurrence, recurrence_interval, reminder_minutes, acknowledged_at, dismissed_at, completed_at, "
        "rescheduled_from, created_at, updated_at, revision) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.originReminderId)(record.title)(record.notes)
        (toEpochSeconds(record.dueAt))(record.state)(record.recurrence)(record.recurrenceInterval)
        (record.reminderMinutes)(optionalSeconds(record.acknowledgedAt))(optionalSeconds(record.dismissedAt))
        (optionalSeconds(record.completedAt))(optionalSeconds(record.rescheduledFrom))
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

core::Result<std::optional<FollowUpRecord>> FollowUpRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kFollowUpColumns + " FROM follow_ups WHERE id = ?");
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
        return std::optional<FollowUpRecord>{};
    }
    return std::optional<FollowUpRecord>{readFollowUp(statement.value())};
}

core::Result<std::vector<FollowUpRecord>> FollowUpRepository::listInRange(core::Instant from,
                                                                         core::Instant to) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kFollowUpColumns
                                          + " FROM follow_ups WHERE due_at >= ? AND due_at < ? "
                                            "ORDER BY due_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, toEpochSeconds(from)); !bound) {
        return bound.error();
    }
    if (core::Status bound = statement.value().bind(2, toEpochSeconds(to)); !bound) {
        return bound.error();
    }
    std::vector<FollowUpRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readFollowUp(statement.value()));
    }
    return records;
}

core::Result<std::vector<FollowUpRecord>> FollowUpRepository::listOpen() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kFollowUpColumns
                                          + " FROM follow_ups WHERE state IN ('pending', 'acknowledged') "
                                            "ORDER BY due_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<FollowUpRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readFollowUp(statement.value()));
    }
    return records;
}

core::Status FollowUpRepository::update(FollowUpRecord record)
{
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE follow_ups SET title = ?, notes = ?, due_at = ?, state = ?, recurrence = ?, "
        "recurrence_interval = ?, reminder_minutes = ?, acknowledged_at = ?, dismissed_at = ?, "
        "completed_at = ?, rescheduled_from = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND revision = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.title)(record.notes)(toEpochSeconds(record.dueAt))(record.state)(record.recurrence)
        (record.recurrenceInterval)(record.reminderMinutes)(optionalSeconds(record.acknowledgedAt))
        (optionalSeconds(record.dismissedAt))(optionalSeconds(record.completedAt))
        (optionalSeconds(record.rescheduledFrom))(toEpochSeconds(record.updatedAt))(record.id)
        (record.revision);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such follow-up", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status FollowUpRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM follow_ups WHERE id = ?");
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
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such follow-up", id);
    }
    return core::Status{};
}

} // namespace equilorien::persistence
