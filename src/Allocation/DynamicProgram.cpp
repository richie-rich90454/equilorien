#include "Allocation/Allocator.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <string>

namespace equilorien::allocation {

namespace {

constexpr double kNegInf = -std::numeric_limits<double>::max();

struct Option {
    core::Duration effort;
    std::int64_t costUnits{0};
    double benefit{0.0};
};

} // namespace

AllocationResult solveDynamicProgram(const AllocationProblem& problem, const BenefitFunction& benefit,
                                     std::size_t maxStates)
{
    AllocationResult result;
    if (const auto status = validateProblem(problem); !status) {
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = status.error().describe();
        return result;
    }
    if (!benefit) {
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "benefit function is empty";
        return result;
    }
    if (problem.candidates.empty()) {
        result.status = core::SolverStatus::ProvenOptimal;
        result.statusDetail = "no candidates";
        return result;
    }

    // Discretization unit: every allocation is an integer multiple of it.
    std::int64_t unit = 0;
    for (const auto& candidate : problem.candidates) {
        unit = std::gcd(unit, candidate.increment.seconds());
        unit = std::gcd(unit, candidate.effectiveMinimum().seconds());
    }
    if (unit <= 0) {
        unit = 1;
    }

    const std::int64_t capacity = problem.budget.seconds() / unit;
    const std::size_t candidateCount = problem.candidates.size();

    if (static_cast<std::size_t>(capacity + 1) * (candidateCount + 1) > maxStates) {
        result.status = core::SolverStatus::NoFeasibleWithinLimit;
        result.statusDetail = "dynamic-programming state space exceeds the configured limit";
        return result;
    }

    std::vector<std::vector<Option>> options(candidateCount);
    std::size_t totalOptions = 0;
    for (std::size_t i = 0; i < candidateCount; ++i) {
        const auto& candidate = problem.candidates[i];
        for (core::Duration effort = candidate.effectiveMinimum(); effort <= candidate.maximum;
             effort += candidate.increment) {
            const double value = benefit(candidate, effort);
            if (!std::isfinite(value)) {
                result.status = core::SolverStatus::InvalidInput;
                result.statusDetail = "benefit function returned a non-finite value for " + candidate.id;
                return result;
            }
            options[i].push_back(Option{effort, effort.seconds() / unit, value});
            ++totalOptions;
        }
    }
    if (totalOptions == 0) {
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "no allocation options";
        return result;
    }

    const auto capacitySize = static_cast<std::size_t>(capacity + 1);
    std::vector<double> previous(capacitySize, kNegInf);
    std::vector<double> current(capacitySize, kNegInf);
    std::vector<std::vector<int>> choices(candidateCount, std::vector<int>(capacitySize, -1));
    previous[0] = 0.0;

    for (std::size_t i = 0; i < candidateCount; ++i) {
        std::fill(current.begin(), current.end(), kNegInf);
        for (std::size_t b = 0; b < capacitySize; ++b) {
            if (previous[b] == kNegInf) {
                continue;
            }
            for (std::size_t k = 0; k < options[i].size(); ++k) {
                const auto next = b + static_cast<std::size_t>(options[i][k].costUnits);
                if (next >= capacitySize) {
                    break;
                }
                const double value = previous[b] + options[i][k].benefit;
                if (value > current[next] + problem.tolerance) {
                    current[next] = value;
                    choices[i][next] = static_cast<int>(k);
                }
            }
        }
        previous.swap(current);
    }

    // Among near-equal optima prefer the smallest budget consumption, which
    // keeps the result deterministic and leaves the most unallocated time.
    std::size_t bestCapacity = capacitySize;
    double bestValue = kNegInf;
    for (std::size_t b = 0; b < capacitySize; ++b) {
        if (previous[b] > bestValue + problem.tolerance) {
            bestValue = previous[b];
            bestCapacity = b;
        }
    }

    if (bestCapacity == capacitySize || bestValue == kNegInf) {
        result.status = core::SolverStatus::Infeasible;
        result.statusDetail = "no allocation satisfies the mandatory minimums within the budget";
        for (const auto& candidate : problem.candidates) {
            result.unallocated.push_back(candidate.id);
        }
        return result;
    }

    std::vector<core::Duration> allocation(candidateCount);
    std::size_t b = bestCapacity;
    for (std::size_t i = candidateCount; i-- > 0;) {
        const int k = choices[i][b];
        if (k < 0) {
            result.status = core::SolverStatus::InvalidInput;
            result.statusDetail = "allocation reconstruction failed";
            return result;
        }
        allocation[i] = options[i][static_cast<std::size_t>(k)].effort;
        b -= static_cast<std::size_t>(options[i][static_cast<std::size_t>(k)].costUnits);
    }

    for (std::size_t i = 0; i < candidateCount; ++i) {
        const double value = benefit(problem.candidates[i], allocation[i]);
        result.entries.push_back(AllocationEntry{problem.candidates[i].id, allocation[i], value});
        if (allocation[i].isZero()) {
            result.unallocated.push_back(problem.candidates[i].id);
        }
    }
    result.objectiveValue = bestValue;
    result.status = core::SolverStatus::ProvenOptimal;
    result.statusDetail = "multiple-choice knapsack solved exactly for the modeled discrete problem";

    for (std::size_t capacityIndex = 0; capacityIndex < capacitySize; ++capacityIndex) {
        if (previous[capacityIndex] != kNegInf) {
            result.valueFunction.emplace_back(
                core::Duration::fromSeconds(static_cast<std::int64_t>(capacityIndex) * unit), previous[capacityIndex]);
        }
    }
    return result;
}

} // namespace equilorien::allocation
