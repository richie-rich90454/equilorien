#include "Persistence/Repositories.h"

#include "Persistence/RepositorySupport.h"

namespace equilorien::persistence {

using namespace detail;

// ---------------------------------------------------------------------------
// AcademicTermRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kAcademicTermColumns = "id, name, starts_on, ends_on, created_at, updated_at";

AcademicTermRecord readAcademicTerm(const Statement& statement)
{
    AcademicTermRecord record;
    record.id = statement.columnText(0);
    record.name = statement.columnText(1);
    record.startsOn = fromEpochSeconds(statement.columnInt64(2));
    record.endsOn = fromEpochSeconds(statement.columnInt64(3));
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<AcademicTermRecord> AcademicTermRepository::insert(AcademicTermRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "term name must not be empty",
                               "academic_terms");
    }
    if (record.endsOn < record.startsOn) {
        return core::makeError(core::ErrorCode::Validation, "term ends before it starts",
                               "academic_terms");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "academic_terms"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO academic_terms(id, name, starts_on, ends_on, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.name)(toEpochSeconds(record.startsOn))(toEpochSeconds(record.endsOn))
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

core::Result<std::optional<AcademicTermRecord>> AcademicTermRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAcademicTermColumns
                                          + " FROM academic_terms WHERE id = ?");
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
        return std::optional<AcademicTermRecord>{};
    }
    return std::optional<AcademicTermRecord>{readAcademicTerm(statement.value())};
}

core::Result<std::vector<AcademicTermRecord>> AcademicTermRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAcademicTermColumns
                                          + " FROM academic_terms ORDER BY starts_on, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<AcademicTermRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAcademicTerm(statement.value()));
    }
    return records;
}

core::Status AcademicTermRepository::update(AcademicTermRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "term name must not be empty",
                               "academic_terms");
    }
    if (record.endsOn < record.startsOn) {
        return core::makeError(core::ErrorCode::Validation, "term ends before it starts",
                               "academic_terms");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE academic_terms SET name = ?, starts_on = ?, ends_on = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(toEpochSeconds(record.startsOn))(toEpochSeconds(record.endsOn))
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "academic term", record.id);
}

core::Status AcademicTermRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM academic_terms WHERE id = ?");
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
    return requireChanged(*connection_, "academic term", id);
}

// ---------------------------------------------------------------------------
// GradingPolicyRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kGradingPolicyColumns = "id, course_id, name, policy_type, created_at, updated_at";

GradingPolicyRecord readGradingPolicy(const Statement& statement)
{
    GradingPolicyRecord record;
    record.id = statement.columnText(0);
    record.courseId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.policyType = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

constexpr const char* kGradingCategoryColumns =
    "id, policy_id, name, weight, drop_lowest, created_at";

GradingCategoryRecord readGradingCategory(const Statement& statement)
{
    GradingCategoryRecord record;
    record.id = statement.columnText(0);
    record.policyId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.weight = statement.columnDouble(3);
    record.dropLowest = statement.columnInt64(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

constexpr const char* kGradingComponentColumns =
    "id, category_id, name, weight, max_points, created_at";

GradingComponentRecord readGradingComponent(const Statement& statement)
{
    GradingComponentRecord record;
    record.id = statement.columnText(0);
    record.categoryId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.weight = statement.columnDouble(3);
    record.maxPoints = optionalDouble(statement, 4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<GradingPolicyRecord> GradingPolicyRepository::insert(GradingPolicyRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "policy name must not be empty",
                               "grading_policies");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "grading_policies"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO grading_policies(id, course_id, name, policy_type, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.courseId)(record.name)(record.policyType)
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

core::Result<std::optional<GradingPolicyRecord>> GradingPolicyRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kGradingPolicyColumns
                                          + " FROM grading_policies WHERE id = ?");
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
        return std::optional<GradingPolicyRecord>{};
    }
    return std::optional<GradingPolicyRecord>{readGradingPolicy(statement.value())};
}

core::Result<std::vector<GradingPolicyRecord>>
GradingPolicyRepository::listByCourse(const std::string& courseId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kGradingPolicyColumns
                                          + " FROM grading_policies WHERE course_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, courseId); !bound) {
        return bound.error();
    }
    std::vector<GradingPolicyRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readGradingPolicy(statement.value()));
    }
    return records;
}

