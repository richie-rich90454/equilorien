#include "Responsibilities/Dependencies.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <set>
#include <string>
#include <utility>

namespace equilorien::responsibilities {
namespace {

LifecycleState stateOf(const std::map<ResponsibilityId, LifecycleState>& states, const ResponsibilityId& id)
{
    const auto it = states.find(id);
    return it == states.end() ? LifecycleState::Inbox : it->second;
}

// Only hard ordering-like dependencies stop work. Associations (shared
// resource, alternatives, information, participants) never block a session.
bool blocksWork(const Dependency& dependency)
{
    if (!dependency.hard) {
        return false;
    }
    switch (dependency.type) {
    case DependencyType::FinishToStart:
    case DependencyType::SoftPrerequisite:
    case DependencyType::StartToStart:
    case DependencyType::RecoveryAttempt:
        return true;
    case DependencyType::FinishToFinish:
    case DependencyType::InformationDependency:
    case DependencyType::SharedPreparation:
    case DependencyType::SharedResource:
    case DependencyType::MutuallyExclusive:
    case DependencyType::ParentChild:
    case DependencyType::ParticipantDependency:
    case DependencyType::Substitution:
        return false;
    }
    return false;
}

bool prerequisiteResolved(const Dependency& dependency,
                          const std::map<ResponsibilityId, LifecycleState>& states)
{
    const LifecycleState state = stateOf(states, dependency.prerequisite);
    switch (dependency.type) {
    case DependencyType::StartToStart:
        // The prerequisite has to have started; paused work counts as started
        // only once it reached InProgress, which is not persisted here.
        return state == LifecycleState::InProgress || isFinishedState(state);
    case DependencyType::FinishToFinish:
        return isFinishedState(state);
    case DependencyType::FinishToStart:
    case DependencyType::SoftPrerequisite:
    case DependencyType::RecoveryAttempt:
        return isFinishedState(state);
    default:
        return true;
    }
}

void collectRoots(const DependencyGraph& graph, const ResponsibilityId& id,
                  const std::map<ResponsibilityId, LifecycleState>& states,
                  std::map<ResponsibilityId, bool>& visited, std::vector<ResponsibilityId>& roots)
{
    if (!visited.emplace(id, true).second) {
        return;
    }
    bool hasUnresolvedParent = false;
    for (const Dependency* dependency : graph.incoming(id)) {
        if (!blocksWork(*dependency) || prerequisiteResolved(*dependency, states)) {
            continue;
        }
        hasUnresolvedParent = true;
        collectRoots(graph, dependency->prerequisite, states, visited, roots);
    }
    if (!hasUnresolvedParent) {
        roots.push_back(id);
    }
}

void sortUnique(std::vector<ResponsibilityId>& ids)
{
    std::sort(ids.begin(), ids.end(),
        [](const ResponsibilityId& a, const ResponsibilityId& b) { return a.value() < b.value(); });
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}

std::string canonicalKey(const std::vector<ResponsibilityId>& nodes)
{
    if (nodes.empty()) {
        return {};
    }
    std::size_t start = 0;
    for (std::size_t i = 1; i < nodes.size(); ++i) {
        if (nodes[i].value() < nodes[start].value()) {
            start = i;
        }
    }
    std::string key;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        key += nodes[(start + i) % nodes.size()].value();
        key += '|';
    }
    return key;
}

struct CycleFinder {
    explicit CycleFinder(const std::map<ResponsibilityId, std::vector<const Dependency*>>& edges)
        : adjacency(edges)
    {
    }

    const std::map<ResponsibilityId, std::vector<const Dependency*>>& adjacency;
    std::map<ResponsibilityId, int> color;
    std::vector<ResponsibilityId> stack;
    std::vector<DependencyType> pathTypes;
    std::vector<DependencyCycle> cycles;
    std::set<std::string> seen;

