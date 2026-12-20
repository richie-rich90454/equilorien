#include "Coordination/Matching.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace equilorien::coordination {

namespace {

constexpr long long kInfinity = std::numeric_limits<long long>::max() / 4;
constexpr int kDefaultAugmentations = 1'000'000;

struct ResidualArc {
    int to{0};
    int reverseIndex{0};
    int capacity{0};
    long long cost{0};
    int originalEdge{-1};
    bool reverse{false};
};

} // namespace

MinCostFlow::MinCostFlow(int nodeCount) : nodeCount_(nodeCount < 0 ? 0 : nodeCount) {}

int MinCostFlow::addEdge(int from, int to, int capacity, long long cost)
{
    const int index = static_cast<int>(edges_.size());
    edges_.push_back(FlowEdge{from, to, capacity, cost});
    return index;
}

FlowResult MinCostFlow::solve(int source, int sink, int desiredFlow, FlowBudget budget) const
{
    FlowResult result;
    result.flowPerEdge.assign(edges_.size(), 0);
    result.flowPerEdge.shrink_to_fit();

    if (nodeCount_ <= 0 || source < 0 || sink < 0 || source >= nodeCount_ || sink >= nodeCount_
        || source == sink || desiredFlow < 0) {
        result.status = core::SolverStatus::InvalidInput;
        result.bound = "invalid flow network or requested flow";
        return result;
    }

    std::vector<std::vector<ResidualArc>> adjacency(static_cast<std::size_t>(nodeCount_));
    for (int index = 0; index < static_cast<int>(edges_.size()); ++index) {
        const FlowEdge& edge = edges_[static_cast<std::size_t>(index)];
        if (edge.from < 0 || edge.to < 0 || edge.from >= nodeCount_ || edge.to >= nodeCount_) {
            result.status = core::SolverStatus::InvalidInput;
            result.bound = "edge endpoint outside the network";
            return result;
        }
        if (edge.capacity <= 0) {
            continue;
        }
        const int forwardIndex = static_cast<int>(adjacency[static_cast<std::size_t>(edge.to)].size());
        const int reverseIndex = static_cast<int>(adjacency[static_cast<std::size_t>(edge.from)].size());
        adjacency[static_cast<std::size_t>(edge.from)].push_back(
            ResidualArc{edge.to, forwardIndex, edge.capacity, edge.cost, index, false});
        adjacency[static_cast<std::size_t>(edge.to)].push_back(
            ResidualArc{edge.from, reverseIndex, 0, -edge.cost, index, true});
    }

    const int limit = budget.maxAugmentations > 0 ? budget.maxAugmentations : kDefaultAugmentations;
    int augmentations = 0;
    bool budgetExhausted = false;

    while (result.flow < desiredFlow) {
        if (augmentations >= limit) {
            budgetExhausted = true;
            break;
        }

        std::vector<long long> distance(static_cast<std::size_t>(nodeCount_), kInfinity);
        std::vector<int> parentNode(static_cast<std::size_t>(nodeCount_), -1);
        std::vector<int> parentArc(static_cast<std::size_t>(nodeCount_), -1);
        distance[static_cast<std::size_t>(source)] = 0;

        // Bellman-Ford, relaxing all arcs in a stable order.
        for (int round = 0; round < nodeCount_ - 1; ++round) {
            bool changed = false;
            for (int node = 0; node < nodeCount_; ++node) {
                if (distance[static_cast<std::size_t>(node)] >= kInfinity) {
                    continue;
                }
                const auto& arcs = adjacency[static_cast<std::size_t>(node)];
                for (int arcIndex = 0; arcIndex < static_cast<int>(arcs.size()); ++arcIndex) {
                    const ResidualArc& arc = arcs[static_cast<std::size_t>(arcIndex)];
                    if (arc.capacity <= 0) {
                        continue;
                    }
                    const long long candidate =
                        distance[static_cast<std::size_t>(node)] + arc.cost;
                    if (candidate < distance[static_cast<std::size_t>(arc.to)]) {
                        distance[static_cast<std::size_t>(arc.to)] = candidate;
                        parentNode[static_cast<std::size_t>(arc.to)] = node;
                        parentArc[static_cast<std::size_t>(arc.to)] = arcIndex;
                        changed = true;
                    }
                }
            }
            if (!changed) {
                break;
            }
        }

        if (distance[static_cast<std::size_t>(sink)] >= kInfinity) {
            break; // no more augmenting path
        }

        int bottleneck = desiredFlow - result.flow;
        for (int node = sink; node != source; node = parentNode[static_cast<std::size_t>(node)]) {
            const int previous = parentNode[static_cast<std::size_t>(node)];
            if (previous < 0) {
                bottleneck = 0;
                break;
            }
            const ResidualArc& arc =
                adjacency[static_cast<std::size_t>(previous)][static_cast<std::size_t>(
                    parentArc[static_cast<std::size_t>(node)])];
            bottleneck = std::min(bottleneck, arc.capacity);
        }
        if (bottleneck <= 0) {
            break;
        }

        for (int node = sink; node != source; node = parentNode[static_cast<std::size_t>(node)]) {
            const int previous = parentNode[static_cast<std::size_t>(node)];
            const int arcIndex = parentArc[static_cast<std::size_t>(node)];
            ResidualArc& arc = adjacency[static_cast<std::size_t>(previous)][static_cast<std::size_t>(arcIndex)];
            arc.capacity -= bottleneck;
            adjacency[static_cast<std::size_t>(arc.to)][static_cast<std::size_t>(arc.reverseIndex)].capacity +=
                bottleneck;
            if (arc.originalEdge >= 0) {
                // A forward residual arc increases flow on its original edge;
                // the paired reverse arc decreases it.
                if (!arc.reverse) {
                    result.flowPerEdge[static_cast<std::size_t>(arc.originalEdge)] += bottleneck;
                } else {
                    result.flowPerEdge[static_cast<std::size_t>(arc.originalEdge)] -= bottleneck;
                }
            }
        }

        result.flow += bottleneck;
        result.cost += static_cast<long long>(bottleneck) * distance[static_cast<std::size_t>(sink)];
        ++augmentations;
    }

    if (budgetExhausted) {
        result.status = result.flow > 0 ? core::SolverStatus::FeasibleWithBound
                                       : core::SolverStatus::NoFeasibleWithinLimit;
        result.optimal = false;
        result.bound = "augmentation limit reached after " + std::to_string(augmentations)
                       + " augmentations; the current flow is feasible but its optimality for the "
                         "requested amount is not established";
        return result;
    }

    result.optimal = true;
    if (result.flow >= desiredFlow) {
        result.status = core::SolverStatus::ProvenOptimal;
        result.bound = "minimum cost " + std::to_string(result.cost) + " for the requested flow "
                       + std::to_string(desiredFlow);
    } else if (result.flow > 0) {
        result.status = core::SolverStatus::FeasibleWithBound;
        result.bound = "maximum flow is " + std::to_string(result.flow) + " (proven); its minimum cost is "
                       + std::to_string(result.cost);
    } else {
        result.status = core::SolverStatus::Infeasible;
        result.bound = "no path from source to sink exists";
    }
    return result;
}

