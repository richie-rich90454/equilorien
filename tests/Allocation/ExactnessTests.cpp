// Differential tests for the allocation solvers: the exact dynamic programs
// are compared with exhaustive enumeration on small instances, plus the
// structural properties (budget monotonicity, determinism, grouped vs
// independent collapse). Fixed seeds keep every run reproducible.

#include "TestHarness.h"

#include "Allocation/Allocator.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::allocation;

namespace {

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_ >> 33;
    }

    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<std::uint64_t>(high - low + 1)); }

    double uniform() { return static_cast<double>(next() % 1'000'000) / 1'000'000.0; }

private:
    std::uint64_t state_;
};

// The exact set of efforts a candidate can take, matching the solver's own
// option enumeration (effective minimum, then whole increments up to maximum).
std::vector<core::Duration> optionsOf(const AllocationCandidate& candidate)
{
    std::vector<core::Duration> options;
    for (core::Duration effort = candidate.effectiveMinimum(); effort <= candidate.maximum;
         effort += candidate.increment) {
        options.push_back(effort);
    }
    return options;
}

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

GroupBenefitFunction tableGroupBenefit(const std::map<std::string, std::vector<double>>& tables)
{
    return [tables](const std::string& groupId, core::Duration total) {
        const auto found = tables.find(groupId);
        if (found == tables.end()) {
            return 0.0;
        }
        const auto blocks = static_cast<std::size_t>(std::max(0.0, total.minutes() / 15.0));
        double value = 0.0;
        for (std::size_t i = 0; i < blocks && i < found->second.size(); ++i) {
            value += found->second[i];
        }
        return value;
    };
}

double bruteForceIndependent(const AllocationProblem& problem, const BenefitFunction& benefit)
{
    double best = -std::numeric_limits<double>::infinity();
    std::function<void(std::size_t, std::int64_t, double)> visit = [&](std::size_t index, std::int64_t used,
                                                                      double value) {
        if (index == problem.candidates.size()) {
            best = std::max(best, value);
            return;
        }
        for (const core::Duration effort : optionsOf(problem.candidates[index])) {
            if (used + effort.seconds() > problem.budget.seconds()) {
                continue;
            }
            visit(index + 1, used + effort.seconds(), value + benefit(problem.candidates[index], effort));
        }
    };
    visit(0, 0, 0.0);
    return best;
}

double bruteForceGrouped(const AllocationProblem& problem, const BenefitFunction& benefit,
                         const GroupBenefitFunction& groupBenefit)
{
    double best = -std::numeric_limits<double>::infinity();
    std::map<std::string, core::Duration> totals;
    std::function<void(std::size_t, std::int64_t, double)> visit = [&](std::size_t index, std::int64_t used,
                                                                      double value) {
        if (index == problem.candidates.size()) {
            double total = value;
            for (const auto& [groupId, effort] : totals) {
                total += groupBenefit(groupId, effort);
            }
            best = std::max(best, total);
            return;
        }
        const AllocationCandidate& candidate = problem.candidates[index];
        for (const core::Duration effort : optionsOf(candidate)) {
            if (used + effort.seconds() > problem.budget.seconds()) {
                continue;
            }
            const bool grouped = !candidate.groupId.empty();
            if (grouped) {
                totals[candidate.groupId] += effort;
            }
            visit(index + 1, used + effort.seconds(),
                  grouped ? value : value + benefit(candidate, effort));
            if (grouped) {
                totals[candidate.groupId] -= effort;
            }
        }
    };
    visit(0, 0, 0.0);
    return best;
}

AllocationCandidate candidate(std::string id, int minimumBlocks, int maximumBlocks, std::string group = {})
{
    return AllocationCandidate{
        id, id, "test", std::move(group), core::Duration::fromMinutes(minimumBlocks * 15),
        core::Duration::fromMinutes(maximumBlocks * 15), core::Duration::fromMinutes(15), minimumBlocks > 0, 1.0};
}

} // namespace

TEST(dynamic_program_matches_brute_force_on_random_instances)
{
    Rng rng{0xA110C};
    for (int instance = 0; instance < 200; ++instance) {
        AllocationProblem problem;
        std::map<std::string, std::vector<double>> tables;
        int maximumMinutes = 0;
        const int candidateCount = rng.range(1, 3);
        for (int i = 0; i < candidateCount; ++i) {
            const std::string id = "c" + std::to_string(i);
            const int blocks = rng.range(1, 4);
            problem.candidates.push_back(candidate(id, rng.range(0, 1), blocks));
            maximumMinutes += blocks * 15;
            std::vector<double> values;
            for (int b = 0; b < blocks; ++b) {
                // Deliberately non-concave so the greedy heuristic is not exact.
                values.push_back(rng.uniform() * 10.0);
            }
            tables[id] = values;
        }
        problem.budget = core::Duration::fromMinutes(rng.range(0, maximumMinutes + 15));
        const BenefitFunction benefit = tableBenefit(tables);

        const AllocationResult solved = solveDynamicProgram(problem, benefit);
        const double reference = bruteForceIndependent(problem, benefit);
        if (std::isinf(reference) && reference < 0) {
            EXPECT_TRUE(solved.status == core::SolverStatus::Infeasible);
            continue;
        }
        EXPECT_TRUE(solved.status == core::SolverStatus::ProvenOptimal);
        EXPECT_NEAR(solved.objectiveValue, reference, 1e-9);
    }
}