core::Status GradingPolicyRepository::update(GradingPolicyRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "policy name must not be empty",
                               "grading_policies");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE grading_policies SET name = ?, policy_type = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.policyType)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "grading policy", record.id);
}

core::Status GradingPolicyRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM grading_policies WHERE id = ?");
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
    return requireChanged(*connection_, "grading policy", id);
}

core::Result<GradingCategoryRecord>
GradingPolicyRepository::upsertCategory(GradingCategoryRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "category name must not be empty",
                               "grading_categories");
    }
    if (record.weight < 0.0 || record.dropLowest < 0) {
        return core::makeError(core::ErrorCode::Validation,
                               "weight and drop count must not be negative", "grading_categories");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "grading_categories"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO grading_categories(id, policy_id, name, weight, drop_lowest, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(policy_id, name) DO UPDATE SET weight = excluded.weight, "
        "drop_lowest = excluded.drop_lowest RETURNING id, created_at");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.policyId)(record.name)(record.weight)(record.dropLowest)
        (toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "upsert returned no row",
                               "grading_categories");
    }
    record.id = statement.value().columnText(0);
    record.createdAt = fromEpochSeconds(statement.value().columnInt64(1));
    return record;
}

core::Result<std::vector<GradingCategoryRecord>>
GradingPolicyRepository::listCategories(const std::string& policyId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kGradingCategoryColumns
        + " FROM grading_categories WHERE policy_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, policyId); !bound) {
        return bound.error();
    }
    std::vector<GradingCategoryRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readGradingCategory(statement.value()));
    }
    return records;
}

core::Status GradingPolicyRepository::removeCategory(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM grading_categories WHERE id = ?");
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
    return requireChanged(*connection_, "grading category", id);
}

core::Result<GradingComponentRecord>
GradingPolicyRepository::upsertComponent(GradingComponentRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "component name must not be empty",
                               "grading_components");
    }
    if (record.weight < 0.0 || (record.maxPoints && *record.maxPoints <= 0.0)) {
        return core::makeError(core::ErrorCode::Validation,
                               "weight must not be negative and max points must be positive",
                               "grading_components");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "grading_components"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO grading_components(id, category_id, name, weight, max_points, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(category_id, name) DO UPDATE SET weight = excluded.weight, "
        "max_points = excluded.max_points RETURNING id, created_at");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.categoryId)(record.name)(record.weight)(record.maxPoints)
        (toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() != StepResult::Row) {
        return core::makeError(core::ErrorCode::Internal, "upsert returned no row",
                               "grading_components");
    }
    record.id = statement.value().columnText(0);
    record.createdAt = fromEpochSeconds(statement.value().columnInt64(1));
    return record;
}

core::Result<std::vector<GradingComponentRecord>>
GradingPolicyRepository::listComponents(const std::string& categoryId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kGradingComponentColumns
        + " FROM grading_components WHERE category_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, categoryId); !bound) {
        return bound.error();
    }
    std::vector<GradingComponentRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readGradingComponent(statement.value()));
    }
    return records;
}

core::Status GradingPolicyRepository::removeComponent(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM grading_components WHERE id = ?");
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
    return requireChanged(*connection_, "grading component", id);
}

// ---------------------------------------------------------------------------
// RecoveryPolicyRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kRecoveryPolicyColumns =
    "id, course_id, name, description, max_recovery_fraction, created_at, updated_at";

RecoveryPolicyRecord readRecoveryPolicy(const Statement& statement)
{
    RecoveryPolicyRecord record;
    record.id = statement.columnText(0);
    record.courseId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.description = statement.columnText(3);
    record.maxRecoveryFraction = statement.columnDouble(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(6));
    return record;
}

} // namespace

core::Result<RecoveryPolicyRecord> RecoveryPolicyRepository::insert(RecoveryPolicyRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "recovery policy name must not be empty",
                               "recovery_policies");
    }
    if (record.maxRecoveryFraction < 0.0 || record.maxRecoveryFraction > 1.0) {
        return core::makeError(core::ErrorCode::Validation,
                               "maximum recovery fraction must be within 0..1", "recovery_policies");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "recovery_policies"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO recovery_policies(id, course_id, name, description, max_recovery_fraction, "
        "created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.courseId)(record.name)(record.description)(record.maxRecoveryFraction)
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

core::Result<std::optional<RecoveryPolicyRecord>> RecoveryPolicyRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kRecoveryPolicyColumns
                                          + " FROM recovery_policies WHERE id = ?");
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
        return std::optional<RecoveryPolicyRecord>{};
    }
    return std::optional<RecoveryPolicyRecord>{readRecoveryPolicy(statement.value())};
}

