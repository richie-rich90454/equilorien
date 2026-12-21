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

// ---------------------------------------------------------------------------
// Coordination profiles
// ---------------------------------------------------------------------------

namespace {

constexpr const char* kParticipantSkillColumns = "id, participant_id, skill, level, created_at";
constexpr const char* kParticipantRoleColumns = "id, name, description";
constexpr const char* kCommitmentColumns =
    "id, participant_id, description, weekday, start_minute, end_minute, until_date, negotiable, "
    "approved_to_move, created_at";
constexpr const char* kParticipantPreferenceColumns =
    "participant_id, max_weekly_sessions, preferred_subject, interests, updated_at";
constexpr const char* kStudentRequestColumns =
    "id, student_id, subject, preferred_minutes, minimum_minutes, status, notes, created_at, updated_at";
constexpr const char* kTutoringAssignmentColumns =
    "id, tutor_id, student_id, request_id, subject, starts_at, ends_at, minutes, score, state, "
    "rationale, created_at, updated_at";
constexpr const char* kResourceColumns =
    "id, name, kind, capacity, location, features, setup_minutes, created_at, updated_at, archived_at";
constexpr const char* kResourceAvailabilityColumns = "id, resource_id, starts_at, ends_at, created_at";
constexpr const char* kResourceBookingColumns = "id, resource_id, starts_at, ends_at, purpose, created_at";
constexpr const char* kFairnessObservationColumns =
    "id, group_id, participant_id, metric_key, metric_value, observed_at, created_at";

ParticipantSkillRecord readParticipantSkill(const Statement& statement)
{
    ParticipantSkillRecord record;
    record.id = statement.columnText(0);
    record.participantId = statement.columnText(1);
    record.skill = statement.columnText(2);
    record.level = static_cast<int>(statement.columnInt64(3));
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

ParticipantRoleRecord readParticipantRole(const Statement& statement)
{
    ParticipantRoleRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.description = statement.columnText(2);
    return record;
}

ParticipantCommitmentRecord readCommitment(const Statement& statement)
{
    ParticipantCommitmentRecord record;
    record.id = statement.columnText(0);
    record.participantId = statement.columnText(1);
    record.description = statement.columnText(2);
    record.weekday = static_cast<int>(statement.columnInt64(3));
    record.startMinute = static_cast<int>(statement.columnInt64(4));
    record.endMinute = static_cast<int>(statement.columnInt64(5));
    record.untilDate = statement.columnText(6);
    record.negotiable = statement.columnInt64(7) != 0;
    record.approvedToMove = statement.columnInt64(8) != 0;
    record.createdAt = fromEpochSeconds(statement.columnInt64(9));
    return record;
}

ParticipantPreferenceRecord readParticipantPreference(const Statement& statement)
{
    ParticipantPreferenceRecord record;
    record.participantId = statement.columnText(0);
    record.maxWeeklySessions = static_cast<int>(statement.columnInt64(1));
    record.preferredSubject = statement.columnText(2);
    record.interests = statement.columnText(3);
    record.updatedAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

StudentRequestRecord readStudentRequest(const Statement& statement)
{
    StudentRequestRecord record;
    record.id = statement.columnText(0);
    record.studentId = statement.columnText(1);
    record.subject = statement.columnText(2);
    record.preferredMinutes = static_cast<int>(statement.columnInt64(3));
    record.minimumMinutes = static_cast<int>(statement.columnInt64(4));
    record.status = statement.columnText(5);
    record.notes = statement.columnText(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    return record;
}

TutoringAssignmentRecord readTutoringAssignment(const Statement& statement)
{
    TutoringAssignmentRecord record;
    record.id = statement.columnText(0);
    record.tutorId = statement.columnText(1);
    record.studentId = statement.columnText(2);
    record.requestId = statement.columnTextOptional(3);
    record.subject = statement.columnText(4);
    record.startsAt = fromEpochSeconds(statement.columnInt64(5));
    record.endsAt = fromEpochSeconds(statement.columnInt64(6));
    record.minutes = static_cast<int>(statement.columnInt64(7));
    record.score = statement.columnDouble(8);
    record.state = statement.columnText(9);
    record.rationale = statement.columnText(10);
    record.createdAt = fromEpochSeconds(statement.columnInt64(11));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(12));
    return record;
}

ResourceRecord readResource(const Statement& statement)
{
    ResourceRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.kind = statement.columnText(2);
    record.capacity = static_cast<int>(statement.columnInt64(3));
    record.location = statement.columnText(4);
    record.features = statement.columnText(5);
    record.setupMinutes = static_cast<int>(statement.columnInt64(6));
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(9));
    return record;
}

ResourceAvailabilityRecord readResourceAvailability(const Statement& statement)
{
    ResourceAvailabilityRecord record;
    record.id = statement.columnText(0);
    record.resourceId = statement.columnText(1);
    record.startsAt = fromEpochSeconds(statement.columnInt64(2));
    record.endsAt = fromEpochSeconds(statement.columnInt64(3));
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

ResourceBookingRecord readResourceBooking(const Statement& statement)
{
    ResourceBookingRecord record;
    record.id = statement.columnText(0);
    record.resourceId = statement.columnText(1);
    record.startsAt = fromEpochSeconds(statement.columnInt64(2));
    record.endsAt = fromEpochSeconds(statement.columnInt64(3));
    record.purpose = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

FairnessObservationRecord readFairnessObservation(const Statement& statement)
{
    FairnessObservationRecord record;
    record.id = statement.columnText(0);
    record.groupId = statement.columnTextOptional(1);
    record.participantId = statement.columnText(2);
    record.metricKey = statement.columnText(3);
    record.metricValue = statement.columnDouble(4);
    record.observedAt = fromEpochSeconds(statement.columnInt64(5));
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

bool isKnownRequestState(const std::string& state)
{
    return state == "open" || state == "scheduled" || state == "canceled" || state == "completed";
}

bool isKnownAssignmentState(const std::string& state)
{
    return state == "applied" || state == "canceled" || state == "completed";
}

} // namespace

core::Result<ParticipantRoleRecord> ParticipantRoleRepository::ensure(const std::string& name,
                                                                      const std::string& description)
{
    if (name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "role name must not be empty", "participant_roles");
    }
    auto insert = connection_->prepare("INSERT INTO participant_roles(id, name, description) VALUES(?, ?, ?) "
                                       "ON CONFLICT(name) DO NOTHING");
    if (!insert) {
        return insert.error();
    }
    Binder binder(insert.value());
    binder(core::generateUuidV4())(name)(description);
    if (!binder.ok()) {
        return binder.error();
    }
    auto inserted = insert.value().step();
    if (!inserted) {
        return inserted.error();
    }

    auto select = connection_->prepare(std::string("SELECT ") + kParticipantRoleColumns +
                                       " FROM participant_roles WHERE name = ?");
    if (!select) {
        return select.error();
    }
    if (core::Status bound = select.value().bind(1, name); !bound) {
        return bound.error();
    }
    auto row = select.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return core::makeError(core::ErrorCode::Internal, "role vanished after insert", name);
    }
    return readParticipantRole(select.value());
}

core::Result<std::vector<ParticipantRoleRecord>> ParticipantRoleRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantRoleColumns +
                                          " FROM participant_roles ORDER BY name");
    if (!statement) {
        return statement.error();
    }
    std::vector<ParticipantRoleRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipantRole(statement.value()));
    }
    return records;
}

core::Result<std::vector<ParticipantRoleRecord>>
ParticipantRoleRepository::listForParticipant(const std::string& participantId) const
{
    auto statement = connection_->prepare("SELECT r.id, r.name, r.description FROM participant_roles r "
                                          "JOIN participant_role_assignments a ON a.role_id = r.id "
                                          "WHERE a.participant_id = ? ORDER BY r.name");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, participantId); !bound) {
        return bound.error();
    }
    std::vector<ParticipantRoleRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipantRole(statement.value()));
    }
    return records;
}

