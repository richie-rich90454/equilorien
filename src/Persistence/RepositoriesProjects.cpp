#include "Persistence/Repositories.h"

#include "Persistence/RepositorySupport.h"

namespace equilorien::persistence {

using namespace detail;

// ---------------------------------------------------------------------------
// ProjectRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kProjectColumns =
    "id, name, description, status, owner_id, start_date, target_date, created_at, updated_at, archived_at";

ProjectRecord readProject(const Statement& statement)
{
    ProjectRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.description = statement.columnText(2);
    record.status = statement.columnText(3);
    record.ownerId = statement.columnText(4);
    record.startDate = optionalInstant(statement.columnInt64Optional(5));
    record.targetDate = optionalInstant(statement.columnInt64Optional(6));
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    record.archivedAt = optionalInstant(statement.columnInt64Optional(9));
    return record;
}

} // namespace

core::Result<ProjectRecord> ProjectRepository::insert(ProjectRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "project name must not be empty", "projects");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "projects"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO projects(id, name, description, status, owner_id, start_date, target_date, "
        "created_at, updated_at, archived_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.description)(record.status)(record.ownerId)(record.startDate)
        (record.targetDate)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt))
        (record.archivedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<ProjectRecord>> ProjectRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kProjectColumns
                                          + " FROM projects WHERE id = ?");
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
        return std::optional<ProjectRecord>{};
    }
    return std::optional<ProjectRecord>{readProject(statement.value())};
}

core::Result<std::vector<ProjectRecord>> ProjectRepository::list(const std::string& statusFilter,
                                                                 bool includeArchived) const
{
    const bool filtered = !statusFilter.empty();
    std::string sql = std::string("SELECT ") + kProjectColumns + " FROM projects WHERE 1 = 1";
    if (!includeArchived) {
        sql += " AND archived_at IS NULL";
    }
    if (filtered) {
        sql += " AND status = ?";
    }
    sql += " ORDER BY created_at, id";
    auto statement = connection_->prepare(sql);
    if (!statement) {
        return statement.error();
    }
    if (filtered) {
        if (core::Status bound = statement.value().bind(1, statusFilter); !bound) {
            return bound.error();
        }
    }
    std::vector<ProjectRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readProject(statement.value()));
    }
    return records;
}

core::Status ProjectRepository::update(ProjectRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "project name must not be empty", "projects");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE projects SET name = ?, description = ?, status = ?, owner_id = ?, start_date = ?, "
        "target_date = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.description)(record.status)(record.ownerId)(record.startDate)
        (record.targetDate)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "project", record.id);
}

core::Status ProjectRepository::archive(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE projects SET archived_at = ?, updated_at = ? WHERE id = ? AND archived_at IS NULL");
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
    return requireChanged(*connection_, "project", id);
}

core::Status ProjectRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM projects WHERE id = ?");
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
    return requireChanged(*connection_, "project", id);
}

// ---------------------------------------------------------------------------
// MilestoneRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kMilestoneColumns = "id, project_id, name, due_at, status, created_at, updated_at";

MilestoneRecord readMilestone(const Statement& statement)
{
    MilestoneRecord record;
    record.id = statement.columnText(0);
    record.projectId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.dueAt = optionalInstant(statement.columnInt64Optional(3));
    record.status = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

} // namespace

core::Result<MilestoneRecord> MilestoneRepository::insert(MilestoneRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "milestone name must not be empty",
                               "milestones");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "milestones"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO milestones(id, project_id, name, due_at, status, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.projectId)(record.name)(record.dueAt)(record.status)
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

core::Result<std::optional<MilestoneRecord>> MilestoneRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kMilestoneColumns
                                          + " FROM milestones WHERE id = ?");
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
        return std::optional<MilestoneRecord>{};
    }
    return std::optional<MilestoneRecord>{readMilestone(statement.value())};
}

core::Result<std::vector<MilestoneRecord>>
MilestoneRepository::listByProject(const std::string& projectId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kMilestoneColumns
        + " FROM milestones WHERE project_id = ? ORDER BY due_at IS NULL, due_at, created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, projectId); !bound) {
        return bound.error();
    }
    std::vector<MilestoneRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readMilestone(statement.value()));
    }
    return records;
}

