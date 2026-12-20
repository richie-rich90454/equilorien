#pragma once

#include "Core/Types.h"

#include <limits>
#include <string>
#include <vector>

namespace equilorien::coordination {

// A single arc of a min-cost flow network.
struct FlowEdge {
    int from{0};
    int to{0};
    int capacity{0};
    long long cost{0};
};

// Search limit for the successive-shortest-path loop. Zero means "no explicit
// limit" and is normalised to a large default.
struct FlowBudget {
    int maxAugmentations{0};
};

struct FlowResult {
    core::SolverStatus status{core::SolverStatus::NoFeasibleWithinLimit};
    int flow{0};
    long long cost{0};
    // Units of flow on each edge, parallel to the edges added to MinCostFlow.
    std::vector<int> flowPerEdge;
    // True when the requested flow was reached and the result is the minimum
    // cost for it (or the maximum flow was computed exactly when it was not).
    bool optimal{false};
    std::string bound;
};

// Successive shortest paths with Bellman-Ford. Deterministic: nodes and arcs
// are scanned in insertion order. Costs may be negative; the graph must not
// contain a reachable negative cycle.
class MinCostFlow {
public:
    explicit MinCostFlow(int nodeCount);

    // Returns the edge index used by FlowResult::flowPerEdge.
    int addEdge(int from, int to, int capacity, long long cost);

    [[nodiscard]] FlowResult solve(int source, int sink, int desiredFlow, FlowBudget budget = {}) const;

    [[nodiscard]] int nodeCount() const noexcept { return nodeCount_; }
    [[nodiscard]] const std::vector<FlowEdge>& edges() const noexcept { return edges_; }

private:
    int nodeCount_{0};
    std::vector<FlowEdge> edges_;
};

// Minimum-cost assignment of left items to right items. Each left item is
// assigned at most once; a right item can take up to rightCapacity units. This
// is the model used for tutor->student and room assignment.
struct MatchingProblem {
    static constexpr long long kIneligible = std::numeric_limits<long long>::max() / 4;

    int leftCount{0};
    int rightCount{0};
    // Row-major cost[left * rightCount + right]. Use kIneligible to forbid.
    std::vector<long long> cost;
    // Empty means capacity 1 for every right item.
    std::vector<int> rightCapacity;

    [[nodiscard]] bool eligible(int left, int right) const;
    [[nodiscard]] long long costAt(int left, int right) const;
};

struct MatchingResult {
    core::SolverStatus status{core::SolverStatus::NoFeasibleWithinLimit};
    // left -> right, or -1 when the left item could not be matched.
    std::vector<int> assignment;
    std::vector<int> rightLoad;
    long long cost{0};
    // True when the solver reached an exact optimum for the modelled problem
    // (complete matching when one exists, otherwise maximum cardinality).
    bool optimal{false};
    std::string bound;
};

[[nodiscard]] MatchingResult solveMinCostMatching(const MatchingProblem& problem, FlowBudget budget = {});

} // namespace equilorien::coordination
