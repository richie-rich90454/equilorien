#pragma once

#include "Responsibilities/Responsibility.h"

#include <map>
#include <optional>
#include <vector>

namespace equilorien::responsibilities {

// Why a responsibility cannot receive a work session.
struct BlockedState {
    bool blocked{false};
    // Prerequisites directly blocking this responsibility.
    std::vector<ResponsibilityId> directBlockers;
    // Transitive unresolved prerequisites at the end of the blocking chains.
    std::vector<ResponsibilityId> unresolvedRoots;
};

// A cycle found in the dependency graph. A cycle made only of ordering
// dependencies is impossible; a cycle containing a shared resource,
// alternative, information or participant association is a valid
// non-ordering relationship.
struct DependencyCycle {
    std::vector<ResponsibilityId> nodes;
    // edgeTypes[i] leads nodes[i] -> nodes[(i + 1) % nodes.size()].
    std::vector<DependencyType> edgeTypes;
    bool impossibleOrderingCycle{false};
};

// What is known about when a responsibility started and finished. Missing
// timestamps mean the lag cannot be checked yet, not that it is satisfied.
struct DependencyTiming {
    std::optional<core::Instant> startedAt;
    std::optional<core::Instant> finishedAt;
};

struct LagViolation {
    DependencyId dependencyId;
    ResponsibilityId prerequisite;
    ResponsibilityId dependent;
    core::Duration actualLag;
    core::Duration maximumLag;
};

// The actual lag between the two events the dependency type relates, or
// nullopt when the timestamps are not available or the type is an association
// without an ordering lag.
[[nodiscard]] std::optional<core::Duration> actualDependencyLag(
    const Dependency& dependency, const DependencyTiming& prerequisite,
    const DependencyTiming& dependent);

// A maximum lag is a real constraint: exceeding it is an error, while being
// inside it (including a negative lag) is fine.
[[nodiscard]] core::Status checkMaximumLag(const Dependency& dependency, core::Duration actualLag);


class DependencyGraph {
public:
    // Validates the edge locally (distinct endpoints, unique id, non-negative
    // and ordered lags). Cycles are representable so they can be diagnosed;
    // check hasImpossibleOrderingCycle before scheduling.
    core::Status add(const Dependency& dependency);
    bool remove(const DependencyId& id);

    [[nodiscard]] const std::vector<Dependency>& dependencies() const { return dependencies_; }
    [[nodiscard]] const Dependency* find(const DependencyId& id) const;
    // Edges leaving a prerequisite (it is the prerequisite).
    [[nodiscard]] std::vector<const Dependency*> outgoing(ResponsibilityId prerequisite) const;
    // Edges arriving at a dependent (it is the dependent).
    [[nodiscard]] std::vector<const Dependency*> incoming(ResponsibilityId dependent) const;
    [[nodiscard]] std::vector<ResponsibilityId> nodes() const;

    [[nodiscard]] std::vector<DependencyCycle> findCycles() const;
    [[nodiscard]] bool hasImpossibleOrderingCycle() const;
    [[nodiscard]] std::optional<DependencyCycle> firstImpossibleCycle() const;

    // Propagates blocked state through hard work-blocking dependencies. A
    // responsibility whose prerequisite is unresolved is blocked, and a
    // prerequisite that is itself blocked contributes its own unresolved roots.
    [[nodiscard]] std::map<ResponsibilityId, BlockedState> blockedStates(
        const std::map<ResponsibilityId, LifecycleState>& states) const;

    // A blocked responsibility never receives a work session, whatever its
    // stored state says.
    [[nodiscard]] bool canReceiveWorkSession(
        ResponsibilityId id, const std::map<ResponsibilityId, LifecycleState>& states) const;

    // Every dependency whose maximum lag is exceeded by the recorded timing.
    // Dependencies with missing timestamps are skipped, not assumed compliant.
    [[nodiscard]] std::vector<LagViolation> maximumLagViolations(
        const std::map<ResponsibilityId, DependencyTiming>& timings) const;

private:
    std::vector<Dependency> dependencies_;
};

} // namespace equilorien::responsibilities
