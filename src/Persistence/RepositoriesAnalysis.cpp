#include "Persistence/Repositories.h"

#include "Persistence/RepositorySupport.h"

namespace equilorien::persistence {

using namespace detail;

// ---------------------------------------------------------------------------
// MetricDefinitionRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kMetricDefinitionColumns =
    "id, metric_key, name, unit, direction, description, created_at, updated_at";

MetricDefinitionRecord readMetricDefinition(const Statement& statement)
{
    MetricDefinitionRecord record;
    record.id = statement.columnText(0);
    record.metricKey = statement.columnText(1);
    record.name = statement.columnText(2);
    record.unit = statement.columnText(3);
    record.direction = statement.columnText(4);
    record.description = statement.columnText(5);
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(7));
    return record;
}

} // namespace

core::Result<MetricDefinitionRecord> MetricDefinitionRepository::insert(MetricDefinitionRecord record)
{
    if (record.metricKey.empty() || record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "metric key and name must not be empty",
                               "metric_definitions");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "metric_definitions"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO metric_definitions(id, metric_key, name, unit, direction, description, "
        "created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.metricKey)(record.name)(record.unit)(record.direction)
        (record.description)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<MetricDefinitionRecord>>
MetricDefinitionRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kMetricDefinitionColumns
                                          + " FROM metric_definitions WHERE id = ?");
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
        return std::optional<MetricDefinitionRecord>{};
    }
    return std::optional<MetricDefinitionRecord>{readMetricDefinition(statement.value())};
}

core::Result<std::optional<MetricDefinitionRecord>>
MetricDefinitionRepository::findByKey(const std::string& metricKey) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kMetricDefinitionColumns
                                          + " FROM metric_definitions WHERE metric_key = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, metricKey); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<MetricDefinitionRecord>{};
    }
    return std::optional<MetricDefinitionRecord>{readMetricDefinition(statement.value())};
}

core::Result<std::vector<MetricDefinitionRecord>> MetricDefinitionRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kMetricDefinitionColumns
                                          + " FROM metric_definitions ORDER BY metric_key, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<MetricDefinitionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readMetricDefinition(statement.value()));
    }
    return records;
}

core::Status MetricDefinitionRepository::update(MetricDefinitionRecord record)
{
    if (record.metricKey.empty() || record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "metric key and name must not be empty",
                               "metric_definitions");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE metric_definitions SET metric_key = ?, name = ?, unit = ?, direction = ?, "
        "description = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.metricKey)(record.name)(record.unit)(record.direction)(record.description)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "metric definition", record.id);
}

core::Status MetricDefinitionRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM metric_definitions WHERE id = ?");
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
    return requireChanged(*connection_, "metric definition", id);
}

// ---------------------------------------------------------------------------
// ModelCatalogRepository
// ---------------------------------------------------------------------------
namespace {

// The three tables are structurally identical, so the kind only selects a
// constant table name (never a caller value).
const char* modelTable(ModelKind kind)
{
    switch (kind) {
    case ModelKind::Duration:
        return "duration_models";
    case ModelKind::Consequence:
        return "consequence_models";
    case ModelKind::Recovery:
        return "recovery_models";
    }
    return "duration_models";
}

constexpr const char* kModelDefinitionColumns =
    "id, model_key, name, description, formula, created_at, updated_at";

ModelDefinitionRecord readModelDefinition(const Statement& statement)
{
    ModelDefinitionRecord record;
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

core::Result<ModelDefinitionRecord> ModelCatalogRepository::insert(ModelKind kind,
                                                                   ModelDefinitionRecord record)
{
    if (record.modelKey.empty() || record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "model key and name must not be empty",
                               modelTable(kind));
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, modelTable(kind)); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        std::string("INSERT INTO ") + modelTable(kind)
        + "(id, model_key, name, description, formula, created_at, updated_at) "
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

core::Result<std::optional<ModelDefinitionRecord>> ModelCatalogRepository::get(
    ModelKind kind, const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kModelDefinitionColumns
                                          + " FROM " + modelTable(kind) + " WHERE id = ?");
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
        return std::optional<ModelDefinitionRecord>{};
    }
    return std::optional<ModelDefinitionRecord>{readModelDefinition(statement.value())};
}

