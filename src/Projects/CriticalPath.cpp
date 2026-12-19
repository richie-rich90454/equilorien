#include "Projects/CriticalPath.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace equilorien::projects {
namespace {

std::vector<std::string> sorted(std::vector<std::string> values)
{
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
    return values;
}

} // namespace

CpmResult computeCriticalPath(const std::vector<CpmActivity>& activities, const CpmOptions& options)
{
    CpmResult result;

    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < activities.size(); ++i) {
        if (!index.emplace(activities[i].id, i).second) {
            result.status = CpmStatus::DuplicateActivity;
            result.errorMessage = "duplicate activity id: " + activities[i].id;
            return result;
        }
    }
    for (const CpmActivity& activity : activities) {
        for (const std::string& predecessor : activity.predecessors) {
            if (!index.contains(predecessor)) {
                result.status = CpmStatus::UnknownPredecessor;
                result.errorMessage = "activity '" + activity.id + "' references unknown predecessor '"
                    + predecessor + "'";
                return result;
            }
        }
        result.predecessors[activity.id] = sorted(activity.predecessors);
        for (const std::string& predecessor : activity.predecessors) {
            result.successors[predecessor].push_back(activity.id);
        }
    }
    for (auto& [id, successors] : result.successors) {
        (void)id;
        successors = sorted(std::move(successors));
    }

    // Kahn's algorithm, deterministic by taking the smallest ready id.
    std::map<std::string, std::size_t> indegree;
    std::set<std::string> ready;
    for (const CpmActivity& activity : activities) {
        indegree[activity.id] = activity.predecessors.size();
        if (activity.predecessors.empty()) {
            ready.insert(activity.id);
        }
    }
    while (!ready.empty()) {
        const std::string id = *ready.begin();
        ready.erase(ready.begin());
        result.topologicalOrder.push_back(id);
        for (const std::string& successor : result.successors[id]) {
            if (--indegree[successor] == 0) {
                ready.insert(successor);
            }
        }
    }

    if (result.topologicalOrder.size() != activities.size()) {
        result.status = CpmStatus::Cycle;
        result.errorMessage = "the precedence network contains a cycle";
        std::set<std::string> remaining;
        for (const CpmActivity& activity : activities) {
            if (std::find(result.topologicalOrder.begin(), result.topologicalOrder.end(), activity.id)
                == result.topologicalOrder.end()) {
                remaining.insert(activity.id);
            }
        }
        // Every remaining node has a remaining predecessor, so walking
        // backwards must repeat a node and reveal a cycle.
        std::vector<std::string> walk;
        std::map<std::string, bool> inWalk;
        std::string current = remaining.empty() ? std::string() : *remaining.begin();
        while (!current.empty() && !inWalk[current]) {
            inWalk[current] = true;
            walk.push_back(current);
            std::string next;
            for (const std::string& predecessor : result.predecessors[current]) {
                if (remaining.contains(predecessor)) {
                    next = predecessor;
                    break;
                }
            }
            current = next;
        }
        const auto position = std::find(walk.begin(), walk.end(), current);
        if (position != walk.end()) {
            result.cycleNodes.assign(position, walk.end());
            std::reverse(result.cycleNodes.begin(), result.cycleNodes.end());
        } else {
            result.cycleNodes.assign(remaining.begin(), remaining.end());
        }
        return result;
    }

    // Forward pass.
    for (const std::string& id : result.topologicalOrder) {
        CpmTiming timing;
        for (const std::string& predecessor : result.predecessors[id]) {
            timing.earliestStart = std::max(timing.earliestStart,
                result.timings[predecessor].earliestFinish);
        }
        timing.earliestFinish = timing.earliestStart + activities[index.at(id)].duration;
        result.timings[id] = timing;
        result.projectDuration = std::max(result.projectDuration, timing.earliestFinish);
    }

    // Backward pass.
    for (auto it = result.topologicalOrder.rbegin(); it != result.topologicalOrder.rend(); ++it) {
        const std::string& id = *it;
        CpmTiming& timing = result.timings[id];
        timing.latestFinish = result.projectDuration;
        for (const std::string& successor : result.successors[id]) {
            timing.latestFinish = std::min(timing.latestFinish,
                result.timings[successor].latestStart);
        }
        timing.latestStart = timing.latestFinish - activities[index.at(id)].duration;
        timing.totalFloat = timing.latestStart - timing.earliestStart;
        timing.critical = timing.totalFloat == core::Duration::zero();
    }

    // One deterministic critical chain.
    std::set<std::string> critical;
    for (const auto& [id, timing] : result.timings) {
        if (timing.critical) {
            critical.insert(id);
        }
    }
    for (const std::string& id : result.topologicalOrder) {
        if (!critical.contains(id)) {
            continue;
        }
        bool hasCriticalPredecessor = false;
        for (const std::string& predecessor : result.predecessors[id]) {
            hasCriticalPredecessor = hasCriticalPredecessor || critical.contains(predecessor);
        }
        if (hasCriticalPredecessor) {
            continue;
        }
        std::string current = id;
        result.criticalPath.push_back(current);
        while (true) {
            std::string next;
            for (const std::string& successor : result.successors[current]) {
                if (critical.contains(successor)
                    && result.timings[successor].earliestStart
                        == result.timings[current].earliestFinish) {
                    next = successor;
                    break;
                }
            }
            if (next.empty()) {
                break;
            }
            result.criticalPath.push_back(next);
            current = next;
        }
        break;
    }

    if (options.resourceConstrained) {
        result.scheduleIsGuaranteed = false;
        result.notes.emplace_back(
            "CPM dates are precedence-based bounds; resource contention may delay activities");
        std::map<std::string, std::vector<core::Duration>> slots;
        std::map<std::string, core::Duration> finishTimes;
        core::Duration makespan;
        for (const std::string& id : result.topologicalOrder) {
            const CpmActivity& activity = activities[index.at(id)];
            core::Duration earliest;
            for (const std::string& predecessor : activity.predecessors) {
                earliest = std::max(earliest, finishTimes[predecessor]);
            }
            for (const std::string& resource : activity.resourceIds) {
                const auto capacity = options.resourceCapacity.find(resource);
                const double declared = capacity == options.resourceCapacity.end() ? 1.0 : capacity->second;
                const std::size_t count = std::max<std::size_t>(1,
                    static_cast<std::size_t>(std::ceil(declared)));
                std::vector<core::Duration>& resourceSlots = slots[resource];
                if (resourceSlots.size() < count) {
                    resourceSlots.resize(count, core::Duration::zero());
                }
                earliest = std::max(earliest, *std::min_element(resourceSlots.begin(), resourceSlots.end()));
            }
            const core::Duration end = earliest + activity.duration;
            for (const std::string& resource : activity.resourceIds) {
                std::vector<core::Duration>& resourceSlots = slots[resource];
                *std::min_element(resourceSlots.begin(), resourceSlots.end()) = end;
            }
            finishTimes[id] = end;
            makespan = std::max(makespan, end);
        }
        result.resourceConstrainedUpperBound = makespan;
        result.notes.emplace_back(
            "upper bound from greedy list scheduling; capacity is a declared limit, not a guarantee");
    }

    return result;
}