core::Status ParticipantRoleRepository::assign(const std::string& participantId, const std::string& roleId)
{
    auto statement = connection_->prepare(
        "INSERT OR IGNORE INTO participant_role_assignments(participant_id, role_id) VALUES(?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(participantId)(roleId);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    return row ? core::Status{} : core::Status{row.error()};
}

core::Status ParticipantRoleRepository::unassign(const std::string& participantId, const std::string& roleId)
{
    auto statement =
        connection_->prepare("DELETE FROM participant_role_assignments WHERE participant_id = ? AND role_id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(participantId)(roleId);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "role is not assigned to that participant", participantId);
    }
    return core::Status{};
}

core::Result<ParticipantSkillRecord> ParticipantSkillRepository::upsert(ParticipantSkillRecord record)
{
    if (record.participantId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "participant id must not be empty",
                               "participant_skills");
    }
    if (record.skill.empty()) {
        return core::makeError(core::ErrorCode::Validation, "skill name must not be empty", "participant_skills");
    }
    if (record.level < 1 || record.level > 5) {
        return core::makeError(core::ErrorCode::Validation, "skill level must be between 1 and 5",
                               "participant_skills");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "participant_skills"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);

    auto statement = connection_->prepare(
        "INSERT INTO participant_skills(id, participant_id, skill, level, created_at) VALUES(?, ?, ?, ?, ?) "
        "ON CONFLICT(participant_id, skill) DO UPDATE SET level = excluded.level");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.participantId)(record.skill)(record.level)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }

    auto select = connection_->prepare(std::string("SELECT ") + kParticipantSkillColumns +
                                       " FROM participant_skills WHERE participant_id = ? AND skill = ?");
    if (!select) {
        return select.error();
    }
    Binder selectBinder(select.value());
    selectBinder(record.participantId)(record.skill);
    if (!selectBinder.ok()) {
        return selectBinder.error();
    }
    auto selected = select.value().step();
    if (!selected) {
        return selected.error();
    }
    if (selected.value() == StepResult::Done) {
        return core::makeError(core::ErrorCode::Internal, "skill vanished after upsert", record.skill);
    }
    return readParticipantSkill(select.value());
}

core::Result<std::vector<ParticipantSkillRecord>>
ParticipantSkillRepository::listForParticipant(const std::string& participantId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantSkillColumns +
                                          " FROM participant_skills WHERE participant_id = ? ORDER BY skill");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, participantId); !bound) {
        return bound.error();
    }
    std::vector<ParticipantSkillRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipantSkill(statement.value()));
    }
    return records;
}

core::Result<std::vector<ParticipantSkillRecord>> ParticipantSkillRepository::listAll() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantSkillColumns +
                                          " FROM participant_skills ORDER BY participant_id, skill");
    if (!statement) {
        return statement.error();
    }
    std::vector<ParticipantSkillRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipantSkill(statement.value()));
    }
    return records;
}

core::Status ParticipantSkillRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM participant_skills WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such skill", id);
    }
    return core::Status{};
}

core::Result<ParticipantCommitmentRecord> ParticipantCommitmentRepository::insert(ParticipantCommitmentRecord record)
{
    if (record.participantId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "participant id must not be empty",
                               "participant_commitments");
    }
    if (record.weekday < 1 || record.weekday > 7) {
        return core::makeError(core::ErrorCode::Validation, "weekday must be between 1 and 7",
                               "participant_commitments");
    }
    if (record.startMinute < 0 || record.endMinute > 1440 || record.endMinute <= record.startMinute) {
        return core::makeError(core::ErrorCode::Validation, "commitment must end after it starts",
                               "participant_commitments");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "participant_commitments"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);

    auto statement = connection_->prepare(
        "INSERT INTO participant_commitments(id, participant_id, description, weekday, start_minute, "
        "end_minute, until_date, negotiable, approved_to_move, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.participantId)(record.description)(record.weekday)(record.startMinute)(record.endMinute)(
        record.untilDate)(record.negotiable)(record.approvedToMove)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ParticipantCommitmentRecord>>
ParticipantCommitmentRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCommitmentColumns +
                                          " FROM participant_commitments WHERE id = ?");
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
        return std::optional<ParticipantCommitmentRecord>{};
    }
    return std::optional<ParticipantCommitmentRecord>{readCommitment(statement.value())};
}

core::Result<std::vector<ParticipantCommitmentRecord>>
ParticipantCommitmentRepository::listForParticipant(const std::string& participantId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCommitmentColumns +
                                          " FROM participant_commitments WHERE participant_id = ? "
                                          "ORDER BY weekday, start_minute, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, participantId); !bound) {
        return bound.error();
    }
    std::vector<ParticipantCommitmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readCommitment(statement.value()));
    }
    return records;
}

core::Result<std::vector<ParticipantCommitmentRecord>> ParticipantCommitmentRepository::listAll() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCommitmentColumns +
                                          " FROM participant_commitments ORDER BY participant_id, weekday, "
                                          "start_minute, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ParticipantCommitmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readCommitment(statement.value()));
    }
    return records;
}

core::Status ParticipantCommitmentRepository::update(ParticipantCommitmentRecord record)
{
    if (record.weekday < 1 || record.weekday > 7 || record.startMinute < 0 || record.endMinute > 1440 ||
        record.endMinute <= record.startMinute) {
        return core::makeError(core::ErrorCode::Validation, "invalid commitment window", "participant_commitments");
    }
    auto statement = connection_->prepare(
        "UPDATE participant_commitments SET description = ?, weekday = ?, start_minute = ?, end_minute = ?, "
        "until_date = ?, negotiable = ?, approved_to_move = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.description)(record.weekday)(record.startMinute)(record.endMinute)(record.untilDate)(
        record.negotiable)(record.approvedToMove)(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such commitment", record.id);
    }
    return core::Status{};
}

core::Status ParticipantCommitmentRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM participant_commitments WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such commitment", id);
    }
    return core::Status{};
}

core::Result<ParticipantPreferenceRecord> ParticipantPreferenceRepository::upsert(ParticipantPreferenceRecord record)
{
    if (record.participantId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "participant id must not be empty",
                               "participant_preferences");
    }
    if (record.maxWeeklySessions < 0) {
        return core::makeError(core::ErrorCode::Validation, "weekly session limit must not be negative",
                               "participant_preferences");
    }
    record.updatedAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO participant_preferences(participant_id, max_weekly_sessions, preferred_subject, "
        "interests, updated_at) VALUES(?, ?, ?, ?, ?) "
        "ON CONFLICT(participant_id) DO UPDATE SET max_weekly_sessions = excluded.max_weekly_sessions, "
        "preferred_subject = excluded.preferred_subject, interests = excluded.interests, "
        "updated_at = excluded.updated_at");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.participantId)(record.maxWeeklySessions)(record.preferredSubject)(record.interests)(
        toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ParticipantPreferenceRecord>>
ParticipantPreferenceRepository::get(const std::string& participantId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantPreferenceColumns +
                                          " FROM participant_preferences WHERE participant_id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, participantId); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<ParticipantPreferenceRecord>{};
    }
    return std::optional<ParticipantPreferenceRecord>{readParticipantPreference(statement.value())};
}

core::Result<std::vector<ParticipantPreferenceRecord>> ParticipantPreferenceRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantPreferenceColumns +
                                          " FROM participant_preferences ORDER BY participant_id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ParticipantPreferenceRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipantPreference(statement.value()));
    }
    return records;
}

core::Status ParticipantPreferenceRepository::remove(const std::string& participantId)
{
    auto statement = connection_->prepare("DELETE FROM participant_preferences WHERE participant_id = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, participantId); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no preferences for that participant", participantId);
    }
    return core::Status{};
}

core::Result<StudentRequestRecord> StudentRequestRepository::insert(StudentRequestRecord record)
{
    if (record.studentId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "student id must not be empty", "student_requests");
    }
    if (record.subject.empty()) {
        return core::makeError(core::ErrorCode::Validation, "request subject must not be empty", "student_requests");
    }
    if (record.preferredMinutes <= 0 || record.minimumMinutes <= 0 || record.minimumMinutes > record.preferredMinutes) {
        return core::makeError(core::ErrorCode::Validation,
                               "durations must be positive and the minimum must not exceed the preferred",
                               "student_requests");
    }
    if (!isKnownRequestState(record.status)) {
        return core::makeError(core::ErrorCode::Validation, "unknown request state", "student_requests");
    }
    if (record.status == "open") {
        auto existing = findOpenForStudent(record.studentId);
        if (!existing) {
            return existing.error();
        }
        if (existing.value()) {
            return core::makeError(core::ErrorCode::Conflict, "that student already has an open request",
                                   record.studentId);
        }
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "student_requests"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO student_requests(id, student_id, subject, preferred_minutes, minimum_minutes, status, "
        "notes, created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.studentId)(record.subject)(record.preferredMinutes)(record.minimumMinutes)(record.status)(
        record.notes)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<StudentRequestRecord>> StudentRequestRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kStudentRequestColumns + " FROM student_requests WHERE id = ?");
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
        return std::optional<StudentRequestRecord>{};
    }
    return std::optional<StudentRequestRecord>{readStudentRequest(statement.value())};
}

