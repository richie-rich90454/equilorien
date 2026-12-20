#pragma once

#include "Core/Types.h"

#include <atomic>
#include <chrono>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::coordination {

// A small rectangular assignment instance. Workers must each receive one
// distinct job; an ineligible pair is forbidden rather than merely expensive.
struct AssignmentInstance {
    static constexpr long long kIneligible = std::numeric_limits<long long>::max() / 4;

    int workers{0};
    int jobs{0};
    // Row-major cost[worker * jobs + job]. Missing entries are ineligible.
    std::vector<long long> cost;

    [[nodiscard]] long long costAt(int worker, int job) const;
    [[nodiscard]] bool eligible(int worker, int job) const;
};

struct BranchAndBoundBudget {
    // Hard node limit. Deterministic, so tests do not depend on wall time.
    int maxNodes{200000};
    // Optional wall-clock limit in addition to the node limit.
    std::optional<std::chrono::steady_clock::time_point> deadline;
    // Optional cooperative cancellation flag.
    std::shared_ptr<std::atomic_bool> cancelFlag;
};

struct AssignmentBranchAndBoundResult {
    core::SolverStatus status{core::SolverStatus::NoFeasibleWithinLimit};
    // worker -> job, or -1 when no complete assignment was found.
    std::vector<int> assignment;
    long long cost{0};
    // Best proven lower bound on the optimal cost. Equals cost when optimal.
    long long lowerBound{0};
    int nodesExplored{0};
    bool provenOptimal{false};
};

// Depth-first branch and bound with deterministic ordering (workers in index
// order, jobs by ascending cost then index) and a simple admissible bound: the
// assigned cost plus, for every remaining worker, its cheapest still-unused
// eligible job. Reports FeasibleWithBound (not optimal) when the budget stops
// the search with an incumbent, and NoFeasibleWithinLimit when it stops
// without one.
[[nodiscard]] AssignmentBranchAndBoundResult solveAssignmentBranchAndBound(
    const AssignmentInstance& instance, const BranchAndBoundBudget& budget = {});

} // namespace equilorien::coordination