core::Result<std::optional<ModelDefinitionRecord>> ModelCatalogRepository::findByKey(
    ModelKind kind, const std::string& modelKey) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kModelDefinitionColumns
                                          + " FROM " + modelTable(kind) + " WHERE model_key = ?");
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
        return std::optional<ModelDefinitionRecord>{};
    }
    return std::optional<ModelDefinitionRecord>{readModelDefinition(statement.value())};
}

core::Result<std::vector<ModelDefinitionRecord>> ModelCatalogRepository::list(ModelKind kind) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kModelDefinitionColumns + " FROM "
                                          + modelTable(kind) + " ORDER BY model_key, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ModelDefinitionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readModelDefinition(statement.value()));
    }
    return records;
}

core::Status ModelCatalogRepository::update(ModelKind kind, ModelDefinitionRecord record)
{
    if (record.modelKey.empty() || record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "model key and name must not be empty",
                               modelTable(kind));
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        std::string("UPDATE ") + modelTable(kind)
        + " SET model_key = ?, name = ?, description = ?, formula = ?, updated_at = ? WHERE id = ?");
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
    return requireChanged(*connection_, "model definition", record.id);
}

core::Status ModelCatalogRepository::remove(ModelKind kind, const std::string& id)
{
    auto statement =
        connection_->prepare(std::string("DELETE FROM ") + modelTable(kind) + " WHERE id = ?");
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
    return requireChanged(*connection_, "model definition", id);
}

// ---------------------------------------------------------------------------
// DecisionPreferenceRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kDecisionPreferenceColumns =
    "id, name, description, weight, created_at, updated_at";

DecisionPreferenceRecord readDecisionPreference(const Statement& statement)
{
    DecisionPreferenceRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.description = statement.columnText(2);
    record.weight = statement.columnDouble(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<DecisionPreferenceRecord>
DecisionPreferenceRepository::insert(DecisionPreferenceRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "preference name must not be empty",
                               "decision_preferences");
    }
    if (record.weight < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "preference weight must not be negative",
                               "decision_preferences");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "decision_preferences"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO decision_preferences(id, name, description, weight, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.description)(record.weight)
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

core::Result<std::optional<DecisionPreferenceRecord>>
DecisionPreferenceRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionPreferenceColumns
                                          + " FROM decision_preferences WHERE id = ?");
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
        return std::optional<DecisionPreferenceRecord>{};
    }
    return std::optional<DecisionPreferenceRecord>{readDecisionPreference(statement.value())};
}

core::Result<std::optional<DecisionPreferenceRecord>>
DecisionPreferenceRepository::findByName(const std::string& name) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionPreferenceColumns
                                          + " FROM decision_preferences WHERE name = ?");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, name); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<DecisionPreferenceRecord>{};
    }
    return std::optional<DecisionPreferenceRecord>{readDecisionPreference(statement.value())};
}

core::Result<std::vector<DecisionPreferenceRecord>> DecisionPreferenceRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionPreferenceColumns
                                          + " FROM decision_preferences ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<DecisionPreferenceRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDecisionPreference(statement.value()));
    }
    return records;
}

core::Status DecisionPreferenceRepository::update(DecisionPreferenceRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "preference name must not be empty",
                               "decision_preferences");
    }
    if (record.weight < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "preference weight must not be negative",
                               "decision_preferences");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE decision_preferences SET name = ?, description = ?, weight = ?, updated_at = ? "
        "WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.description)(record.weight)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "decision preference", record.id);
}

core::Status DecisionPreferenceRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM decision_preferences WHERE id = ?");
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
    return requireChanged(*connection_, "decision preference", id);
}

