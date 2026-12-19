#pragma once

#include "Core/Types.h"
#include "Projects/CriticalPath.h"
#include "Projects/Milestone.h"
#include "Projects/Project.h"

#include <string>
#include <vector>

namespace equilorien::projects {

// A milestone that blocks several participants is a dependency-impact signal.
struct MilestoneImpact {
    std::string milestoneId;
    int directDependents{0};
    int affectedDependentCount{0};
    std::vector<std::string> affectedDependents;
    bool onCriticalPath{false};
    std::vector<std::string> criticalPathThroughMilestone;
    // Remaining effort of all transitively affected dependents.
    core::Duration downstreamRemainingEffort;
};

struct ProgressRollup {
    // Weighted by planned effort, not by milestone count.
    double effortWeightedFraction{0.0};
    double unweightedFraction{0.0};
    core::Duration remainingEffort;
    // Effort-weighted mean of the milestone completion curves.
    double utilityWeighted{0.0};
    int milestoneCount{0};
    int milestonesAtThreshold{0};
    bool allMilestoneThresholdsReached{true};
};

// Builds the precedence network from a project's milestones and resources.
[[nodiscard]] CpmResult milestoneNetwork(const Project& project);

[[nodiscard]] MilestoneImpact analyzeMilestoneImpact(const Project& project, const std::string& milestoneId,
                                                     const CpmResult& network);

[[nodiscard]] ProgressRollup rollupProgress(const Project& project);

} // namespace equilorien::projects