core::Result<std::vector<StudentRequestRecord>> StudentRequestRepository::listAll() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kStudentRequestColumns +
                                          " FROM student_requests ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<StudentRequestRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readStudentRequest(statement.value()));
    }
    return records;
}

core::Result<std::vector<StudentRequestRecord>> StudentRequestRepository::listOpen() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kStudentRequestColumns +
                                          " FROM student_requests WHERE status = 'open' ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<StudentRequestRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readStudentRequest(statement.value()));
    }
    return records;
}

core::Result<std::optional<StudentRequestRecord>>
StudentRequestRepository::findOpenForStudent(const std::string& studentId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kStudentRequestColumns +
                                          " FROM student_requests WHERE student_id = ? AND status = 'open'");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, studentId); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<StudentRequestRecord>{};
    }
    return std::optional<StudentRequestRecord>{readStudentRequest(statement.value())};
}

core::Status StudentRequestRepository::update(StudentRequestRecord record)
{
    if (!isKnownRequestState(record.status)) {
        return core::makeError(core::ErrorCode::Validation, "unknown request state", "student_requests");
    }
    if (record.preferredMinutes <= 0 || record.minimumMinutes <= 0 || record.minimumMinutes > record.preferredMinutes) {
        return core::makeError(core::ErrorCode::Validation, "invalid request durations", "student_requests");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE student_requests SET subject = ?, preferred_minutes = ?, minimum_minutes = ?, status = ?, "
        "notes = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.subject)(record.preferredMinutes)(record.minimumMinutes)(record.status)(record.notes)(
        toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such student request", record.id);
    }
    return core::Status{};
}

core::Status StudentRequestRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM student_requests WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such student request", id);
    }
    return core::Status{};
}

core::Result<TutoringAssignmentRecord> TutoringAssignmentRepository::insert(TutoringAssignmentRecord record)
{
    if (record.tutorId.empty() || record.studentId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "tutor and student are required",
                               "tutoring_assignments");
    }
    if (!(record.startsAt < record.endsAt) || record.minutes <= 0) {
        return core::makeError(core::ErrorCode::Validation, "assignment must have a positive interval",
                               "tutoring_assignments");
    }
    if (!isKnownAssignmentState(record.state)) {
        return core::makeError(core::ErrorCode::Validation, "unknown assignment state", "tutoring_assignments");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "tutoring_assignments"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO tutoring_assignments(id, tutor_id, student_id, request_id, subject, starts_at, ends_at, "
        "minutes, score, state, rationale, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.tutorId)(record.studentId)(record.requestId)(record.subject)(
        toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))(record.minutes)(record.score)(record.state)(
        record.rationale)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<TutoringAssignmentRecord>> TutoringAssignmentRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kTutoringAssignmentColumns +
                                          " FROM tutoring_assignments WHERE id = ?");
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
        return std::optional<TutoringAssignmentRecord>{};
    }
    return std::optional<TutoringAssignmentRecord>{readTutoringAssignment(statement.value())};
}

core::Result<std::vector<TutoringAssignmentRecord>> TutoringAssignmentRepository::listAll() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kTutoringAssignmentColumns +
                                          " FROM tutoring_assignments ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<TutoringAssignmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readTutoringAssignment(statement.value()));
    }
    return records;
}

core::Result<std::vector<TutoringAssignmentRecord>>
TutoringAssignmentRepository::listByState(const std::string& state) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kTutoringAssignmentColumns +
                                          " FROM tutoring_assignments WHERE state = ? ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, state); !bound) {
        return bound.error();
    }
    std::vector<TutoringAssignmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readTutoringAssignment(statement.value()));
    }
    return records;
}

core::Result<std::vector<TutoringAssignmentRecord>>
TutoringAssignmentRepository::listForPair(const std::string& tutorId, const std::string& studentId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kTutoringAssignmentColumns +
                                          " FROM tutoring_assignments WHERE tutor_id = ? AND student_id = ? "
                                          "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(tutorId)(studentId);
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<TutoringAssignmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readTutoringAssignment(statement.value()));
    }
    return records;
}

core::Status TutoringAssignmentRepository::update(TutoringAssignmentRecord record)
{
    if (!isKnownAssignmentState(record.state)) {
        return core::makeError(core::ErrorCode::Validation, "unknown assignment state", "tutoring_assignments");
    }
    if (!(record.startsAt < record.endsAt) || record.minutes <= 0) {
        return core::makeError(core::ErrorCode::Validation, "assignment must have a positive interval",
                               "tutoring_assignments");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE tutoring_assignments SET subject = ?, starts_at = ?, ends_at = ?, minutes = ?, score = ?, "
        "state = ?, rationale = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.subject)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))(record.minutes)(
        record.score)(record.state)(record.rationale)(toEpochSeconds(record.updatedAt))(record.id);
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
            return core::makeError(core::ErrorCode::NotFound, "no such tutoring assignment", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict, "assignment did not change", record.id);
    }
    return core::Status{};
}

core::Result<ResourceRecord> ResourceRepository::insert(ResourceRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "resource name must not be empty", "resources");
    }
    if (record.capacity < 1) {
        return core::makeError(core::ErrorCode::Validation, "resource capacity must be positive", "resources");
    }
    if (record.setupMinutes < 0) {
        return core::makeError(core::ErrorCode::Validation, "setup time must not be negative", "resources");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "resources"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO resources(id, name, kind, capacity, location, features, setup_minutes, created_at, "
        "updated_at, archived_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.kind)(record.capacity)(record.location)(record.features)(record.setupMinutes)(
        toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt))(record.archivedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ResourceRecord>> ResourceRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceColumns + " FROM resources WHERE id = ?");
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
        return std::optional<ResourceRecord>{};
    }
    return std::optional<ResourceRecord>{readResource(statement.value())};
}

core::Result<std::vector<ResourceRecord>> ResourceRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceColumns +
                                          " FROM resources WHERE archived_at IS NULL ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ResourceRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResource(statement.value()));
    }
    return records;
}

core::Status ResourceRepository::update(ResourceRecord record)
{
    if (record.name.empty() || record.capacity < 1 || record.setupMinutes < 0) {
        return core::makeError(core::ErrorCode::Validation, "invalid resource", "resources");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE resources SET name = ?, kind = ?, capacity = ?, location = ?, features = ?, setup_minutes = ?, "
        "updated_at = ? WHERE id = ? AND archived_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.kind)(record.capacity)(record.location)(record.features)(record.setupMinutes)(
        toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such active resource", record.id);
    }
    return core::Status{};
}

core::Status ResourceRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE resources SET archived_at = ?, updated_at = ? WHERE id = ? AND archived_at IS NULL");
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
        return core::makeError(core::ErrorCode::NotFound, "no such active resource", id);
    }
    return core::Status{};
}

core::Result<ResourceAvailabilityRecord> ResourceAvailabilityRepository::insert(ResourceAvailabilityRecord record)
{
    if (record.resourceId.empty() || !(record.startsAt < record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "availability needs a resource and a positive window",
                               "resource_availability");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "resource_availability"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO resource_availability(id, resource_id, starts_at, ends_at, created_at) VALUES(?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.resourceId)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))(
        toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<ResourceAvailabilityRecord>>
ResourceAvailabilityRepository::listOverlapping(core::Instant from, core::Instant to) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceAvailabilityColumns +
                                          " FROM resource_availability WHERE starts_at < ? AND ends_at > ? "
                                          "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<ResourceAvailabilityRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResourceAvailability(statement.value()));
    }
    return records;
}