// ---------------------------------------------------------------------------
// ResourceBudgetRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kResourceBudgetColumns =
    "id, name, resource_kind, total_amount, unit, period_start, period_end, created_at, updated_at";

ResourceBudgetRecord readResourceBudget(const Statement& statement)
{
    ResourceBudgetRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.resourceKind = statement.columnText(2);
    record.totalAmount = statement.columnDouble(3);
    record.unit = statement.columnText(4);
    record.periodStart = optionalInstant(statement.columnInt64Optional(5));
    record.periodEnd = optionalInstant(statement.columnInt64Optional(6));
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    return record;
}

} // namespace

core::Result<ResourceBudgetRecord> ResourceBudgetRepository::insert(ResourceBudgetRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "budget name must not be empty",
                               "resource_budgets");
    }
    if (record.totalAmount < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "budget amount must not be negative",
                               "resource_budgets");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "resource_budgets"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO resource_budgets(id, name, resource_kind, total_amount, unit, period_start, "
        "period_end, created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.resourceKind)(record.totalAmount)(record.unit)
        (record.periodStart)(record.periodEnd)(toEpochSeconds(record.createdAt))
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

core::Result<std::optional<ResourceBudgetRecord>> ResourceBudgetRepository::get(
    const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceBudgetColumns
                                          + " FROM resource_budgets WHERE id = ?");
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
        return std::optional<ResourceBudgetRecord>{};
    }
    return std::optional<ResourceBudgetRecord>{readResourceBudget(statement.value())};
}

core::Result<std::vector<ResourceBudgetRecord>> ResourceBudgetRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kResourceBudgetColumns
                                          + " FROM resource_budgets ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<ResourceBudgetRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readResourceBudget(statement.value()));
    }
    return records;
}

core::Status ResourceBudgetRepository::update(ResourceBudgetRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "budget name must not be empty",
                               "resource_budgets");
    }
    if (record.totalAmount < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "budget amount must not be negative",
                               "resource_budgets");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE resource_budgets SET name = ?, resource_kind = ?, total_amount = ?, unit = ?, "
        "period_start = ?, period_end = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.resourceKind)(record.totalAmount)(record.unit)(record.periodStart)
        (record.periodEnd)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "resource budget", record.id);
}

core::Status ResourceBudgetRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM resource_budgets WHERE id = ?");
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
    return requireChanged(*connection_, "resource budget", id);
}

// ---------------------------------------------------------------------------
// AllocationRunRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kAllocationRunColumns =
    "id, name, status, solver_status, created_at, updated_at, completed_at";

AllocationRunRecord readAllocationRun(const Statement& statement)
{
    AllocationRunRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.status = statement.columnText(2);
    record.solverStatus = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    record.completedAt = optionalInstant(statement.columnInt64Optional(6));
    return record;
}

constexpr const char* kAllocationEntryColumns =
    "id, run_id, responsibility_id, budget_id, allocated_amount, unit, created_at";

AllocationEntryRecord readAllocationEntry(const Statement& statement)
{
    AllocationEntryRecord record;
    record.id = statement.columnText(0);
    record.runId = statement.columnText(1);
    record.responsibilityId = statement.columnTextOptional(2);
    record.budgetId = statement.columnTextOptional(3);
    record.allocatedAmount = statement.columnDouble(4);
    record.unit = statement.columnText(5);
    record.createdAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

constexpr const char* kAllocationAlternativeColumns =
    "id, run_id, label, description, score, created_at";

AllocationAlternativeRecord readAllocationAlternative(const Statement& statement)
{
    AllocationAlternativeRecord record;
    record.id = statement.columnText(0);
    record.runId = statement.columnText(1);
    record.label = statement.columnText(2);
    record.description = statement.columnText(3);
    record.score = optionalDouble(statement, 4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<AllocationRunRecord> AllocationRunRepository::insert(AllocationRunRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "allocation run name must not be empty",
                               "allocation_runs");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "allocation_runs"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO allocation_runs(id, name, status, solver_status, created_at, updated_at, "
        "completed_at) VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(record.status)(record.solverStatus)
        (toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt))(record.completedAt);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<AllocationRunRecord>> AllocationRunRepository::get(
    const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAllocationRunColumns
                                          + " FROM allocation_runs WHERE id = ?");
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
        return std::optional<AllocationRunRecord>{};
    }
    return std::optional<AllocationRunRecord>{readAllocationRun(statement.value())};
}

core::Result<std::vector<AllocationRunRecord>> AllocationRunRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAllocationRunColumns
                                          + " FROM allocation_runs ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<AllocationRunRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAllocationRun(statement.value()));
    }
    return records;
}

