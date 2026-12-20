#include "Coordination/BranchAndBound.h"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <utility>

namespace equilorien::coordination {

namespace {

constexpr long long kInfinity = AssignmentInstance::kIneligible;

struct Search {
    const AssignmentInstance& instance;
    const BranchAndBoundBudget& budget;

    std::vector<int> current;
    std::vector<char> jobUsed;
    std::vector<int> best;
    long long bestCost{kInfinity};
    long long pendingBound{kInfinity};
    int nodes{0};
    bool stopped{false};
    bool cancelled{false};

    Search(const AssignmentInstance& value, const BranchAndBoundBudget& limits)
        : instance(value), budget(limits),
          current(static_cast<std::size_t>(std::max(0, value.workers)), -1),
          jobUsed(static_cast<std::size_t>(std::max(0, value.jobs)), 0)
    {
    }

    [[nodiscard]] bool cancelRequested() const
    {
        return budget.cancelFlag != nullptr && budget.cancelFlag->load(std::memory_order_relaxed);
    }

    [[nodiscard]] bool deadlineReached() const
    {
        return budget.deadline.has_value() && std::chrono::steady_clock::now() >= *budget.deadline;
    }

    // Admissible bound for the subtree rooted at `worker`: cost already spent
    // plus the cheapest unused eligible job for every remaining worker.
    [[nodiscard]] long long lowerBound(int worker, long long assignedCost) const
    {
        long long bound = assignedCost;
        for (int next = worker; next < instance.workers; ++next) {
            long long cheapest = kInfinity;
            for (int job = 0; job < instance.jobs; ++job) {
                if (jobUsed[static_cast<std::size_t>(job)] != 0) {
                    continue;
                }
                const long long value = instance.costAt(next, job);
                if (value < cheapest) {
                    cheapest = value;
                }
            }
            if (cheapest >= kInfinity) {
                return kInfinity;
            }
            bound += cheapest;
        }
        return bound;
    }

    void run(int worker, long long assignedCost)
    {
        if (stopped) {
            return;
        }
        if (nodes >= budget.maxNodes || cancelRequested() || deadlineReached()) {
            stopped = true;
            cancelled = cancelRequested();
            return;
        }
        if (worker == instance.workers) {
            if (assignedCost < bestCost) {
                bestCost = assignedCost;
                best = current;
            }
            return;
        }

        ++nodes;
        const long long bound = lowerBound(worker, assignedCost);
        if (bound >= bestCost) {
            return;
        }

        std::vector<int> order;
        order.reserve(static_cast<std::size_t>(instance.jobs));
        for (int job = 0; job < instance.jobs; ++job) {
            if (jobUsed[static_cast<std::size_t>(job)] == 0 && instance.eligible(worker, job)) {
                order.push_back(job);
            }
        }
        std::sort(order.begin(), order.end(), [&](int left, int right) {
            const long long leftCost = instance.costAt(worker, left);
            const long long rightCost = instance.costAt(worker, right);
            if (leftCost != rightCost) {
                return leftCost < rightCost;
            }
            return left < right;
        });

        for (const int job : order) {
            current[static_cast<std::size_t>(worker)] = job;
            jobUsed[static_cast<std::size_t>(job)] = 1;
            run(worker + 1, assignedCost + instance.costAt(worker, job));
            jobUsed[static_cast<std::size_t>(job)] = 0;
            current[static_cast<std::size_t>(worker)] = -1;
            if (stopped) {
                // Remember the best proven bound of the abandoned subtree.
                pendingBound = std::min(pendingBound, lowerBound(worker, assignedCost));
                return;
            }
        }
    }
};

} // namespace

long long AssignmentInstance::costAt(int worker, int job) const
{
    if (worker < 0 || job < 0 || worker >= workers || job >= jobs) {
        return kIneligible;
    }
    const std::size_t index = static_cast<std::size_t>(worker) * static_cast<std::size_t>(jobs)
                              + static_cast<std::size_t>(job);
    return index < cost.size() ? cost[index] : kIneligible;
}

bool AssignmentInstance::eligible(int worker, int job) const
{
    return costAt(worker, job) < kIneligible;
}

AssignmentBranchAndBoundResult solveAssignmentBranchAndBound(const AssignmentInstance& instance,
                                                              const BranchAndBoundBudget& budget)
{
    AssignmentBranchAndBoundResult result;
    result.assignment.assign(static_cast<std::size_t>(std::max(0, instance.workers)), -1);

    if (instance.workers < 0 || instance.jobs < 0) {
        result.status = core::SolverStatus::InvalidInput;
        return result;
    }
    if (instance.workers == 0) {
        result.status = core::SolverStatus::ProvenOptimal;
        result.provenOptimal = true;
        result.cost = 0;
        result.lowerBound = 0;
        return result;
    }
    if (budget.maxNodes <= 0) {
        result.status = core::SolverStatus::NoFeasibleWithinLimit;
        return result;
    }

    Search search(instance, budget);
    search.run(0, 0);
    result.nodesExplored = search.nodes;

    if (!search.best.empty()) {
        result.assignment = search.best;
        result.cost = search.bestCost;
    }

    if (search.stopped) {
        if (search.cancelled) {
            result.status = core::SolverStatus::Cancelled;
            result.lowerBound = search.bestCost < kInfinity ? search.bestCost : 0;
        } else if (search.best.empty()) {
            result.status = core::SolverStatus::NoFeasibleWithinLimit;
            result.lowerBound = 0;
        } else {
            result.status = core::SolverStatus::FeasibleWithBound;
            result.lowerBound = search.pendingBound < kInfinity ? search.pendingBound : search.bestCost;
        }
        return result;
    }

    if (search.best.empty()) {
        result.status = core::SolverStatus::Infeasible;
        result.lowerBound = 0;
        return result;
    }

    result.status = core::SolverStatus::ProvenOptimal;
    result.provenOptimal = true;
    result.lowerBound = result.cost;
    return result;
}

} // namespace equilorien::coordination