core::Result<std::vector<ResourceAvailabilityRecord>>
ResourceAvailabilityRepository::listForResource(const std::string& resourceId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceAvailabilityColumns +
                                          " FROM resource_availability WHERE resource_id = ? "
                                          "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, resourceId); !bound) {
        return bound.error();
    }
    std::vector<ResourceAvailabilityRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResourceAvailability(statement.value()));
    }
    return records;
}

core::Status ResourceAvailabilityRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM resource_availability WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such resource availability window", id);
    }
    return core::Status{};
}

core::Result<ResourceBookingRecord> ResourceBookingRepository::insert(ResourceBookingRecord record)
{
    if (record.resourceId.empty() || !(record.startsAt < record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "booking needs a resource and a positive window",
                               "resource_bookings");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "resource_bookings"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement =
        connection_->prepare("INSERT INTO resource_bookings(id, resource_id, starts_at, ends_at, purpose, created_at) "
                             "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.resourceId)(toEpochSeconds(record.startsAt))(toEpochSeconds(record.endsAt))(
        record.purpose)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<ResourceBookingRecord>> ResourceBookingRepository::listOverlapping(core::Instant from,
                                                                                            core::Instant to) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceBookingColumns +
                                          " FROM resource_bookings WHERE starts_at < ? AND ends_at > ? "
                                          "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(toEpochSeconds(to))(toEpochSeconds(from));
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<ResourceBookingRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResourceBooking(statement.value()));
    }
    return records;
}

core::Result<std::vector<ResourceBookingRecord>>
ResourceBookingRepository::listForResource(const std::string& resourceId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceBookingColumns +
                                          " FROM resource_bookings WHERE resource_id = ? "
                                          "ORDER BY starts_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, resourceId); !bound) {
        return bound.error();
    }
    std::vector<ResourceBookingRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResourceBooking(statement.value()));
    }
    return records;
}

core::Status ResourceBookingRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM resource_bookings WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such resource booking", id);
    }
    return core::Status{};
}

core::Result<FairnessObservationRecord> FairnessObservationRepository::insert(FairnessObservationRecord record)
{
    if (record.participantId.empty() || record.metricKey.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a fairness observation needs a participant and a metric",
                               "fairness_observations");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "fairness_observations"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    if (record.observedAt.time_since_epoch().count() == 0) {
        record.observedAt = record.createdAt;
    }
    auto statement = connection_->prepare(
        "INSERT INTO fairness_observations(id, group_id, participant_id, metric_key, metric_value, "
        "observed_at, created_at) VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.groupId)(record.participantId)(record.metricKey)(record.metricValue)(
        toEpochSeconds(record.observedAt))(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<FairnessObservationRecord>> FairnessObservationRepository::listAll() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kFairnessObservationColumns +
                                          " FROM fairness_observations ORDER BY observed_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<FairnessObservationRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readFairnessObservation(statement.value()));
    }
    return records;
}

core::Result<std::vector<FairnessObservationRecord>>
FairnessObservationRepository::listForParticipant(const std::string& participantId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kFairnessObservationColumns +
                                          " FROM fairness_observations WHERE participant_id = ? "
                                          "ORDER BY observed_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, participantId); !bound) {
        return bound.error();
    }
    std::vector<FairnessObservationRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readFairnessObservation(statement.value()));
    }
    return records;
}

core::Status CoordinationGroupRepository::replaceAll(const std::vector<CoordinationGroupRecord>& groups)
{
    auto transaction = Transaction::begin(*connection_, TransactionMode::Immediate);
    if (!transaction) {
        return transaction.error();
    }
    {
        auto clear = connection_->execute("DELETE FROM coordination_groups");
        if (!clear) {
            return clear;
        }
    }
    for (const CoordinationGroupRecord& group : groups) {
        if (group.name.empty()) {
            return core::makeError(core::ErrorCode::Validation, "group name must not be empty", "coordination_groups");
        }
        const std::string id = group.id.empty() ? core::generateUuidV4() : group.id;
        if (core::Status valid = validateUuid(id, "coordination_groups"); !valid) {
            return valid;
        }
        auto insert = connection_->prepare(
            "INSERT INTO coordination_groups(id, name, description, leader_id) VALUES(?, ?, ?, ?)");
        if (!insert) {
            return insert.error();
        }
        Binder binder(insert.value());
        binder(id)(group.name)(group.description)(group.leaderId);
        if (!binder.ok()) {
            return binder.error();
        }
        auto row = insert.value().step();
        if (!row) {
            return row.error();
        }
        for (const std::string& memberId : group.memberIds) {
            auto member =
                connection_->prepare("INSERT OR IGNORE INTO group_assignments(group_id, participant_id) VALUES(?, ?)");
            if (!member) {
                return member.error();
            }
            Binder memberBinder(member.value());
            memberBinder(id)(memberId);
            if (!memberBinder.ok()) {
                return memberBinder.error();
            }
            auto memberRow = member.value().step();
            if (!memberRow) {
                return memberRow.error();
            }
        }
    }
    return transaction.value().commit();
}

core::Result<std::vector<CoordinationGroupRecord>> CoordinationGroupRepository::list() const
{
    auto groups =
        connection_->prepare("SELECT id, name, description, leader_id, created_at, updated_at FROM coordination_groups "
                             "ORDER BY created_at, id");
    if (!groups) {
        return groups.error();
    }
    std::vector<CoordinationGroupRecord> records;
    for (;;) {
        auto row = groups.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        CoordinationGroupRecord record;
        record.id = groups.value().columnText(0);
        record.name = groups.value().columnText(1);
        record.description = groups.value().columnText(2);
        record.leaderId = groups.value().columnTextOptional(3);
        record.createdAt = fromEpochSeconds(groups.value().columnInt64(4));
        record.updatedAt = fromEpochSeconds(groups.value().columnInt64(5));
        records.push_back(std::move(record));
    }

    auto members =
        connection_->prepare("SELECT group_id, participant_id FROM group_assignments ORDER BY participant_id");
    if (!members) {
        return members.error();
    }
    for (;;) {
        auto row = members.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        const std::string groupId = members.value().columnText(0);
        for (CoordinationGroupRecord& record : records) {
            if (record.id == groupId) {
                record.memberIds.push_back(members.value().columnText(1));
                break;
            }
        }
    }
    return records;
}

core::Status CoordinationGroupRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM coordination_groups WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such coordination group", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// Coordination requests
// ---------------------------------------------------------------------------

namespace {

constexpr const char* kCoordinationRequestColumns =
    "id, title, description, requested_by, starts_at, ends_at, status, created_at, updated_at";
constexpr const char* kCoordinationResponseColumns = "id, request_id, participant_id, response, responded_at, message";
constexpr const char* kMeetingRequirementColumns = "id, request_id, requirement_kind, value, created_at";
constexpr const char* kParticipantAssignmentColumns = "id, request_id, participant_id, role_id, assigned_at";

CoordinationRequestRecord readCoordinationRequest(const Statement& statement)
{
    CoordinationRequestRecord record;
    record.id = statement.columnText(0);
    record.title = statement.columnText(1);
    record.description = statement.columnText(2);
    record.requestedBy = statement.columnTextOptional(3);
    record.startsAt = optionalInstant(statement.columnInt64Optional(4));
    record.endsAt = optionalInstant(statement.columnInt64Optional(5));
    record.status = statement.columnText(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    return record;
}

CoordinationResponseRecord readCoordinationResponse(const Statement& statement)
{
    CoordinationResponseRecord record;
    record.id = statement.columnText(0);
    record.requestId = statement.columnText(1);
    record.participantId = statement.columnText(2);
    record.response = statement.columnText(3);
    record.respondedAt = optionalInstant(statement.columnInt64Optional(4));
    record.message = statement.columnText(5);
    return record;
}

MeetingRequirementRecord readMeetingRequirement(const Statement& statement)
{
    MeetingRequirementRecord record;
    record.id = statement.columnText(0);
    record.requestId = statement.columnText(1);
    record.requirementKind = statement.columnText(2);
    record.value = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

ParticipantAssignmentRecord readParticipantAssignment(const Statement& statement)
{
    ParticipantAssignmentRecord record;
    record.id = statement.columnText(0);
    record.requestId = statement.columnText(1);
    record.participantId = statement.columnText(2);
    record.roleId = statement.columnTextOptional(3);
    record.assignedAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

bool isKnownResponse(const std::string& response)
{
    return response == "pending" || response == "accepted" || response == "declined" || response == "tentative";
}

} // namespace

core::Result<CoordinationRequestRecord> CoordinationRequestRepository::insert(CoordinationRequestRecord record)
{
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "request title must not be empty", "coordination_requests");
    }
    if (record.startsAt && record.endsAt && !(*record.startsAt < *record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "request ends before it starts", "coordination_requests");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "coordination_requests"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();

    auto statement = connection_->prepare(
        "INSERT INTO coordination_requests(id, title, description, requested_by, starts_at, ends_at, status, "
        "created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.title)(record.description)(record.requestedBy)(record.startsAt)(record.endsAt)(
        record.status)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<CoordinationRequestRecord>> CoordinationRequestRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCoordinationRequestColumns +
                                          " FROM coordination_requests WHERE id = ?");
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
        return std::optional<CoordinationRequestRecord>{};
    }
    return std::optional<CoordinationRequestRecord>{readCoordinationRequest(statement.value())};
}

