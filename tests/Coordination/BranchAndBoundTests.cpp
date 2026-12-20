#include "TestHarness.h"

#include "Coordination/BranchAndBound.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

using namespace equilorien::coordination;
namespace core = equilorien::core;

namespace {

std::optional<long long> bruteForce(const AssignmentInstance& instance)
{
    std::vector<int> used(static_cast<std::size_t>(instance.jobs), 0);
    long long best = AssignmentInstance::kIneligible;
    const auto recurse = [&](auto&& self, int worker, long long cost) -> void {
        if (worker == instance.workers) {
            best = std::min(best, cost);
            return;
        }
        for (int job = 0; job < instance.jobs; ++job) {
            if (used[static_cast<std::size_t>(job)] != 0 || !instance.eligible(worker, job)) {
                continue;
            }
            used[static_cast<std::size_t>(job)] = 1;
            self(self, worker + 1, cost + instance.costAt(worker, job));
            used[static_cast<std::size_t>(job)] = 0;
        }
    };
    recurse(recurse, 0, 0);
    if (best >= AssignmentInstance::kIneligible) {
        return std::nullopt;
    }
    return best;
}

AssignmentInstance randomInstance(int size, std::uint64_t& state)
{
    auto next = [&state]() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state >> 33;
    };
    AssignmentInstance instance;
    instance.workers = size;
    instance.jobs = size;
    instance.cost.resize(static_cast<std::size_t>(size) * size);
    for (auto& value : instance.cost) {
        const int roll = static_cast<int>(next() % 10);
        value = roll < 2 ? AssignmentInstance::kIneligible : static_cast<long long>(next() % 20);
    }
    return instance;
}

} // namespace

TEST(branch_and_bound_matches_brute_force_on_small_instances)
{
    std::uint64_t state = 12345;
    for (int trial = 0; trial < 30; ++trial) {
        const int size = 3 + trial % 3; // 3..5
        const AssignmentInstance instance = randomInstance(size, state);
        const auto optimum = bruteForce(instance);
        const auto result = solveAssignmentBranchAndBound(instance, BranchAndBoundBudget{});

        if (!optimum) {
            EXPECT_EQ(result.status, core::SolverStatus::Infeasible);
            continue;
        }
        EXPECT_EQ(result.status, core::SolverStatus::ProvenOptimal);
        EXPECT_TRUE(result.provenOptimal);
        EXPECT_EQ(result.cost, *optimum);
        EXPECT_EQ(result.lowerBound, *optimum);
        // The returned assignment must actually achieve the reported cost.
        long long check = 0;
        for (int worker = 0; worker < instance.workers; ++worker) {
            const int job = result.assignment[static_cast<std::size_t>(worker)];
            EXPECT_TRUE(job >= 0);
            check += instance.costAt(worker, job);
        }
        EXPECT_EQ(check, result.cost);
    }
}

TEST(branch_and_bound_respects_node_budget)
{
    AssignmentInstance instance;
    instance.workers = 6;
    instance.jobs = 6;
    instance.cost.assign(36, 0);
    for (int worker = 0; worker < 6; ++worker) {
        for (int job = 0; job < 6; ++job) {
            instance.cost[static_cast<std::size_t>(worker) * 6 + job] =
                static_cast<long long>((worker * 7 + job * 3) % 11);
        }
    }
    BranchAndBoundBudget budget;
    budget.maxNodes = 2;
    const auto result = solveAssignmentBranchAndBound(instance, budget);
    EXPECT_FALSE(result.provenOptimal);
    EXPECT_TRUE(result.status == core::SolverStatus::FeasibleWithBound
                || result.status == core::SolverStatus::NoFeasibleWithinLimit);
    EXPECT_TRUE(result.lowerBound <= result.cost);
}

TEST(branch_and_bound_reports_cancellation)
{
    AssignmentInstance instance;
    instance.workers = 4;
    instance.jobs = 4;
    instance.cost.assign(16, 1);
    auto flag = std::make_shared<std::atomic_bool>(true);
    BranchAndBoundBudget budget;
    budget.cancelFlag = flag;
    const auto result = solveAssignmentBranchAndBound(instance, budget);
    EXPECT_EQ(result.status, core::SolverStatus::Cancelled);
}

TEST(branch_and_bound_proves_infeasibility)
{
    AssignmentInstance instance;
    instance.workers = 2;
    instance.jobs = 2;
    instance.cost = {0, AssignmentInstance::kIneligible,
                     0, AssignmentInstance::kIneligible};
    const auto result = solveAssignmentBranchAndBound(instance);
    EXPECT_EQ(result.status, core::SolverStatus::Infeasible);
    EXPECT_FALSE(result.provenOptimal);
}