    void visit(const ResponsibilityId& node)
    {
        color[node] = 1;
        stack.push_back(node);
        const auto it = adjacency.find(node);
        if (it != adjacency.end()) {
            for (const Dependency* edge : it->second) {
                const ResponsibilityId& next = edge->dependent;
                const int state = color[next];
                if (state == 0) {
                    pathTypes.push_back(edge->type);
                    visit(next);
                    pathTypes.pop_back();
                } else if (state == 1) {
                    const auto position = std::find(stack.begin(), stack.end(), next);
                    if (position == stack.end()) {
                        continue;
                    }
                    DependencyCycle cycle;
                    cycle.nodes.assign(position, stack.end());
                    const auto offset = static_cast<std::size_t>(std::distance(stack.begin(), position));
                    cycle.edgeTypes.assign(pathTypes.begin() + static_cast<std::ptrdiff_t>(offset),
                        pathTypes.end());
                    cycle.edgeTypes.push_back(edge->type);
                    cycle.impossibleOrderingCycle = std::all_of(cycle.edgeTypes.begin(),
                        cycle.edgeTypes.end(), isOrderingDependency);
                    if (seen.insert(canonicalKey(cycle.nodes)).second) {
                        cycles.push_back(std::move(cycle));
                    }
                }
            }
        }
        stack.pop_back();
        color[node] = 2;
    }
};

} // namespace

core::Status DependencyGraph::add(const Dependency& dependency)
{
    if (dependency.prerequisite.empty() || dependency.dependent.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "dependency endpoints must be set");
    }
    if (dependency.prerequisite == dependency.dependent) {
        return core::makeError(core::ErrorCode::InvalidArgument,
            "a responsibility cannot depend on itself");
    }
    if (find(dependency.id) != nullptr) {
        return core::makeError(core::ErrorCode::Conflict, "duplicate dependency id");
    }
    if (dependency.minimumLag.isNegative()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "minimum lag must not be negative");
    }
    if (dependency.maximumLag && *dependency.maximumLag < dependency.minimumLag) {
        return core::makeError(core::ErrorCode::InvalidArgument,
            "maximum lag must not be smaller than minimum lag");
    }
    dependencies_.push_back(dependency);
    return {};
}

bool DependencyGraph::remove(const DependencyId& id)
{
    const auto it = std::find_if(dependencies_.begin(), dependencies_.end(),
        [&id](const Dependency& dependency) { return dependency.id == id; });
    if (it == dependencies_.end()) {
        return false;
    }
    dependencies_.erase(it);
    return true;
}

const Dependency* DependencyGraph::find(const DependencyId& id) const
{
    const auto it = std::find_if(dependencies_.begin(), dependencies_.end(),
        [&id](const Dependency& dependency) { return dependency.id == id; });
    return it == dependencies_.end() ? nullptr : &*it;
}

std::vector<const Dependency*> DependencyGraph::outgoing(ResponsibilityId prerequisite) const
{
    std::vector<const Dependency*> result;
    for (const Dependency& dependency : dependencies_) {
        if (dependency.prerequisite == prerequisite) {
            result.push_back(&dependency);
        }
    }
    return result;
}

std::vector<const Dependency*> DependencyGraph::incoming(ResponsibilityId dependent) const
{
    std::vector<const Dependency*> result;
    for (const Dependency& dependency : dependencies_) {
        if (dependency.dependent == dependent) {
            result.push_back(&dependency);
        }
    }
    return result;
}

std::vector<ResponsibilityId> DependencyGraph::nodes() const
{
    std::set<ResponsibilityId> unique;
    for (const Dependency& dependency : dependencies_) {
        unique.insert(dependency.prerequisite);
        unique.insert(dependency.dependent);
    }
    return {unique.begin(), unique.end()};
}

std::vector<DependencyCycle> DependencyGraph::findCycles() const
{
    std::map<ResponsibilityId, std::vector<const Dependency*>> adjacency;
    for (const Dependency& dependency : dependencies_) {
        adjacency[dependency.prerequisite].push_back(&dependency);
        adjacency.try_emplace(dependency.dependent);
    }
    for (auto& [node, edges] : adjacency) {
        (void)node;
        std::sort(edges.begin(), edges.end(), [](const Dependency* a, const Dependency* b) {
            if (a->dependent.value() != b->dependent.value()) {
                return a->dependent.value() < b->dependent.value();
            }
            return a->id.value() < b->id.value();
        });
    }

    CycleFinder finder(adjacency);
    for (const auto& [node, edges] : adjacency) {
        (void)edges;
        if (finder.color[node] == 0) {
            finder.visit(node);
        }
    }
    return finder.cycles;
}