core::Result<std::vector<CoordinationRequestRecord>> CoordinationRequestRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCoordinationRequestColumns +
                                          " FROM coordination_requests ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<CoordinationRequestRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readCoordinationRequest(statement.value()));
    }
    return records;
}

core::Status CoordinationRequestRepository::update(CoordinationRequestRecord record)
{
    if (record.title.empty()) {
        return core::makeError(core::ErrorCode::Validation, "request title must not be empty", "coordination_requests");
    }
    if (record.startsAt && record.endsAt && !(*record.startsAt < *record.endsAt)) {
        return core::makeError(core::ErrorCode::Validation, "request ends before it starts", "coordination_requests");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE coordination_requests SET title = ?, description = ?, requested_by = ?, starts_at = ?, "
        "ends_at = ?, status = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.title)(record.description)(record.requestedBy)(record.startsAt)(record.endsAt)(record.status)(
        toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such coordination request", record.id);
    }
    return core::Status{};
}

core::Status CoordinationRequestRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM coordination_requests WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such coordination request", id);
    }
    return core::Status{};
}

core::Result<CoordinationResponseRecord> CoordinationResponseRepository::upsert(CoordinationResponseRecord record)
{
    if (record.requestId.empty() || record.participantId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "a response needs a request and a participant",
                               "coordination_responses");
    }
    if (!isKnownResponse(record.response)) {
        return core::makeError(core::ErrorCode::Validation, "unknown response state", "coordination_responses");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "coordination_responses"); !valid) {
        return valid.error();
    }
    auto statement = connection_->prepare(
        "INSERT INTO coordination_responses(id, request_id, participant_id, response, responded_at, message) "
        "VALUES(?, ?, ?, ?, ?, ?) ON CONFLICT(request_id, participant_id) DO UPDATE SET "
        "response = excluded.response, responded_at = excluded.responded_at, message = excluded.message");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.requestId)(record.participantId)(record.response)(record.respondedAt)(record.message);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<CoordinationResponseRecord>>
CoordinationResponseRepository::listForRequest(const std::string& requestId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCoordinationResponseColumns +
                                          " FROM coordination_responses WHERE request_id = ? "
                                          "ORDER BY participant_id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, requestId); !bound) {
        return bound.error();
    }
    std::vector<CoordinationResponseRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readCoordinationResponse(statement.value()));
    }
    return records;
}

core::Status CoordinationResponseRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM coordination_responses WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such coordination response", id);
    }
    return core::Status{};
}

core::Result<MeetingRequirementRecord> MeetingRequirementRepository::insert(MeetingRequirementRecord record)
{
    if (record.requestId.empty() || record.requirementKind.empty()) {
        return core::makeError(core::ErrorCode::Validation, "a requirement needs a request and a kind",
                               "meeting_requirements");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "meeting_requirements"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement =
        connection_->prepare("INSERT INTO meeting_requirements(id, request_id, requirement_kind, value, created_at) "
                             "VALUES(?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.requestId)(record.requirementKind)(record.value)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<MeetingRequirementRecord>>
MeetingRequirementRepository::listForRequest(const std::string& requestId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kMeetingRequirementColumns +
                                          " FROM meeting_requirements WHERE request_id = ? "
                                          "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, requestId); !bound) {
        return bound.error();
    }
    std::vector<MeetingRequirementRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readMeetingRequirement(statement.value()));
    }
    return records;
}

core::Status MeetingRequirementRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM meeting_requirements WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such meeting requirement", id);
    }
    return core::Status{};
}

core::Result<ParticipantAssignmentRecord> ParticipantAssignmentRepository::insert(ParticipantAssignmentRecord record)
{
    if (record.requestId.empty() || record.participantId.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "an assignment needs a request and a participant",
                               "participant_assignments");
    }
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (core::Status valid = validateUuid(record.id, "participant_assignments"); !valid) {
        return valid.error();
    }
    record.assignedAt = ensureTimestamp(record.assignedAt);
    auto statement = connection_->prepare(
        "INSERT INTO participant_assignments(id, request_id, participant_id, role_id, assigned_at) "
        "VALUES(?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.requestId)(record.participantId)(record.roleId)(toEpochSeconds(record.assignedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<ParticipantAssignmentRecord>>
ParticipantAssignmentRepository::listForRequest(const std::string& requestId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kParticipantAssignmentColumns +
                                          " FROM participant_assignments WHERE request_id = ? "
                                          "ORDER BY assigned_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, requestId); !bound) {
        return bound.error();
    }
    std::vector<ParticipantAssignmentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readParticipantAssignment(statement.value()));
    }
    return records;
}

core::Status ParticipantAssignmentRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM participant_assignments WHERE id = ?");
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
        return core::makeError(core::ErrorCode::NotFound, "no such participant assignment", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// Shared helpers for the aggregate repositories below
// ---------------------------------------------------------------------------
namespace {

// Used by tables without a revision column: an update that matched no row is a
// missing row, not a silent success.
core::Status requireChanged(const Connection& connection, const char* what, const std::string& id)
{
    if (connection.changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, std::string("no such ") + what, id);
    }
    return core::Status{};
}

std::string generatedId(std::string id)
{
    return id.empty() ? core::generateUuidV4() : std::move(id);
}

} // namespace

// ---------------------------------------------------------------------------
// WorkspaceRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kWorkspaceColumns = "id, name, description, default_time_zone, created_at, updated_at";

WorkspaceRecord readWorkspace(const Statement& statement)
{
    WorkspaceRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.description = statement.columnText(2);
    record.defaultTimeZone = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<WorkspaceRecord> WorkspaceRepository::ensure(const std::string& name,
                                                          const std::string& defaultTimeZone)
{
    if (name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "workspace name must not be empty", "workspace");
    }
    const std::string id = core::generateUuidV4();
    const auto stamp = toEpochSeconds(now());
    auto fill = connection_->prepare(
        "INSERT INTO workspace(id, name, description, default_time_zone, created_at, updated_at) "
        "SELECT ?, ?, '', ?, ?, ? WHERE NOT EXISTS (SELECT 1 FROM workspace)");
    if (!fill) {
        return fill.error();
    }
    Binder binder(fill.value());
    binder(id)(name)(defaultTimeZone)(stamp)(stamp);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = fill.value().step();
    if (!row) {
        return row.error();
    }

    auto select = connection_->prepare(std::string("SELECT ") + kWorkspaceColumns + " FROM workspace LIMIT 1");
    if (!select) {
        return select.error();
    }
    auto selected = select.value().step();
    if (!selected) {
        return selected.error();
    }
    if (selected.value() == StepResult::Done) {
        return core::makeError(core::ErrorCode::Internal, "workspace row missing after ensure", "workspace");
    }
    return readWorkspace(select.value());
}

core::Result<std::optional<WorkspaceRecord>> WorkspaceRepository::get() const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kWorkspaceColumns + " FROM workspace LIMIT 1");
    if (!statement) {
        return statement.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<WorkspaceRecord>{};
    }
    return std::optional<WorkspaceRecord>{readWorkspace(statement.value())};
}

core::Status WorkspaceRepository::update(WorkspaceRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "workspace name must not be empty", "workspace");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE workspace SET name = ?, description = ?, default_time_zone = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.description)(record.defaultTimeZone)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "workspace", record.id);
}

