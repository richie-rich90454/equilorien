#include "Scenarios/Scenario.h"

#include "Core/Uuid.h"

#include <algorithm>
#include <utility>

namespace equilorien::scenarios {

BaselineSnapshot::BaselineSnapshot(Revision revision) : revision_(revision)
{
}

void BaselineSnapshot::set(const EntityRef& entity, const std::string& field, Value value)
{
    entries_.insert_or_assign(FieldKey{entity, field}, std::move(value));
}

void BaselineSnapshot::erase(const EntityRef& entity, const std::string& field)
{
    entries_.erase(FieldKey{entity, field});
}

std::optional<Value> BaselineSnapshot::find(const EntityRef& entity, const std::string& field) const
{
    const auto iterator = entries_.find(FieldKey{entity, field});
    if (iterator == entries_.end()) {
        return std::nullopt;
    }
    return iterator->second;
}

Scenario::Scenario(std::string name, Revision baselineRevision)
    : id_(core::generateUuidV4()), name_(std::move(name)), baselineRevision_(baselineRevision)
{
}

void Scenario::rename(std::string name)
{
    name_ = std::move(name);
}

Scenario Scenario::duplicate(std::string newName) const
{
    Scenario copy = *this;
    copy.id_ = core::generateUuidV4();
    copy.name_ = std::move(newName);
    return copy;
}

core::Status Scenario::edit(ScenarioChange change)
{
    if (change.entity.kind.empty() || change.entity.id.empty()) {
        return core::Status(
            core::makeError(core::ErrorCode::Validation, "change has no entity reference"));
    }
    if (change.field.empty()) {
        return core::Status(core::makeError(core::ErrorCode::Validation, "change has no field name"));
    }

    const auto existing = std::find_if(
        changes_.begin(),
        changes_.end(),
        [&change](const ScenarioChange& candidate) { return candidate.key() == change.key(); });

    if (existing != changes_.end()) {
        if (!(existing->oldValue == change.oldValue)) {
            return core::Status(core::makeError(
                core::ErrorCode::Conflict,
                "the recorded baseline value for this field differs from the supplied old value",
                change.field));
        }
        if (existing->oldValue == change.newValue) {
            changes_.erase(existing);
            return core::Status{};
        }
        existing->newValue = std::move(change.newValue);
        return core::Status{};
    }

    if (change.oldValue == change.newValue) {
        return core::Status(core::makeError(
            core::ErrorCode::Validation, "the change does not modify the value", change.field));
    }

    changes_.push_back(std::move(change));
    return core::Status{};
}

core::Status Scenario::discardChange(const EntityRef& entity, const std::string& field)
{
    const auto existing = std::find_if(
        changes_.begin(),
        changes_.end(),
        [&entity, &field](const ScenarioChange& candidate) {
            return candidate.entity == entity && candidate.field == field;
        });
    if (existing == changes_.end()) {
        return core::Status(core::makeError(
            core::ErrorCode::NotFound, "no change is recorded for this field", field));
    }
    changes_.erase(existing);
    return core::Status{};
}

void Scenario::reset()
{
    changes_.clear();
}

std::optional<ScenarioChange> Scenario::findChange(
    const EntityRef& entity,
    const std::string& field) const
{
    const auto existing = std::find_if(
        changes_.begin(),
        changes_.end(),
        [&entity, &field](const ScenarioChange& candidate) {
            return candidate.entity == entity && candidate.field == field;
        });
    if (existing == changes_.end()) {
        return std::nullopt;
    }
    return *existing;
}

} // namespace equilorien::scenarios