core::Status AllocationRunRepository::update(AllocationRunRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "allocation run name must not be empty",
                               "allocation_runs");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE allocation_runs SET name = ?, status = ?, solver_status = ?, updated_at = ?, "
        "completed_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.status)(record.solverStatus)(toEpochSeconds(record.updatedAt))
        (record.completedAt)(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "allocation run", record.id);
}

core::Status AllocationRunRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM allocation_runs WHERE id = ?");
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
    return requireChanged(*connection_, "allocation run", id);
}

core::Result<AllocationEntryRecord> AllocationRunRepository::addEntry(AllocationEntryRecord record)
{
    if (record.allocatedAmount < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "allocated amount must not be negative",
                               "allocation_entries");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "allocation_entries"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO allocation_entries(id, run_id, responsibility_id, budget_id, allocated_amount, "
        "unit, created_at) VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.runId)(record.responsibilityId)(record.budgetId)(record.allocatedAmount)
        (record.unit)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<AllocationEntryRecord>> AllocationRunRepository::listEntries(
    const std::string& runId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAllocationEntryColumns
                                          + " FROM allocation_entries WHERE run_id = ? "
                                            "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, runId); !bound) {
        return bound.error();
    }
    std::vector<AllocationEntryRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAllocationEntry(statement.value()));
    }
    return records;
}

core::Status AllocationRunRepository::removeEntry(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM allocation_entries WHERE id = ?");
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
    return requireChanged(*connection_, "allocation entry", id);
}

core::Result<AllocationAlternativeRecord> AllocationRunRepository::addAlternative(
    AllocationAlternativeRecord record)
{
    if (record.label.empty()) {
        return core::makeError(core::ErrorCode::Validation, "alternative label must not be empty",
                               "allocation_alternatives");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "allocation_alternatives"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO allocation_alternatives(id, run_id, label, description, score, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.runId)(record.label)(record.description)(record.score)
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

core::Result<std::vector<AllocationAlternativeRecord>> AllocationRunRepository::listAlternatives(
    const std::string& runId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAllocationAlternativeColumns
                                          + " FROM allocation_alternatives WHERE run_id = ? "
                                            "ORDER BY label, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, runId); !bound) {
        return bound.error();
    }
    std::vector<AllocationAlternativeRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAllocationAlternative(statement.value()));
    }
    return records;
}

core::Status AllocationRunRepository::removeAlternative(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM allocation_alternatives WHERE id = ?");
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
    return requireChanged(*connection_, "allocation alternative", id);
}

// ---------------------------------------------------------------------------
// CalibrationModelRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kCalibrationModelColumns =
    "id, model_key, name, description, parameters, created_at, updated_at";

CalibrationModelRecord readCalibrationModel(const Statement& statement)
{
    CalibrationModelRecord record;
    record.id = statement.columnText(0);
    record.modelKey = statement.columnText(1);
    record.name = statement.columnText(2);
    record.description = statement.columnText(3);
    record.parameters = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

} // namespace

