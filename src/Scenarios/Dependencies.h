#pragma once

#include "Scenarios/Scenario.h"

#include <string>
#include <vector>

namespace equilorien::scenarios {

// A declared domain relationship between two entities. `inferred` separates a
// structural relationship (a course owns its assessments) from a soft one (two
// assessments share a learning topic), so the two are never reported alike.
struct DomainEdge {
    EntityRef from;
    EntityRef to;
    std::string relationship;
    bool inferred{false};
};

class EntityDependencyGraph {
public:
    void addEntity(EntityRef entity);
    void addEdge(DomainEdge edge);

    [[nodiscard]] const std::vector<EntityRef>& entities() const noexcept { return entities_; }
    [[nodiscard]] const std::vector<DomainEdge>& edges() const noexcept { return edges_; }
    [[nodiscard]] std::vector<DomainEdge> outgoing(const EntityRef& entity) const;
    [[nodiscard]] bool contains(const EntityRef& entity) const;

private:
    std::vector<EntityRef> entities_;
    std::vector<DomainEdge> edges_;
};

enum class EffectKind {
    // The scenario changes this entity field explicitly.
    Direct,
    // Reached through a declared structural relationship.
    Propagated,
    // Reached through a soft or probabilistic relationship.
    Inferred,
    // The relationship points at something the baseline does not contain, so
    // the effect cannot be computed. It is never guessed.
    Unavailable
};

[[nodiscard]] const char* toString(EffectKind kind) noexcept;

struct ScenarioEffect {
    EntityRef entity;
    EffectKind kind{EffectKind::Direct};
    std::string field;
    Value oldValue;
    Value newValue;
    // Ordered relationship labels from the changed entity to this one.
    std::vector<std::string> causalPath;
    std::string explanation;
};

// Traverses the declared domain relationships from the entities a scenario
// changes. Direct changes come from the scenario itself; propagated and
// inferred effects come from real edges; unavailable information is reported
// when an edge references an entity absent from the baseline. Explanations are
// derived from the edge labels, never written by hand.
[[nodiscard]] std::vector<ScenarioEffect> analyzeScenarioEffects(
    const Scenario& scenario, const BaselineSnapshot& baseline, const EntityDependencyGraph& graph);

} // namespace equilorien::scenarios