core::Status MilestoneRepository::update(MilestoneRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "milestone name must not be empty",
                               "milestones");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE milestones SET name = ?, due_at = ?, status = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.dueAt)(record.status)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "milestone", record.id);
}

core::Status MilestoneRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM milestones WHERE id = ?");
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
    return requireChanged(*connection_, "milestone", id);
}

// ---------------------------------------------------------------------------
// DeliverableRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kDeliverableColumns =
    "id, project_id, milestone_id, name, status, due_at, created_at, updated_at";

DeliverableRecord readDeliverable(const Statement& statement)
{
    DeliverableRecord record;
    record.id = statement.columnText(0);
    record.projectId = statement.columnText(1);
    record.milestoneId = statement.columnTextOptional(2);
    record.name = statement.columnText(3);
    record.status = statement.columnText(4);
    record.dueAt = optionalInstant(statement.columnInt64Optional(5));
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(7));
    return record;
}

} // namespace

core::Result<DeliverableRecord> DeliverableRepository::insert(DeliverableRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "deliverable name must not be empty",
                               "deliverables");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "deliverables"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO deliverables(id, project_id, milestone_id, name, status, due_at, created_at, "
        "updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.projectId)(record.milestoneId)(record.name)(record.status)(record.dueAt)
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

core::Result<std::optional<DeliverableRecord>> DeliverableRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDeliverableColumns
                                          + " FROM deliverables WHERE id = ?");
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
        return std::optional<DeliverableRecord>{};
    }
    return std::optional<DeliverableRecord>{readDeliverable(statement.value())};
}

core::Result<std::vector<DeliverableRecord>>
DeliverableRepository::listByProject(const std::string& projectId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kDeliverableColumns
        + " FROM deliverables WHERE project_id = ? ORDER BY due_at IS NULL, due_at, created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, projectId); !bound) {
        return bound.error();
    }
    std::vector<DeliverableRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDeliverable(statement.value()));
    }
    return records;
}

core::Status DeliverableRepository::update(DeliverableRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "deliverable name must not be empty",
                               "deliverables");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE deliverables SET milestone_id = ?, name = ?, status = ?, due_at = ?, updated_at = ? "
        "WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.milestoneId)(record.name)(record.status)(record.dueAt)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "deliverable", record.id);
}

core::Status DeliverableRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM deliverables WHERE id = ?");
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
    return requireChanged(*connection_, "deliverable", id);
}

// ---------------------------------------------------------------------------
// AcceptanceCriterionRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kAcceptanceCriterionColumns =
    "id, deliverable_id, description, satisfied, created_at, updated_at";

AcceptanceCriterionRecord readAcceptanceCriterion(const Statement& statement)
{
    AcceptanceCriterionRecord record;
    record.id = statement.columnText(0);
    record.deliverableId = statement.columnText(1);
    record.description = statement.columnText(2);
    record.satisfied = statement.columnInt64(3) != 0;
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<AcceptanceCriterionRecord>
AcceptanceCriterionRepository::insert(AcceptanceCriterionRecord record)
{
    if (record.description.empty()) {
        return core::makeError(core::ErrorCode::Validation, "criterion description must not be empty",
                               "acceptance_criteria");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "acceptance_criteria"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO acceptance_criteria(id, deliverable_id, description, satisfied, created_at, "
        "updated_at) VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.deliverableId)(record.description)(record.satisfied)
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

core::Result<std::vector<AcceptanceCriterionRecord>>
AcceptanceCriterionRepository::listForDeliverable(const std::string& deliverableId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kAcceptanceCriterionColumns
        + " FROM acceptance_criteria WHERE deliverable_id = ? ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, deliverableId); !bound) {
        return bound.error();
    }
    std::vector<AcceptanceCriterionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAcceptanceCriterion(statement.value()));
    }
    return records;
}

core::Status AcceptanceCriterionRepository::update(AcceptanceCriterionRecord record)
{
    if (record.description.empty()) {
        return core::makeError(core::ErrorCode::Validation, "criterion description must not be empty",
                               "acceptance_criteria");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE acceptance_criteria SET description = ?, satisfied = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.description)(record.satisfied)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "acceptance criterion", record.id);
}

core::Status AcceptanceCriterionRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM acceptance_criteria WHERE id = ?");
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
    return requireChanged(*connection_, "acceptance criterion", id);
}

} // namespace equilorien::persistence