core::Status WorkspaceRepository::setMetadata(const std::string& key, const std::string& value)
{
    if (key.empty()) {
        return core::makeError(core::ErrorCode::Validation, "metadata key must not be empty", "workspace_metadata");
    }
    auto statement = connection_->prepare(
        "INSERT INTO workspace_metadata(key, value, updated_at) VALUES(?, ?, ?) "
        "ON CONFLICT(key) DO UPDATE SET value = excluded.value, updated_at = excluded.updated_at");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(key)(value)(toEpochSeconds(now()));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return core::Status{};
}

core::Result<std::optional<WorkspaceMetadataRecord>>
WorkspaceRepository::getMetadata(const std::string& key) const
{
    auto statement =
        connection_->prepare("SELECT key, value, updated_at FROM workspace_metadata WHERE key = ?");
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
        return std::optional<WorkspaceMetadataRecord>{};
    }
    WorkspaceMetadataRecord record;
    record.key = statement.value().columnText(0);
    record.value = statement.value().columnText(1);
    record.updatedAt = fromEpochSeconds(statement.value().columnInt64(2));
    return std::optional<WorkspaceMetadataRecord>{std::move(record)};
}

core::Result<std::vector<WorkspaceMetadataRecord>> WorkspaceRepository::listMetadata() const
{
    auto statement =
        connection_->prepare("SELECT key, value, updated_at FROM workspace_metadata ORDER BY key");
    if (!statement) {
        return statement.error();
    }
    std::vector<WorkspaceMetadataRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        WorkspaceMetadataRecord record;
        record.key = statement.value().columnText(0);
        record.value = statement.value().columnText(1);
        record.updatedAt = fromEpochSeconds(statement.value().columnInt64(2));
        records.push_back(std::move(record));
    }
    return records;
}

core::Status WorkspaceRepository::removeMetadata(const std::string& key)
{
    auto statement = connection_->prepare("DELETE FROM workspace_metadata WHERE key = ?");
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
    return requireChanged(*connection_, "workspace metadata", key);
}

// ---------------------------------------------------------------------------
// ResponsibilityTypeRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kResponsibilityTypeColumns =
    "id, name, description, default_scheduling_behavior, created_at, updated_at, archived_at";

ResponsibilityTypeRecord readResponsibilityType(const Statement& statement)
{
    ResponsibilityTypeRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.description = statement.columnText(2);
    record.defaultSchedulingBehavior = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(6));
    return record;
}

} // namespace

core::Result<ResponsibilityTypeRecord>
ResponsibilityTypeRepository::insert(ResponsibilityTypeRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "type name must not be empty",
                               "responsibility_types");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_types"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_types(id, name, description, default_scheduling_behavior, "
        "created_at, updated_at, archived_at) VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.description)(record.defaultSchedulingBehavior)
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

core::Result<std::optional<ResponsibilityTypeRecord>>
ResponsibilityTypeRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResponsibilityTypeColumns
                                          + " FROM responsibility_types WHERE id = ?");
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
        return std::optional<ResponsibilityTypeRecord>{};
    }
    return std::optional<ResponsibilityTypeRecord>{readResponsibilityType(statement.value())};
}

core::Result<std::vector<ResponsibilityTypeRecord>>
ResponsibilityTypeRepository::list(bool includeArchived) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kResponsibilityTypeColumns + " FROM responsibility_types"
        + (includeArchived ? "" : " WHERE archived_at IS NULL") + " ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ResponsibilityTypeRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityType(statement.value()));
    }
    return records;
}

core::Status ResponsibilityTypeRepository::update(ResponsibilityTypeRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "type name must not be empty",
                               "responsibility_types");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE responsibility_types SET name = ?, description = ?, default_scheduling_behavior = ?, "
        "updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.description)(record.defaultSchedulingBehavior)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "responsibility type", record.id);
}

core::Status ResponsibilityTypeRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE responsibility_types SET archived_at = ?, updated_at = ? WHERE id = ? AND archived_at IS NULL");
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
    return requireChanged(*connection_, "responsibility type", id);
}

core::Status ResponsibilityTypeRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibility_types WHERE id = ?");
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
    return requireChanged(*connection_, "responsibility type", id);
}

// ---------------------------------------------------------------------------
// ResponsibilityCategoryRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kResponsibilityCategoryColumns =
    "id, name, parent_id, created_at, updated_at, archived_at";

ResponsibilityCategoryRecord readResponsibilityCategory(const Statement& statement)
{
    ResponsibilityCategoryRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.parentId = statement.columnTextOptional(2);
    record.createdAt = fromEpochSeconds(statement.columnInt64(3));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(4));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(5));
    return record;
}

} // namespace

core::Result<ResponsibilityCategoryRecord>
ResponsibilityCategoryRepository::insert(ResponsibilityCategoryRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "category name must not be empty",
                               "responsibility_categories");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_categories"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_categories(id, name, parent_id, created_at, updated_at, archived_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.parentId)(toEpochSeconds(record.createdAt))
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

core::Result<std::optional<ResponsibilityCategoryRecord>>
ResponsibilityCategoryRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResponsibilityCategoryColumns
                                          + " FROM responsibility_categories WHERE id = ?");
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
        return std::optional<ResponsibilityCategoryRecord>{};
    }
    return std::optional<ResponsibilityCategoryRecord>{readResponsibilityCategory(statement.value())};
}

core::Result<std::vector<ResponsibilityCategoryRecord>>
ResponsibilityCategoryRepository::list(bool includeArchived) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kResponsibilityCategoryColumns + " FROM responsibility_categories"
        + (includeArchived ? "" : " WHERE archived_at IS NULL") + " ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ResponsibilityCategoryRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityCategory(statement.value()));
    }
    return records;
}

core::Status ResponsibilityCategoryRepository::update(ResponsibilityCategoryRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "category name must not be empty",
                               "responsibility_categories");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE responsibility_categories SET name = ?, parent_id = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.parentId)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "responsibility category", record.id);
}

core::Status ResponsibilityCategoryRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE responsibility_categories SET archived_at = ?, updated_at = ? "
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
    return requireChanged(*connection_, "responsibility category", id);
}

core::Status ResponsibilityCategoryRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibility_categories WHERE id = ?");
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
    return requireChanged(*connection_, "responsibility category", id);
}

// ---------------------------------------------------------------------------
// ResponsibilityDomainRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kResponsibilityDomainColumns =
    "id, name, description, created_at, updated_at, archived_at";

ResponsibilityDomainRecord readResponsibilityDomain(const Statement& statement)
{
    ResponsibilityDomainRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.description = statement.columnText(2);
    record.createdAt = fromEpochSeconds(statement.columnInt64(3));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(4));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(5));
    return record;
}

} // namespace

core::Result<ResponsibilityDomainRecord>
ResponsibilityDomainRepository::insert(ResponsibilityDomainRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "domain name must not be empty",
                               "responsibility_domains");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_domains"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_domains(id, name, description, created_at, updated_at, archived_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.description)(toEpochSeconds(record.createdAt))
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

core::Result<std::optional<ResponsibilityDomainRecord>>
ResponsibilityDomainRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResponsibilityDomainColumns
                                          + " FROM responsibility_domains WHERE id = ?");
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
        return std::optional<ResponsibilityDomainRecord>{};
    }
    return std::optional<ResponsibilityDomainRecord>{readResponsibilityDomain(statement.value())};
}

core::Result<std::vector<ResponsibilityDomainRecord>>
ResponsibilityDomainRepository::list(bool includeArchived) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kResponsibilityDomainColumns + " FROM responsibility_domains"
        + (includeArchived ? "" : " WHERE archived_at IS NULL") + " ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ResponsibilityDomainRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityDomain(statement.value()));
    }
    return records;
}

core::Status ResponsibilityDomainRepository::update(ResponsibilityDomainRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "domain name must not be empty",
                               "responsibility_domains");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE responsibility_domains SET name = ?, description = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.description)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "responsibility domain", record.id);
}

core::Status ResponsibilityDomainRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE responsibility_domains SET archived_at = ?, updated_at = ? "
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
    return requireChanged(*connection_, "responsibility domain", id);
}