core::Result<std::vector<RecoveryPolicyRecord>>
RecoveryPolicyRepository::listByCourse(const std::string& courseId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kRecoveryPolicyColumns
                                          + " FROM recovery_policies WHERE course_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, courseId); !bound) {
        return bound.error();
    }
    std::vector<RecoveryPolicyRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readRecoveryPolicy(statement.value()));
    }
    return records;
}

core::Status RecoveryPolicyRepository::update(RecoveryPolicyRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "recovery policy name must not be empty",
                               "recovery_policies");
    }
    if (record.maxRecoveryFraction < 0.0 || record.maxRecoveryFraction > 1.0) {
        return core::makeError(core::ErrorCode::Validation,
                               "maximum recovery fraction must be within 0..1", "recovery_policies");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE recovery_policies SET name = ?, description = ?, max_recovery_fraction = ?, "
        "updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.name)(record.description)(record.maxRecoveryFraction)
        (toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "recovery policy", record.id);
}

core::Status RecoveryPolicyRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM recovery_policies WHERE id = ?");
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
    return requireChanged(*connection_, "recovery policy", id);
}

// ---------------------------------------------------------------------------
// AcademicGoalRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kAcademicGoalColumns =
    "id, course_id, term_id, name, metric, target_value, current_value, created_at, updated_at";

AcademicGoalRecord readAcademicGoal(const Statement& statement)
{
    AcademicGoalRecord record;
    record.id = statement.columnText(0);
    record.courseId = statement.columnTextOptional(1);
    record.termId = statement.columnTextOptional(2);
    record.name = statement.columnText(3);
    record.metric = statement.columnText(4);
    record.targetValue = statement.columnDouble(5);
    record.currentValue = optionalDouble(statement, 6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(8));
    return record;
}

} // namespace

core::Result<AcademicGoalRecord> AcademicGoalRepository::insert(AcademicGoalRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "goal name must not be empty",
                               "academic_goals");
    }
    if (!record.courseId && !record.termId) {
        return core::makeError(core::ErrorCode::Validation,
                               "a goal belongs to a course or a term", "academic_goals");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "academic_goals"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO academic_goals(id, course_id, term_id, name, metric, target_value, "
        "current_value, created_at, updated_at) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.courseId)(record.termId)(record.name)(record.metric)(record.targetValue)
        (record.currentValue)(toEpochSeconds(record.createdAt))(toEpochSeconds(record.updatedAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<AcademicGoalRecord>> AcademicGoalRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAcademicGoalColumns
                                          + " FROM academic_goals WHERE id = ?");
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
        return std::optional<AcademicGoalRecord>{};
    }
    return std::optional<AcademicGoalRecord>{readAcademicGoal(statement.value())};
}

core::Result<std::vector<AcademicGoalRecord>> AcademicGoalRepository::list() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAcademicGoalColumns
                                          + " FROM academic_goals ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<AcademicGoalRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readAcademicGoal(statement.value()));
    }
    return records;
}

core::Status AcademicGoalRepository::update(AcademicGoalRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "goal name must not be empty",
                               "academic_goals");
    }
    if (!record.courseId && !record.termId) {
        return core::makeError(core::ErrorCode::Validation,
                               "a goal belongs to a course or a term", "academic_goals");
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE academic_goals SET course_id = ?, term_id = ?, name = ?, metric = ?, target_value = ?, "
        "current_value = ?, updated_at = ? WHERE id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.courseId)(record.termId)(record.name)(record.metric)(record.targetValue)
        (record.currentValue)(toEpochSeconds(record.updatedAt))(record.id);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "academic goal", record.id);
}

core::Status AcademicGoalRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM academic_goals WHERE id = ?");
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
    return requireChanged(*connection_, "academic goal", id);
}

// ---------------------------------------------------------------------------
// TopicRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kTopicColumns = "id, course_id, name, description, created_at, updated_at";