bool DependencyGraph::hasImpossibleOrderingCycle() const
{
    return firstImpossibleCycle().has_value();
}

std::optional<DependencyCycle> DependencyGraph::firstImpossibleCycle() const
{
    for (DependencyCycle& cycle : findCycles()) {
        if (cycle.impossibleOrderingCycle) {
            return cycle;
        }
    }
    return std::nullopt;
}

std::map<ResponsibilityId, BlockedState> DependencyGraph::blockedStates(
    const std::map<ResponsibilityId, LifecycleState>& states) const
{
    std::map<ResponsibilityId, BlockedState> result;
    for (const ResponsibilityId& node : nodes()) {
        BlockedState blocked;
        std::map<ResponsibilityId, bool> visited;
        for (const Dependency* dependency : incoming(node)) {
            if (!blocksWork(*dependency) || prerequisiteResolved(*dependency, states)) {
                continue;
            }
            blocked.directBlockers.push_back(dependency->prerequisite);
            collectRoots(*this, dependency->prerequisite, states, visited, blocked.unresolvedRoots);
        }
        sortUnique(blocked.directBlockers);
        sortUnique(blocked.unresolvedRoots);
        blocked.blocked = !blocked.directBlockers.empty();
        result[node] = std::move(blocked);
    }
    return result;
}

bool DependencyGraph::canReceiveWorkSession(ResponsibilityId id,
                                            const std::map<ResponsibilityId, LifecycleState>& states) const
{
    const auto state = states.find(id);
    if (state == states.end() || !canStartWork(state->second)) {
        return false;
    }
    const std::map<ResponsibilityId, BlockedState> blocked = blockedStates(states);
    const auto entry = blocked.find(id);
    return entry == blocked.end() || !entry->second.blocked;
}

std::optional<core::Duration> actualDependencyLag(
    const Dependency& dependency, const DependencyTiming& prerequisite,
    const DependencyTiming& dependent)
{
    std::optional<core::Instant> from;
    std::optional<core::Instant> to;
    switch (dependency.type) {
    case DependencyType::FinishToStart:
    case DependencyType::SoftPrerequisite:
    case DependencyType::RecoveryAttempt:
        from = prerequisite.finishedAt;
        to = dependent.startedAt;
        break;
    case DependencyType::StartToStart:
        from = prerequisite.startedAt;
        to = dependent.startedAt;
        break;
    case DependencyType::FinishToFinish:
        from = prerequisite.finishedAt;
        to = dependent.finishedAt;
        break;
    default:
        return std::nullopt;
    }
    if (!from || !to) {
        return std::nullopt;
    }
    return core::Duration::fromSeconds(
        std::chrono::duration_cast<std::chrono::seconds>(*to - *from).count());
}

core::Status checkMaximumLag(const Dependency& dependency, core::Duration actualLag)
{
    if (!dependency.maximumLag || actualLag <= *dependency.maximumLag) {
        return {};
    }
    return core::makeError(core::ErrorCode::Conflict,
        "maximum dependency lag exceeded", dependency.id.value());
}

std::vector<LagViolation> DependencyGraph::maximumLagViolations(
    const std::map<ResponsibilityId, DependencyTiming>& timings) const
{
    std::vector<LagViolation> violations;
    for (const Dependency& dependency : dependencies_) {
        if (!dependency.maximumLag) {
            continue;
        }
        const auto prerequisite = timings.find(dependency.prerequisite);
        const auto dependent = timings.find(dependency.dependent);
        if (prerequisite == timings.end() || dependent == timings.end()) {
            continue;
        }
        const std::optional<core::Duration> lag =
            actualDependencyLag(dependency, prerequisite->second, dependent->second);
        if (lag && *lag > *dependency.maximumLag) {
            violations.push_back(
                {dependency.id, dependency.prerequisite, dependency.dependent, *lag,
                    *dependency.maximumLag});
        }
    }
    return violations;
}

} // namespace equilorien::responsibilities