core::Result<CalibrationModelRecord> CalibrationModelRepository::insert(CalibrationModelRecord record)
{
    if (record.modelKey.empty() || record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "model key and name must not be empty",
                               "calibration_models");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "calibration_models"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO calibration_models(id, model_key, name, description, parameters, created_at, "
        "updated_at) VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.modelKey)(record.name)(record.description)(record.parameters)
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

core::Result<std::optional<CalibrationModelRecord>> CalibrationModelRepository::get(
    const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalibrationModelColumns
                                          + " FROM calibration_models WHERE id = ?");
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
        return std::optional<CalibrationModelRecord>{};
    }
    return std::optional<CalibrationModelRecord>{readCalibrationModel(statement.value())};
}

core::Result<std::optional<CalibrationModelRecord>> CalibrationModelRepository::findByKey(
    const std::string& modelKey) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalibrationModelColumns
                                          + " FROM calibration_models WHERE model_key = ?");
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
        return std::optional<CalibrationModelRecord>{};
    }
    return std::optional<CalibrationModelRecord>{readCalibrationModel(statement.value())};
}

core::Result<std::vector<CalibrationModelRecord>> CalibrationModelRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kCalibrationModelColumns
                                          + " FROM calibration_models ORDER BY model_key, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<CalibrationModelRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readCalibrationModel(statement.value()));
    }
    return records;
}

core::Status CalibrationModelRepository::update(CalibrationModelRecord record)
{
    if (record.modelKey.empty() || record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "model key and name must not be empty",
                               "calibration_models");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE calibration_models SET model_key = ?, name = ?, description = ?, parameters = ?, "
        "updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.modelKey)(record.name)(record.description)(record.parameters)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "calibration model", record.id);
}

core::Status CalibrationModelRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM calibration_models WHERE id = ?");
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
    return requireChanged(*connection_, "calibration model", id);
}

// ---------------------------------------------------------------------------
// ScenarioRepository: results and plan references owned by one scenario
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kScenarioResultColumns =
    "id, scenario_id, metric_key, metric_value, solver_status, created_at";

ScenarioResultRecord readScenarioResult(const Statement& statement)
{
    ScenarioResultRecord record;
    record.id = statement.columnText(0);
    record.scenarioId = statement.columnText(1);
    record.metricKey = statement.columnText(2);
    record.metricValue = optionalDouble(statement, 3);
    record.solverStatus = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

constexpr const char* kScenarioPlanReferenceColumns = "id, scenario_id, plan_id, role, created_at";

ScenarioPlanReferenceRecord readScenarioPlanReference(const Statement& statement)
{
    ScenarioPlanReferenceRecord record;
    record.id = statement.columnText(0);
    record.scenarioId = statement.columnText(1);
    record.planId = statement.columnText(2);
    record.role = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

} // namespace

core::Result<ScenarioResultRecord> ScenarioRepository::addResult(ScenarioResultRecord record)
{
    if (record.metricKey.empty()) {
        return core::makeError(core::ErrorCode::Validation, "result metric key must not be empty",
                               "scenario_results");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "scenario_results"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO scenario_results(id, scenario_id, metric_key, metric_value, solver_status, "
        "created_at) VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.scenarioId)(record.metricKey)(record.metricValue)(record.solverStatus)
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

core::Result<std::vector<ScenarioResultRecord>> ScenarioRepository::listResults(
    const std::string& scenarioId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kScenarioResultColumns
                                          + " FROM scenario_results WHERE scenario_id = ? "
                                            "ORDER BY metric_key, created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, scenarioId); !bound) {
        return bound.error();
    }
    std::vector<ScenarioResultRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readScenarioResult(statement.value()));
    }
    return records;
}

core::Status ScenarioRepository::removeResult(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM scenario_results WHERE id = ?");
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
    return requireChanged(*connection_, "scenario result", id);
}

core::Result<ScenarioPlanReferenceRecord> ScenarioRepository::addPlanReference(
    ScenarioPlanReferenceRecord record)
{
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "scenario_plan_references"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO scenario_plan_references(id, scenario_id, plan_id, role, created_at) "
        "VALUES(?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.scenarioId)(record.planId)(record.role)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<ScenarioPlanReferenceRecord>> ScenarioRepository::listPlanReferences(
    const std::string& scenarioId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kScenarioPlanReferenceColumns
                                          + " FROM scenario_plan_references WHERE scenario_id = ? "
                                            "ORDER BY role, created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, scenarioId); !bound) {
        return bound.error();
    }
    std::vector<ScenarioPlanReferenceRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readScenarioPlanReference(statement.value()));
    }
    return records;
}