TopicRecord readTopic(const Statement& statement)
{
    TopicRecord record;
    record.id = statement.columnText(0);
    record.courseId = statement.columnText(1);
    record.name = statement.columnText(2);
    record.description = statement.columnText(3);
    record.createdAt = fromEpochSeconds(statement.columnInt64(4));
    record.updatedAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<TopicRecord> TopicRepository::insert(TopicRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "topic name must not be empty", "topics");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "topics"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "INSERT INTO topics(id, course_id, name, description, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.courseId)(record.name)(record.description)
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

core::Result<std::optional<TopicRecord>> TopicRepository::get(const std::string& id) const
{
    auto statement =
        connection_->prepare(std::string("SELECT ") + kTopicColumns + " FROM topics WHERE id = ?");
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
        return std::optional<TopicRecord>{};
    }
    return std::optional<TopicRecord>{readTopic(statement.value())};
}

core::Result<std::vector<TopicRecord>> TopicRepository::listByCourse(const std::string& courseId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kTopicColumns
                                          + " FROM topics WHERE course_id = ? ORDER BY name, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, courseId); !bound) {
        return bound.error();
    }
    std::vector<TopicRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readTopic(statement.value()));
    }
    return records;
}

core::Status TopicRepository::update(TopicRecord record)
{
    if (record.name.empty()) {
        return core::makeError(core::ErrorCode::Validation, "topic name must not be empty", "topics");
    }
    record.updatedAt = now();
    auto statement =
        connection_->prepare("UPDATE topics SET name = ?, description = ?, updated_at = ? WHERE id = ?");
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
    return requireChanged(*connection_, "topic", record.id);
}

core::Status TopicRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM topics WHERE id = ?");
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
    return requireChanged(*connection_, "topic", id);
}

core::Status TopicRepository::addPrerequisite(const std::string& topicId,
                                              const std::string& prerequisiteTopicId)
{
    if (topicId == prerequisiteTopicId) {
        return core::makeError(core::ErrorCode::Validation, "a topic cannot require itself",
                               "topic_dependencies");
    }
    auto statement = connection_->prepare(
        "INSERT INTO topic_dependencies(topic_id, prerequisite_topic_id) VALUES(?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(topicId)(prerequisiteTopicId);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return core::Status{};
}

core::Result<std::vector<std::string>>
TopicRepository::listPrerequisites(const std::string& topicId) const
{
    auto statement = connection_->prepare(
        "SELECT prerequisite_topic_id FROM topic_dependencies WHERE topic_id = ? "
        "ORDER BY prerequisite_topic_id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, topicId); !bound) {
        return bound.error();
    }
    std::vector<std::string> ids;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        ids.push_back(statement.value().columnText(0));
    }
    return ids;
}

core::Status TopicRepository::removePrerequisite(const std::string& topicId,
                                                 const std::string& prerequisiteTopicId)
{
    auto statement = connection_->prepare(
        "DELETE FROM topic_dependencies WHERE topic_id = ? AND prerequisite_topic_id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(topicId)(prerequisiteTopicId);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "topic dependency", topicId);
}

core::Status TopicRepository::linkAssessment(const std::string& assessmentId, const std::string& topicId,
                                             double weight)
{
    if (weight < 0.0) {
        return core::makeError(core::ErrorCode::Validation, "link weight must not be negative",
                               "assessment_topics");
    }
    auto statement = connection_->prepare(
        "INSERT INTO assessment_topics(assessment_id, topic_id, weight) VALUES(?, ?, ?) "
        "ON CONFLICT(assessment_id, topic_id) DO UPDATE SET weight = excluded.weight");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(assessmentId)(topicId)(weight);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return core::Status{};
}

core::Result<std::vector<std::pair<std::string, double>>>
TopicRepository::listTopicsForAssessment(const std::string& assessmentId) const
{
    auto statement = connection_->prepare(
        "SELECT topic_id, weight FROM assessment_topics WHERE assessment_id = ? ORDER BY topic_id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, assessmentId); !bound) {
        return bound.error();
    }
    std::vector<std::pair<std::string, double>> links;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        links.emplace_back(statement.value().columnText(0), statement.value().columnDouble(1));
    }
    return links;
}