std::vector<std::string> criticalPathThrough(const CpmResult& result, const std::string& activityId)
{
    const auto timing = result.timings.find(activityId);
    if (timing == result.timings.end() || !timing->second.critical) {
        return {};
    }

    std::vector<std::string> path{activityId};
    std::string current = activityId;
    while (true) {
        std::string chosen;
        const auto predecessors = result.predecessors.find(current);
        if (predecessors != result.predecessors.end()) {
            for (const std::string& predecessor : predecessors->second) {
                const auto candidate = result.timings.find(predecessor);
                if (candidate != result.timings.end() && candidate->second.critical
                    && candidate->second.earliestFinish == result.timings.at(current).earliestStart) {
                    chosen = predecessor;
                    break;
                }
            }
        }
        if (chosen.empty()) {
            break;
        }
        path.insert(path.begin(), chosen);
        current = chosen;
    }

    current = activityId;
    while (true) {
        std::string chosen;
        const auto successors = result.successors.find(current);
        if (successors != result.successors.end()) {
            for (const std::string& successor : successors->second) {
                const auto candidate = result.timings.find(successor);
                if (candidate != result.timings.end() && candidate->second.critical
                    && candidate->second.earliestStart == result.timings.at(current).earliestFinish) {
                    chosen = successor;
                    break;
                }
            }
        }
        if (chosen.empty()) {
            break;
        }
        path.push_back(chosen);
        current = chosen;
    }
    return path;
}

} // namespace equilorien::projects
