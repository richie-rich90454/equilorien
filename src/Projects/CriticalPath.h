#pragma once

#include "Core/Types.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::projects {

// One node of a precedence network. Durations and timings are offsets from the
// project start, so no calendar or time zone is implied.
struct CpmActivity {
    std::string id;
    std::string name;
    core::Duration duration;
    // Finish-to-start predecessors by id.
    std::vector<std::string> predecessors;
    // Resources held while the activity runs. Used only for the
    // resource-constrained upper bound.
    std::vector<std::string> resourceIds;
};

struct CpmTiming {
    core::Duration earliestStart;
    core::Duration earliestFinish;
    core::Duration latestStart;
    core::Duration latestFinish;
    core::Duration totalFloat;
    bool critical{false};
};

enum class CpmStatus { Ok, DuplicateActivity, UnknownPredecessor, Cycle };

struct CpmOptions {
    // When resources are declared, CPM values remain precedence-based bounds
    // and a feasible resource-constrained schedule provides an upper bound.
    bool resourceConstrained{false};
    // Capacity per resource id. Missing ids have capacity 1.
    std::map<std::string, double> resourceCapacity;
};

struct CpmResult {
    CpmStatus status{CpmStatus::Ok};
    std::string errorMessage;
    std::vector<std::string> topologicalOrder;
    std::map<std::string, CpmTiming> timings;
    core::Duration projectDuration;
    // One deterministic critical chain, from a zero-slack start to a sink.
    std::vector<std::string> criticalPath;
    std::vector<std::string> cycleNodes;
    // False when resource constraints mean the CPM dates are only bounds.
    bool scheduleIsGuaranteed{true};
    // Makespan of a feasible greedy resource-constrained schedule (upper bound
    // on the best resource-constrained makespan). CPM duration is the lower
    // bound.
    std::optional<core::Duration> resourceConstrainedUpperBound;
    std::map<std::string, std::vector<std::string>> predecessors;
    std::map<std::string, std::vector<std::string>> successors;
    std::vector<std::string> notes;
};

[[nodiscard]] CpmResult computeCriticalPath(const std::vector<CpmActivity>& activities,
                                            const CpmOptions& options = {});
// Critical chain through one activity, or empty when the activity is not
// critical.
[[nodiscard]] std::vector<std::string> criticalPathThrough(const CpmResult& result,
                                                          const std::string& activityId);

} // namespace equilorien::projects
