#pragma once

#include "Core/Result.h"
#include "Scenarios/Value.h"

#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::scenarios {

// Monotonic revision of the baseline a scenario was recorded against. It mirrors
// the application-wide state revision without depending on the application module.
using Revision = std::uint64_t;

struct EntityRef {
    std::string kind;
    std::string id;

    friend auto operator<=>(const EntityRef&, const EntityRef&) = default;
    friend bool operator==(const EntityRef&, const EntityRef&) = default;
};

struct FieldKey {
    EntityRef entity;
    std::string field;

    friend auto operator<=>(const FieldKey&, const FieldKey&) = default;
    friend bool operator==(const FieldKey&, const FieldKey&) = default;
};

// One explicit modification in a scenario overlay.
struct ScenarioChange {
    EntityRef entity;
    std::string field;
    Value oldValue;
    Value newValue;

    [[nodiscard]] FieldKey key() const { return FieldKey{entity, field}; }
};

// A read-only-by-convention snapshot of authoritative state. Scenarios derive
// from it; applying an overlay never writes back into it.
class BaselineSnapshot {
public:
    using Entries = std::map<FieldKey, Value>;

    explicit BaselineSnapshot(Revision revision = 0);

    [[nodiscard]] Revision revision() const noexcept { return revision_; }
    void setRevision(Revision revision) noexcept { revision_ = revision; }
    void advanceRevision() noexcept { ++revision_; }

    void set(const EntityRef& entity, const std::string& field, Value value);
    void erase(const EntityRef& entity, const std::string& field);
    [[nodiscard]] std::optional<Value> find(const EntityRef& entity, const std::string& field) const;
    [[nodiscard]] const Entries& entries() const noexcept { return entries_; }
    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }

private:
    Revision revision_{0};
    Entries entries_;
};

// An isolated overlay: an explicit list of changes on top of a recorded baseline
// revision. A scenario never mutates the baseline or the real plan.
class Scenario {
public:
    Scenario(std::string name, Revision baselineRevision);

    [[nodiscard]] const std::string& id() const noexcept { return id_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] Revision baselineRevision() const noexcept { return baselineRevision_; }

    void rename(std::string name);
    // Copies the overlay under a new identity and name.
    [[nodiscard]] Scenario duplicate(std::string newName) const;

    // Records a change. Editing an already changed field updates its new value;
    // editing it back to the baseline value removes the change.
    core::Status edit(ScenarioChange change);
    core::Status discardChange(const EntityRef& entity, const std::string& field);
    void reset();

    [[nodiscard]] const std::vector<ScenarioChange>& changes() const noexcept { return changes_; }
    [[nodiscard]] bool empty() const noexcept { return changes_.empty(); }
    [[nodiscard]] std::optional<ScenarioChange> findChange(
        const EntityRef& entity,
        const std::string& field) const;

private:
    std::string id_;
    std::string name_;
    Revision baselineRevision_{0};
    std::vector<ScenarioChange> changes_;
};

} // namespace equilorien::scenarios