core::Status TopicRepository::unlinkAssessment(const std::string& assessmentId,
                                               const std::string& topicId)
{
    auto statement = connection_->prepare(
        "DELETE FROM assessment_topics WHERE assessment_id = ? AND topic_id = ?");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(assessmentId)(topicId);
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return requireChanged(*connection_, "assessment topic link", assessmentId);
}

// ---------------------------------------------------------------------------
// MasteryObservationRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kMasteryObservationColumns =
    "id, topic_id, observed_at, mastery, source, created_at";

MasteryObservationRecord readMasteryObservation(const Statement& statement)
{
    MasteryObservationRecord record;
    record.id = statement.columnText(0);
    record.topicId = statement.columnText(1);
    record.observedAt = fromEpochSeconds(statement.columnInt64(2));
    record.mastery = statement.columnDouble(3);
    record.source = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<MasteryObservationRecord>
MasteryObservationRepository::insert(MasteryObservationRecord record)
{
    if (record.mastery < 0.0 || record.mastery > 1.0) {
        return core::makeError(core::ErrorCode::Validation, "mastery must be within 0..1",
                               "mastery_observations");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "mastery_observations"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO mastery_observations(id, topic_id, observed_at, mastery, source, created_at) "
        "VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.topicId)(toEpochSeconds(record.observedAt))(record.mastery)(record.source)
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

core::Result<std::vector<MasteryObservationRecord>>
MasteryObservationRepository::listForTopic(const std::string& topicId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kMasteryObservationColumns
        + " FROM mastery_observations WHERE topic_id = ? ORDER BY observed_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, topicId); !bound) {
        return bound.error();
    }
    std::vector<MasteryObservationRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readMasteryObservation(statement.value()));
    }
    return records;
}

core::Status MasteryObservationRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM mastery_observations WHERE id = ?");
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
    return requireChanged(*connection_, "mastery observation", id);
}

// ---------------------------------------------------------------------------
// PreparationObservationRepository
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kPreparationObservationColumns =
    "id, topic_id, observed_at, preparation, source, created_at";

PreparationObservationRecord readPreparationObservation(const Statement& statement)
{
    PreparationObservationRecord record;
    record.id = statement.columnText(0);
    record.topicId = statement.columnText(1);
    record.observedAt = fromEpochSeconds(statement.columnInt64(2));
    record.preparation = statement.columnDouble(3);
    record.source = statement.columnText(4);
    record.createdAt = fromEpochSeconds(statement.columnInt64(5));
    return record;
}

} // namespace

core::Result<PreparationObservationRecord>
PreparationObservationRepository::insert(PreparationObservationRecord record)
{
    if (record.preparation < 0.0 || record.preparation > 1.0) {
        return core::makeError(core::ErrorCode::Validation, "preparation must be within 0..1",
                               "preparation_observations");
    }
    record.id = generatedId(std::move(record.id));
    if (core::Status valid = validateUuid(record.id, "preparation_observations"); !valid) {
        return valid.error();
    }
    record.createdAt = ensureTimestamp(record.createdAt);
    auto statement = connection_->prepare(
        "INSERT INTO preparation_observations(id, topic_id, observed_at, preparation, source, "
        "created_at) VALUES(?, ?, ?, ?, ?, ?)");
    if (!statement) {
        return statement.error();
    }
    Binder binder(statement.value());
    binder(record.id)(record.topicId)(toEpochSeconds(record.observedAt))(record.preparation)
        (record.source)(toEpochSeconds(record.createdAt));
    if (!binder.ok()) {
        return binder.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::vector<PreparationObservationRecord>>
PreparationObservationRepository::listForTopic(const std::string& topicId) const
{
    auto statement = connection_->prepare(
        std::string("SELECT ") + kPreparationObservationColumns
        + " FROM preparation_observations WHERE topic_id = ? ORDER BY observed_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, topicId); !bound) {
        return bound.error();
    }
    std::vector<PreparationObservationRecord> records;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        records.push_back(readPreparationObservation(statement.value()));
    }
    return records;
}

core::Status PreparationObservationRepository::remove(const std::string& id)
{
    auto statement = connection_->prepare("DELETE FROM preparation_observations WHERE id = ?");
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
    return requireChanged(*connection_, "preparation observation", id);
}

} // namespace equilorien::persistence
