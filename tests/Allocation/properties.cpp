// Randomized invariant tests for the allocation solvers. A fixed seed keeps
// failures reproducible; the properties are what matter, not particular values.

#include "TestHarness.h"

#include "Allocation/Allocator.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::allocation;

namespace {

struct Rng {
    std::uint64_t state{0x9E3779B97F4A7C15ULL};

    std::uint64_t next()
    {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state >> 33;
    }

    int range(int low, int high)
    {
        return low + static_cast<int>(next() % static_cast<std::uint64_t>(high - low + 1));
    }

    double uniform()
    {
        return static_cast<double>(next() % 1'000'000) / 1'000'000.0;
    }
};

BenefitFunction tableBenefit(const std::map<std::string, std::vector<double>>& tables)
{
    return [tables](const AllocationCandidate& candidate, core::Duration effort) {
        const auto found = tables.find(candidate.id);
        if (found == tables.end()) {
            return 0.0;
        }
        const auto blocks = static_cast<std::size_t>(std::max(0.0, effort.minutes() / 15.0));
        double total = 0.0;
        for (std::size_t i = 0; i < blocks && i < found->second.size(); ++i) {
            total += found->second[i];
        }
        return total;
    };
}

} // namespace

TEST(allocator_invariants_hold_for_random_instances)
{
    Rng rng;
    for (int instance = 0; instance < 300; ++instance) {
        AllocationProblem problem;
        const int candidateCount = rng.range(1, 4);
        std::map<std::string, std::vector<double>> tables;
        int totalMaximumMinutes = 0;
        for (int i = 0; i < candidateCount; ++i) {
            const std::string id = "candidate-" + std::to_string(i);
            const int blocks = rng.range(1, 5);
            const int minimumBlocks = rng.range(0, 1);
            AllocationCandidate candidate{
                id,
                id,
                "test",
                "",
                core::Duration::fromMinutes(minimumBlocks * 15),
                core::Duration::fromMinutes(blocks * 15),
                core::Duration::fromMinutes(15),
                minimumBlocks > 0,
                1.0};
            problem.candidates.push_back(candidate);
            totalMaximumMinutes += blocks * 15;

            std::vector<double> values;
            for (int b = 0; b < blocks; ++b) {
                values.push_back(rng.uniform() * 10.0);
            }
            tables[id] = values;
        }
        problem.budget = core::Duration::fromMinutes(rng.range(0, totalMaximumMinutes + 15));
        const BenefitFunction benefit = tableBenefit(tables);

        const AllocationResult dynamic = solveDynamicProgram(problem, benefit);
        const AllocationResult marginal = solveMarginal(problem, benefit);

        if (dynamic.status == core::SolverStatus::Infeasible) {
            EXPECT_TRUE(marginal.status == core::SolverStatus::Infeasible);
            continue;
        }
        EXPECT_TRUE(dynamic.status == core::SolverStatus::ProvenOptimal);
        EXPECT_EQ(dynamic.entries.size(), static_cast<std::size_t>(candidateCount));

        core::Duration used{};
        for (const auto& entry : dynamic.entries) {
            const auto candidate = std::find_if(
                problem.candidates.begin(),
                problem.candidates.end(),
                [&](const AllocationCandidate& c) { return c.id == entry.candidateId; });
            EXPECT_TRUE(candidate != problem.candidates.end());
            EXPECT_TRUE(entry.allocated >= candidate->effectiveMinimum());
            EXPECT_TRUE(entry.allocated <= candidate->maximum);
            EXPECT_EQ((entry.allocated - candidate->effectiveMinimum()).seconds() % candidate->increment.seconds(), std::int64_t{0});
            used += entry.allocated;
        }
        EXPECT_TRUE(used <= problem.budget);

        // The exact solver can never do worse than the greedy heuristic.
        EXPECT_TRUE(dynamic.objectiveValue >= marginal.objectiveValue - 1e-9);

        // Determinism: the same input produces the same plan.
        const AllocationResult again = solveDynamicProgram(problem, benefit);
        EXPECT_NEAR(again.objectiveValue, dynamic.objectiveValue, 1e-12);
        EXPECT_EQ(again.entries.size(), dynamic.entries.size());
        for (std::size_t i = 0; i < again.entries.size(); ++i) {
            EXPECT_EQ(again.entries[i].allocated.seconds(), dynamic.entries[i].allocated.seconds());
        }
    }
}

TEST(value_function_is_monotone_on_random_instances)
{
    Rng rng;
    for (int instance = 0; instance < 100; ++instance) {
        AllocationProblem problem;
        std::map<std::string, std::vector<double>> tables;
        for (int i = 0; i < 3; ++i) {
            const std::string id = "c" + std::to_string(i);
            problem.candidates.push_back(AllocationCandidate{
                id,
                id,
                "test",
                "",
                core::Duration{},
                core::Duration::fromMinutes(60),
                core::Duration::fromMinutes(15),
                false,
                1.0});
            tables[id] = {rng.uniform() * 5.0, rng.uniform() * 5.0, rng.uniform() * 5.0, rng.uniform() * 5.0};
        }
        problem.budget = core::Duration::fromMinutes(120);
        const AllocationResult result = solveDynamicProgram(problem, tableBenefit(tables));
        EXPECT_TRUE(result.status == core::SolverStatus::ProvenOptimal);
        for (std::size_t i = 1; i < result.valueFunction.size(); ++i) {
            EXPECT_TRUE(result.valueFunction[i].second >= result.valueFunction[i - 1].second - 1e-9);
        }
    }
}