bool MatchingProblem::eligible(int left, int right) const
{
    return costAt(left, right) < kIneligible;
}

long long MatchingProblem::costAt(int left, int right) const
{
    if (left < 0 || right < 0 || left >= leftCount || right >= rightCount) {
        return kIneligible;
    }
    const std::size_t index = static_cast<std::size_t>(left) * static_cast<std::size_t>(rightCount)
                              + static_cast<std::size_t>(right);
    return index < cost.size() ? cost[index] : kIneligible;
}

MatchingResult solveMinCostMatching(const MatchingProblem& problem, FlowBudget budget)
{
    MatchingResult result;
    result.assignment.assign(static_cast<std::size_t>(std::max(0, problem.leftCount)), -1);
    result.rightLoad.assign(static_cast<std::size_t>(std::max(0, problem.rightCount)), 0);

    if (problem.leftCount < 0 || problem.rightCount < 0) {
        result.status = core::SolverStatus::InvalidInput;
        result.bound = "negative item count";
        return result;
    }
    if (problem.leftCount == 0) {
        result.status = core::SolverStatus::ProvenOptimal;
        result.optimal = true;
        result.bound = "nothing to assign";
        return result;
    }
    if (problem.rightCount == 0) {
        result.status = core::SolverStatus::Infeasible;
        result.optimal = true;
        result.bound = "no right-hand items exist";
        return result;
    }

    const int source = 0;
    const int leftBase = 1;
    const int rightBase = leftBase + problem.leftCount;
    const int sink = rightBase + problem.rightCount;
    MinCostFlow network(sink + 1);

    for (int left = 0; left < problem.leftCount; ++left) {
        network.addEdge(source, leftBase + left, 1, 0);
    }
    std::vector<int> pairEdge(static_cast<std::size_t>(problem.leftCount) * problem.rightCount, -1);
    for (int left = 0; left < problem.leftCount; ++left) {
        for (int right = 0; right < problem.rightCount; ++right) {
            if (!problem.eligible(left, right)) {
                continue;
            }
            const int edge = network.addEdge(leftBase + left, rightBase + right, 1, problem.costAt(left, right));
            pairEdge[static_cast<std::size_t>(left) * problem.rightCount + right] = edge;
        }
    }
    for (int right = 0; right < problem.rightCount; ++right) {
        int capacity = 1;
        if (static_cast<std::size_t>(right) < problem.rightCapacity.size()) {
            capacity = problem.rightCapacity[static_cast<std::size_t>(right)];
        }
        if (capacity > 0) {
            network.addEdge(rightBase + right, sink, capacity, 0);
        }
    }

    const FlowResult flow = network.solve(source, sink, problem.leftCount, budget);
    result.cost = flow.cost;
    result.bound = flow.bound;
    result.optimal = flow.optimal;

    const std::vector<FlowEdge>& edges = network.edges();
    for (int left = 0; left < problem.leftCount; ++left) {
        for (int right = 0; right < problem.rightCount; ++right) {
            const int edge = pairEdge[static_cast<std::size_t>(left) * problem.rightCount + right];
            if (edge < 0) {
                continue;
            }
            if (flow.flowPerEdge[static_cast<std::size_t>(edge)] > 0
                && edges[static_cast<std::size_t>(edge)].from == leftBase + left) {
                result.assignment[static_cast<std::size_t>(left)] = right;
                ++result.rightLoad[static_cast<std::size_t>(right)];
                break;
            }
        }
    }

    switch (flow.status) {
    case core::SolverStatus::ProvenOptimal:
        result.status = core::SolverStatus::ProvenOptimal;
        break;
    case core::SolverStatus::FeasibleWithBound:
        result.status = core::SolverStatus::FeasibleWithBound;
        break;
    case core::SolverStatus::Infeasible:
        result.status = core::SolverStatus::Infeasible;
        break;
    default:
        result.status = core::SolverStatus::NoFeasibleWithinLimit;
        break;
    }
    return result;
}

} // namespace equilorien::coordination