core::Status ScenarioRepository::removePlanReference(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM scenario_plan_references WHERE id = ?");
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
    return requireChanged(*connection_, "scenario plan reference", id);
}

// ---------------------------------------------------------------------------
// DecisionRunRepository: assumptions
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kDecisionAssumptionColumns =
    "id, run_id, statement, confidence, created_at";

DecisionAssumptionRecord readDecisionAssumption(const Statement& statement)
{
    DecisionAssumptionRecord record;
    record.id = statement.columnText(0);
    record.runId = statement.columnText(1);
    record.statement = statement.columnText(2);
    record.confidence = statement.columnDouble(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    return record;
}

} // namespace

core::Result<DecisionAssumptionRecord> DecisionRunRepository::addAssumption(
    DecisionAssumptionRecord record)
{
    if (record.statement.empty()) {
        return core::makeError(core::ErrorCode::Validation, "assumption statement must not be empty",
                               "decision_assumptions");
    }
    if (record.confidence < 0.0 || record.confidence > 1.0) {
        return core::makeError(core::ErrorCode::Validation, "confidence must be within 0..1",
                               "decision_assumptions");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "decision_assumptions"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO decision_assumptions(id, run_id, statement, confidence, created_at) "
        "VALUES(?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.runId)(record.statement)(record.confidence)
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

core::Result<std::vector<DecisionAssumptionRecord>> DecisionRunRepository::listAssumptions(
    const std::string& runId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionAssumptionColumns
                                          + " FROM decision_assumptions WHERE run_id = ? "
                                            "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, runId); !bound) {
        return bound.error();
    }
    std::vector<DecisionAssumptionRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDecisionAssumption(statement.value()));
    }
    return records;
}

core::Status DecisionRunRepository::removeAssumption(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM decision_assumptions WHERE id = ?");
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
    return requireChanged(*connection_, "decision assumption", id);
}

// ---------------------------------------------------------------------------
// DecisionResultRepository: explanations
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kDecisionExplanationColumns =
    "id, result_id, factor, contribution, explanation, created_at";

DecisionExplanationRecord readDecisionExplanation(const Statement& statement)
{
    DecisionExplanationRecord record;
    record.id = statement.columnText(0);
    record.resultId = statement.columnText(1);
    record.factor = statement.columnText(2);
    record.contribution = statement.columnDouble(3);
    record.explanation = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<DecisionExplanationRecord> DecisionResultRepository::addExplanation(
    DecisionExplanationRecord record)
{
    if (record.factor.empty()) {
        return core::makeError(core::ErrorCode::Validation, "explanation factor must not be empty",
                               "decision_explanations");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "decision_explanations"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO decision_explanations(id, result_id, factor, contribution, explanation, "
        "created_at) VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.resultId)(record.factor)(record.contribution)(record.explanation)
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

core::Result<std::vector<DecisionExplanationRecord>> DecisionResultRepository::listExplanations(
    const std::string& resultId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kDecisionExplanationColumns
                                          + " FROM decision_explanations WHERE result_id = ? "
                                            "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, resultId); !bound) {
        return bound.error();
    }
    std::vector<DecisionExplanationRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readDecisionExplanation(statement.value()));
    }
    return records;
}

core::Status DecisionResultRepository::removeExplanation(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM decision_explanations WHERE id = ?");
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
    return requireChanged(*connection_, "decision explanation", id);
}

} // namespace equilorien::persistence
