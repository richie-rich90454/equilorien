#include "Projects/ProjectAnalysis.h"

#include "Responsibilities/Progress.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace equilorien::projects {

CpmResult milestoneNetwork(const Project& project)
{
    std::vector<CpmActivity> activities;
    activities.reserve(project.milestones.size());
    bool usesResources = false;
    for (const Milestone& milestone : project.milestones) {
        CpmActivity activity;
        activity.id = milestone.id;
        activity.name = milestone.name;
        activity.duration = milestone.remainingEffort;
        activity.predecessors = milestone.predecessorIds;
        activity.resourceIds = milestone.resourceIds;
        usesResources = usesResources || !milestone.resourceIds.empty();
        activities.push_back(std::move(activity));
    }

    CpmOptions options;
    options.resourceConstrained = usesResources;
    for (const RequiredResource& resource : project.requiredResources) {
        options.resourceCapacity[resource.id] = resource.capacity;
    }
    return computeCriticalPath(activities, options);
}

MilestoneImpact analyzeMilestoneImpact(const Project& project, const std::string& milestoneId,
                                       const CpmResult& network)
{
    MilestoneImpact impact;
    impact.milestoneId = milestoneId;

    std::map<std::string, std::vector<std::string>> dependents;
    std::map<std::string, const Milestone*> byId;
    for (const Milestone& milestone : project.milestones) {
        byId[milestone.id] = &milestone;
        for (const std::string& predecessor : milestone.predecessorIds) {
            dependents[predecessor].push_back(milestone.id);
        }
    }

    const auto direct = dependents.find(milestoneId);
    impact.directDependents = direct == dependents.end() ? 0 : static_cast<int>(direct->second.size());

    std::set<std::string> affected;
    std::vector<std::string> queue;
    if (direct != dependents.end()) {
        for (const std::string& id : direct->second) {
            if (affected.insert(id).second) {
                queue.push_back(id);
            }
        }
    }
    while (!queue.empty()) {
        const std::string current = queue.back();
        queue.pop_back();
        const auto it = dependents.find(current);
        if (it == dependents.end()) {
            continue;
        }
        for (const std::string& id : it->second) {
            if (affected.insert(id).second) {
                queue.push_back(id);
            }
        }
    }
    impact.affectedDependents.assign(affected.begin(), affected.end());
    impact.affectedDependentCount = static_cast<int>(affected.size());

    for (const std::string& id : affected) {
        const auto milestone = byId.find(id);
        if (milestone != byId.end()) {
            impact.downstreamRemainingEffort += milestone->second->remainingEffort;
        }
    }

    const auto timing = network.timings.find(milestoneId);
    impact.onCriticalPath = timing != network.timings.end() && timing->second.critical;
    impact.criticalPathThroughMilestone = criticalPathThrough(network, milestoneId);
    return impact;
}

ProgressRollup rollupProgress(const Project& project)
{
    ProgressRollup rollup;
    double weightedSum = 0.0;
    double weightTotal = 0.0;
    double plainSum = 0.0;
    double utilitySum = 0.0;

    for (const Milestone& milestone : project.milestones) {
        const double fraction = responsibilities::clampFraction(milestone.progressFraction);
        const double weight = milestone.plannedEffort.seconds() > 0
            ? static_cast<double>(milestone.plannedEffort.seconds())
            : 1.0;
        weightedSum += weight * fraction;
        weightTotal += weight;
        plainSum += fraction;
        utilitySum += weight * milestoneUtility(fraction, milestone.curve);
        rollup.remainingEffort += milestone.remainingEffort;
        if (milestoneThresholdReached(fraction, milestone.curve)) {
            ++rollup.milestonesAtThreshold;
        } else {
            rollup.allMilestoneThresholdsReached = false;
        }
        ++rollup.milestoneCount;
    }

    if (rollup.milestoneCount > 0 && weightTotal > 0.0) {
        rollup.effortWeightedFraction = weightedSum / weightTotal;
        rollup.unweightedFraction = plainSum / static_cast<double>(rollup.milestoneCount);
        rollup.utilityWeighted = utilitySum / weightTotal;
    } else {
        rollup.remainingEffort = project.remainingEffort;
    }
    return rollup;
}

} // namespace equilorien::projects