core::Status ResponsibilityDomainRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibility_domains WHERE id = ?");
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
    return requireChanged(*connection_, "responsibility domain", id);
}

// ---------------------------------------------------------------------------
// ResponsibilityRepository: structure owned by one responsibility
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kResponsibilityDependencyColumns =
    "id, prerequisite_id, dependent_id, dependency_type, minimum_lag_seconds, "
    "maximum_lag_seconds, hard, created_at";

ResponsibilityDependencyRecord readResponsibilityDependency(const Statement& statement)
{
    ResponsibilityDependencyRecord record;
    record.id = statement.columnText(0);
    record.prerequisiteId = statement.columnText(1);
    record.dependentId = statement.columnText(2);
    record.dependencyType = statement.columnText(3);
    record.minimumLagSeconds = statement.columnInt64(4);
    record.maximumLagSeconds = statement.columnInt64Optional(5);
    record.hard = statement.columnInt64(6) != 0;
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    return record;
}

constexpr const char* kResponsibilityComponentColumns =
    "id, responsibility_id, name, weight, created_at, updated_at";

ResponsibilityComponentRecord readResponsibilityComponent(const Statement& statement)
{
    ResponsibilityComponentRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.weight = statement.columnDouble(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

constexpr const char* kResponsibilityNoteColumns = "id, responsibility_id, body, created_at, updated_at, deleted_at";

ResponsibilityNoteRecord readResponsibilityNote(const Statement& statement)
{
    ResponsibilityNoteRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.body = statement.columnText(2);
    record.createdAt = fromEpochSeconds(statement.columnInt64(3));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(4));
    record.deletedAt = optionalInstant(statement.columnInt64Optional(5));
    return record;
}

constexpr const char* kResponsibilityProfileColumns = "id, responsibility_id, name, created_at, updated_at";

ResponsibilityProfileRecord readResponsibilityProfile(const Statement& statement)
{
    ResponsibilityProfileRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.createdAt = fromEpochSeconds(statement.columnInt64(3));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

} // namespace

core::Result<std::vector<ResponsibilityDependencyRecord>>
ResponsibilityRepository::listDependencies(const std::string& responsibilityId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kResponsibilityDependencyColumns
        + " FROM responsibility_dependencies WHERE prerequisite_id = ? OR dependent_id = ? "
          "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(responsibilityId)(responsibilityId);
    if (!binder.ok()) {
        return binder.error();
    }
    std::vector<ResponsibilityDependencyRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityDependency(statement.value()));
    }
    return records;
}

core::Result<ResponsibilityDependencyRecord>
ResponsibilityRepository::addDependency(ResponsibilityDependencyRecord record)
{
    if (record.prerequisiteId == record.dependentId) {
        return core::makeError(core::ErrorCode::Validation, "a responsibility cannot depend on itself",
                               "responsibility_dependencies");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_dependencies"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_dependencies(id, prerequisite_id, dependent_id, dependency_type, "
        "minimum_lag_seconds, maximum_lag_seconds, hard, created_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.prerequisiteId)(record.dependentId)(record.dependencyType)
        (record.minimumLagSeconds)(record.maximumLagSeconds)(record.hard)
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

core::Status ResponsibilityRepository::removeDependency(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibility_dependencies WHERE id = ?");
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
    return requireChanged(*connection_, "responsibility dependency", id);
}

core::Result<std::vector<ResponsibilityComponentRecord>>
ResponsibilityRepository::listComponents(const std::string& responsibilityId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kResponsibilityComponentColumns
        + " FROM responsibility_components WHERE responsibility_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, responsibilityId); !bound) {
        return bound.error();
    }
    std::vector<ResponsibilityComponentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityComponent(statement.value()));
    }
    return records;
}

core::Result<ResponsibilityComponentRecord>
ResponsibilityRepository::upsertComponent(ResponsibilityComponentRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "component name must not be empty",
                               "responsibility_components");
    }
    if (record.weight < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "component weight must not be negative",
                               "responsibility_components");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_components"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_components(id, responsibility_id, name, weight, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(responsibility_id, name) DO UPDATE SET weight = excluded.weight, "
        "updated_at = excluded.updated_at RETURNING id, created_at");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.name)(record.weight)
        (toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "upsert returned no row",
                               "responsibility_components");
    }
    record.id = statement.value().columnText(0);
    record.createdAt = fromEpochSeconds(statement.value().columnInt64(1));
    return record;
}

core::Status ResponsibilityRepository::removeComponent(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibility_components WHERE id = ?");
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
    return requireChanged(*connection_, "responsibility component", id);
}

core::Result<std::vector<ResponsibilityNoteRecord>>
ResponsibilityRepository::listNotes(const std::string& responsibilityId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kResponsibilityNoteColumns
        + " FROM responsibility_notes WHERE responsibility_id = ? AND deleted_at IS NULL "
          "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, responsibilityId); !bound) {
        return bound.error();
    }
    std::vector<ResponsibilityNoteRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityNote(statement.value()));
    }
    return records;
}

core::Result<ResponsibilityNoteRecord> ResponsibilityRepository::addNote(ResponsibilityNoteRecord record)
{
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_notes"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_notes(id, responsibility_id, body, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.body)(toEpochSeconds(record.createdAt))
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

core::Status ResponsibilityRepository::updateNote(ResponsibilityNoteRecord record)
{
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE responsibility_notes SET body = ?, updated_at = ? WHERE id = ? AND deleted_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.body)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "responsibility note", record.id);
}

core::Status ResponsibilityRepository::removeNote(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE responsibility_notes SET deleted_at = ?, updated_at = ? WHERE id = ? AND deleted_at IS NULL");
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
    return requireChanged(*connection_, "responsibility note", id);
}

core::Result<std::vector<ResponsibilityProfileRecord>>
ResponsibilityRepository::listProfiles(const std::string& responsibilityId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kResponsibilityProfileColumns
        + " FROM responsibility_profiles WHERE responsibility_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, responsibilityId); !bound) {
        return bound.error();
    }
    std::vector<ResponsibilityProfileRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResponsibilityProfile(statement.value()));
    }
    return records;
}

core::Result<ResponsibilityProfileRecord>
ResponsibilityRepository::upsertProfile(ResponsibilityProfileRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "profile name must not be empty",
                               "responsibility_profiles");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_profiles"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_profiles(id, responsibility_id, name, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?) "
        "ON CONFLICT(responsibility_id, name) DO UPDATE SET updated_at = excluded.updated_at "
        "RETURNING id, created_at");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.responsibilityId)(record.name)(toEpochSeconds(record.createdAt))
        (toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "upsert returned no row",
                               "responsibility_profiles");
    }
    record.id = statement.value().columnText(0);
    record.createdAt = fromEpochSeconds(statement.value().columnInt64(1));
    return record;
}

core::Result<ResponsibilityProfileVersionRecord>
ResponsibilityRepository::addProfileVersion(ResponsibilityProfileVersionRecord record)
{
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "responsibility_profile_versions"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO responsibility_profile_versions(id, profile_id, version, payload, created_at) "
        "VALUES(?, ?, CASE WHEN ? > 0 THEN ? ELSE COALESCE((SELECT MAX(version) FROM "
        "responsibility_profile_versions WHERE profile_id = ?), 0) + 1 END, ?, ?) RETURNING version");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.profileId)(record.version)(record.version)(record.profileId)(record.payload)
        (toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "insert returned no row",
                               "responsibility_profile_versions");
    }
    record.version = statement.value().columnInt64(0);
    return record;
}

core::Result<std::vector<ResponsibilityProfileVersionRecord>>
ResponsibilityRepository::listProfileVersions(const std::string& profileId) const
{
    auto statement = connection_->prepare(
        "SELECT id, profile_id, version, payload, created_at FROM responsibility_profile_versions "
        "WHERE profile_id = ? ORDER BY version");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, profileId); !bound) {
        return bound.error();
    }
    std::vector<ResponsibilityProfileVersionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        ResponsibilityProfileVersionRecord record;
        record.id = statement.value().columnText(0);
        record.profileId = statement.value().columnText(1);
        record.version = statement.value().columnInt64(2);
        record.payload = statement.value().columnText(3);
        record.createdAt = fromEpochSeconds(statement.value().columnInt64(4));
        records.push_back(std::move(record));
    }
    return records;
}