TEST(budget_monotonicity_for_the_exact_solver)
{
    Rng rng{0xB0D6E};
    for (int instance = 0; instance < 100; ++instance) {
        AllocationProblem problem;
        std::map<std::string, std::vector<double>> tables;
        for (int i = 0; i < 3; ++i) {
            const std::string id = "c" + std::to_string(i);
            problem.candidates.push_back(candidate(id, 0, 4));
            tables[id] = {rng.uniform() * 5.0, rng.uniform() * 5.0, rng.uniform() * 5.0, rng.uniform() * 5.0};
        }
        const BenefitFunction benefit = tableBenefit(tables);
        double previous = -std::numeric_limits<double>::infinity();
        for (int minutes = 0; minutes <= 180; minutes += 15) {
            problem.budget = core::Duration::fromMinutes(minutes);
            const AllocationResult result = solveDynamicProgram(problem, benefit);
            EXPECT_TRUE(result.status == core::SolverStatus::ProvenOptimal);
            EXPECT_TRUE(result.objectiveValue >= previous - 1e-9);
            previous = result.objectiveValue;
        }
    }
}

TEST(grouped_dynamic_program_matches_brute_force)
{
    Rng rng{0x6A0BE};
    for (int instance = 0; instance < 150; ++instance) {
        AllocationProblem problem;
        std::map<std::string, std::vector<double>> tables;
        std::map<std::string, std::vector<double>> groupTables;
        int maximumMinutes = 0;
        const int candidateCount = rng.range(2, 4);
        for (int i = 0; i < candidateCount; ++i) {
            const std::string id = "c" + std::to_string(i);
            const int blocks = rng.range(1, 3);
            const bool grouped = rng.range(0, 1) == 1;
            problem.candidates.push_back(candidate(id, 0, blocks, grouped ? "g" + std::to_string(rng.range(0, 1)) : ""));
            maximumMinutes += blocks * 15;
            tables[id] = {rng.uniform() * 4.0, rng.uniform() * 4.0, rng.uniform() * 4.0};
        }
        for (const char* group : {"g0", "g1"}) {
            groupTables[group] = {rng.uniform() * 6.0, rng.uniform() * 6.0, rng.uniform() * 6.0,
                                  rng.uniform() * 6.0, rng.uniform() * 6.0, rng.uniform() * 6.0};
        }
        problem.budget = core::Duration::fromMinutes(rng.range(0, maximumMinutes));
        const BenefitFunction benefit = tableBenefit(tables);
        const GroupBenefitFunction groupBenefit = tableGroupBenefit(groupTables);

        const AllocationResult solved = solveGroupedDynamicProgram(problem, benefit, groupBenefit);
        const double reference = bruteForceGrouped(problem, benefit, groupBenefit);
        if (std::isinf(reference) && reference < 0) {
            EXPECT_TRUE(solved.status == core::SolverStatus::Infeasible);
            continue;
        }
        EXPECT_TRUE(solved.status == core::SolverStatus::ProvenOptimal);
        EXPECT_NEAR(solved.objectiveValue, reference, 1e-9);

        // Each group benefit is counted exactly once, on the group total.
        for (const AllocationGroupEntry& group : solved.groups) {
            EXPECT_NEAR(group.benefit, groupBenefit(group.groupId, group.allocated), 1e-9);
        }
    }
}

TEST(group_of_one_agrees_with_independent_allocation)
{
    Rng rng{0x51E};
    for (int instance = 0; instance < 100; ++instance) {
        AllocationProblem groupedProblem;
        AllocationProblem plainProblem;
        std::map<std::string, std::vector<double>> tables;
        for (int i = 0; i < 3; ++i) {
            const std::string id = "c" + std::to_string(i);
            tables[id] = {rng.uniform() * 5.0, rng.uniform() * 5.0, rng.uniform() * 5.0};
            groupedProblem.candidates.push_back(candidate(id, 0, 3, "solo-" + id));
            plainProblem.candidates.push_back(candidate(id, 0, 3));
        }
        groupedProblem.budget = core::Duration::fromMinutes(60);
        plainProblem.budget = groupedProblem.budget;
        const BenefitFunction benefit = tableBenefit(tables);
        auto groupBenefit = [&tables](const std::string& groupId, core::Duration total) {
            const std::string id = groupId.substr(std::string("solo-").size());
            return tableBenefit(tables)(AllocationCandidate{id, id, "", "", {}, {}, {}, false, 1.0}, total);
        };
        const AllocationResult grouped = solveGroupedDynamicProgram(groupedProblem, benefit, groupBenefit);
        const AllocationResult plain = solveDynamicProgram(plainProblem, benefit);
        EXPECT_TRUE(grouped.status == core::SolverStatus::ProvenOptimal);
        EXPECT_NEAR(grouped.objectiveValue, plain.objectiveValue, 1e-9);
    }
}

TEST(allocation_solvers_are_deterministic)
{
    AllocationProblem problem;
    std::map<std::string, std::vector<double>> tables;
    for (int i = 0; i < 4; ++i) {
        const std::string id = "c" + std::to_string(i);
        problem.candidates.push_back(candidate(id, 0, 3, i % 2 == 0 ? "g" : ""));
        tables[id] = {1.0, 3.0, 2.0};
    }
    problem.budget = core::Duration::fromMinutes(90);
    const BenefitFunction benefit = tableBenefit(tables);
    const GroupBenefitFunction groupBenefit = [](const std::string&, core::Duration total) {
        return total.minutes() * 0.5;
    };
    const AllocationResult first = solveGroupedDynamicProgram(problem, benefit, groupBenefit);
    const AllocationResult second = solveGroupedDynamicProgram(problem, benefit, groupBenefit);
    EXPECT_EQ(first.objectiveValue, second.objectiveValue);
    EXPECT_EQ(first.entries.size(), second.entries.size());
    for (std::size_t i = 0; i < first.entries.size(); ++i) {
        EXPECT_EQ(first.entries[i].allocated.seconds(), second.entries[i].allocated.seconds());
    }
}