core::Status ResponsibilityRepository::removeProfile(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM responsibility_profiles WHERE id = ?");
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
    return requireChanged(*connection_, "responsibility profile", id);
}

// ---------------------------------------------------------------------------
// AssessmentRepository: components and attempts owned by one assessment
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kAssessmentComponentColumns =
    "id, assessment_id, name, points_possible, weight, created_at";

AssessmentComponentRecord readAssessmentComponent(const Statement& statement)
{
    AssessmentComponentRecord record;
    record.id = statement.columnText(0);
    record.assessmentId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.pointsPossible = statement.columnDouble(3);
    record.weight = statement.columnDouble(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

constexpr const char* kAssessmentAttemptColumns =
    "id, assessment_id, attempt_number, started_at, completed_at, score, status, created_at";

AssessmentAttemptRecord readAssessmentAttempt(const Statement& statement)
{
    AssessmentAttemptRecord record;
    record.id = statement.columnText(0);
    record.assessmentId = statement.columnText(1);
    record.attemptNumber = statement.columnInt64(2);
    record.startedAt = optionalInstant(statement.columnInt64Optional(3));
    record.completedAt = optionalInstant(statement.columnInt64Optional(4));
    record.score = optionalDouble(statement, 5);
    record.status = statement.columnText(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    return record;
}

} // namespace

core::Result<std::vector<AssessmentComponentRecord>>
AssessmentRepository::listComponents(const std::string& assessmentId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kAssessmentComponentColumns
        + " FROM assessment_components WHERE assessment_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, assessmentId); !bound) {
        return bound.error();
    }
    std::vector<AssessmentComponentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAssessmentComponent(statement.value()));
    }
    return records;
}

core::Result<AssessmentComponentRecord>
AssessmentRepository::addComponent(AssessmentComponentRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "component name must not be empty",
                               "assessment_components");
    }
    if (record.pointsPossible < 0.0 || record.weight < 0.0) {
        return core::makeError(core::ErrorCode::Validation,
                               "points possible and weight must not be negative",
                               "assessment_components");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "assessment_components"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO assessment_components(id, assessment_id, name, points_possible, weight, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.assessmentId)(record.name)(record.pointsPossible)(record.weight)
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

core::Status AssessmentRepository::removeComponent(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM assessment_components WHERE id = ?");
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
    return requireChanged(*connection_, "assessment component", id);
}

core::Result<std::vector<AssessmentAttemptRecord>>
AssessmentRepository::listAttempts(const std::string& assessmentId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kAssessmentAttemptColumns
        + " FROM assessment_attempts WHERE assessment_id = ? ORDER BY attempt_number");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, assessmentId); !bound) {
        return bound.error();
    }
    std::vector<AssessmentAttemptRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAssessmentAttempt(statement.value()));
    }
    return records;
}

core::Result<AssessmentAttemptRecord> AssessmentRepository::addAttempt(AssessmentAttemptRecord record)
{
    if (record.attemptNumber <= 0) {
        return core::makeError(core::ErrorCode::Validation, "attempt number must be positive",
                               "assessment_attempts");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "assessment_attempts"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO assessment_attempts(id, assessment_id, attempt_number, started_at, completed_at, "
        "score, status, created_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.assessmentId)(record.attemptNumber)(record.startedAt)(record.completedAt)
        (record.score)(record.status)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Status AssessmentRepository::updateAttempt(AssessmentAttemptRecord record)
{
    auto statement = connection_->prepare(
        "UPDATE assessment_attempts SET started_at = ?, completed_at = ?, score = ?, status = ? "
        "WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.startedAt)(record.completedAt)(record.score)(record.status)(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "assessment attempt", record.id);
}

core::Status AssessmentRepository::removeAttempt(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM assessment_attempts WHERE id = ?");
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
    return requireChanged(*connection_, "assessment attempt", id);
}

// ---------------------------------------------------------------------------
// CalendarEventRepository: recurrence owned by one event
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kRecurrenceRuleColumns =
    "id, event_id, frequency, interval_count, by_day, occurrence_count, until_at, time_zone, "
    "created_at, updated_at";

RecurrenceRuleRecord readRecurrenceRule(const Statement& statement)
{
    RecurrenceRuleRecord record;
    record.id = statement.columnText(0);
    record.eventId = statement.columnText(1);
    record.frequency = statement.columnText(2);
    record.intervalCount = statement.columnInt64(3);
    record.byDay = statement.columnText(4);
    record.occurrenceCount = statement.columnInt64Optional(5);
    record.untilAt = optionalInstant(statement.columnInt64Optional(6));
    record.timeZone = statement.columnText(7);
    record.createdAt = fromEpochSeconds(statement.columnInt64(8));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(9));
    return record;
}

constexpr const char* kRecurrenceExceptionColumns =
    "id, rule_id, original_start, action, new_start, new_end";

RecurrenceExceptionRecord readRecurrenceException(const Statement& statement)
{
    RecurrenceExceptionRecord record;
    record.id = statement.columnText(0);
    record.ruleId = statement.columnText(1);
    record.originalStart = fromEpochSeconds(statement.columnInt64(2));
    record.action = statement.columnText(3);
    record.newStart = optionalInstant(statement.columnInt64Optional(4));
    record.newEnd = optionalInstant(statement.columnInt64Optional(5));
    return record;
}

} // namespace

core::Result<RecurrenceRuleRecord>
CalendarEventRepository::addRecurrenceRule(RecurrenceRuleRecord record)
{
    if (record.frequency != "daily" && record.frequency != "weekly" && record.frequency != "monthly"
        && record.frequency != "yearly") {
        return core::makeError(core::ErrorCode::Validation,
                               "frequency must be daily, weekly, monthly or yearly", "recurrence_rules");
    }
    if (record.intervalCount <= 0) {
        return core::makeError(core::ErrorCode::Validation, "interval must be positive",
                               "recurrence_rules");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "recurrence_rules"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO recurrence_rules(id, event_id, frequency, interval_count, by_day, occurrence_count, "
        "until_at, time_zone, created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.eventId)(record.frequency)(record.intervalCount)(record.byDay)
        (record.occurrenceCount)(record.untilAt)(record.timeZone)(toEpochSeconds(record.createdAt))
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

core::Result<std::vector<RecurrenceRuleRecord>>
CalendarEventRepository::listRecurrenceRules(const std::string& eventId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kRecurrenceRuleColumns
        + " FROM recurrence_rules WHERE event_id = ? ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, eventId); !bound) {
        return bound.error();
    }
    std::vector<RecurrenceRuleRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readRecurrenceRule(statement.value()));
    }
    return records;
}

core::Status CalendarEventRepository::removeRecurrenceRule(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM recurrence_rules WHERE id = ?");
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
    return requireChanged(*connection_, "recurrence rule", id);
}

core::Result<RecurrenceExceptionRecord>
CalendarEventRepository::addRecurrenceException(RecurrenceExceptionRecord record)
{
    if (record.action != "cancelled" && record.action != "moved") {
        return core::makeError(core::ErrorCode::Validation, "action must be cancelled or moved",
                               "recurrence_exceptions");
    }
    if (record.action == "moved" && !record.newStart) {
        return core::makeError(core::ErrorCode::Validation, "a moved exception needs a new start",
                               "recurrence_exceptions");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "recurrence_exceptions"); !valid) {
        return valid.error();
    }
    auto statement = connection_->prepare(
        "INSERT INTO recurrence_exceptions(id, rule_id, original_start, action, new_start, new_end) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.ruleId)(toEpochSeconds(record.originalStart))(record.action)
        (record.newStart)(record.newEnd);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<RecurrenceExceptionRecord>>
CalendarEventRepository::listRecurrenceExceptions(const std::string& ruleId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kRecurrenceExceptionColumns
        + " FROM recurrence_exceptions WHERE rule_id = ? ORDER BY original_start");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, ruleId); !bound) {
        return bound.error();
    }
    std::vector<RecurrenceExceptionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readRecurrenceException(statement.value()));
    }
    return records;
}

core::Status CalendarEventRepository::removeRecurrenceException(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM recurrence_exceptions WHERE id = ?");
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
    return requireChanged(*connection_, "recurrence exception", id);
}
} // namespace equilorien::persistence
