#include "Allocation/Alternatives.h"
#include "Allocation/Allocator.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace equilorien::allocation {

namespace {

double benefitOf(const BenefitFunction& benefit, const AllocationCandidate& candidate, core::Duration effort)
{
    return benefit ? benefit(candidate, effort) : 0.0;
}

} // namespace

std::vector<std::size_t> paretoFront(const std::vector<std::vector<double>>& vectors, double tolerance)
{
    std::vector<std::size_t> front;
    for (std::size_t i = 0; i < vectors.size(); ++i) {
        bool dominated = false;
        for (std::size_t j = 0; j < vectors.size() && !dominated; ++j) {
            if (i == j || vectors[j].size() != vectors[i].size()) {
                continue;
            }
            bool noWorse = true;
            bool strictlyBetter = false;
            for (std::size_t k = 0; k < vectors[i].size(); ++k) {
                if (vectors[j][k] < vectors[i][k] - tolerance) {
                    noWorse = false;
                    break;
                }
                if (vectors[j][k] > vectors[i][k] + tolerance) {
                    strictlyBetter = true;
                }
            }
            dominated = noWorse && strictlyBetter;
        }
        if (!dominated) {
            front.push_back(i);
        }
    }
    return front;
}

std::vector<AllocationAlternative> generateAlternatives(
    const AllocationProblem& problem,
    const BenefitFunction& benefit)
{
    std::vector<AllocationAlternative> alternatives;

    AllocationResult best = solveDynamicProgram(problem, benefit);
    if (best.status == core::SolverStatus::NoFeasibleWithinLimit) {
        best = solveMarginal(problem, benefit);
    }
    alternatives.push_back(AllocationAlternative{"objective", "Objective maximum", best, {}});

    // Equal-share comparison: split the usable budget evenly, then hand any
    // remainder to candidates that can still use it.
    if (!problem.candidates.empty()) {
        const core::Duration usable = problem.budget;
        const auto share =
            core::Duration::fromSeconds(usable.seconds() / static_cast<std::int64_t>(problem.candidates.size()));
        AllocationResult equal;
        equal.status = core::SolverStatus::FeasibleHeuristic;
        equal.statusDetail = "equal-share comparison, not an optimization result";
        core::Duration used{};
        double objective = 0.0;
        for (const auto& candidate : problem.candidates) {
            core::Duration effort = candidate.effectiveMinimum();
            core::Duration wanted = share;
            // Round the share down to whole increments above the floor.
            while (wanted >= candidate.increment && effort + candidate.increment <= candidate.maximum
                   && used + candidate.increment <= usable) {
                effort += candidate.increment;
                wanted -= candidate.increment;
                used += candidate.increment;
            }
            const double value = benefitOf(benefit, candidate, effort);
            equal.entries.push_back(AllocationEntry{candidate.id, effort, value});
            objective += value;
            if (effort.isZero()) {
                equal.unallocated.push_back(candidate.id);
            }
        }
        equal.objectiveValue = objective;
        alternatives.push_back(AllocationAlternative{"equal-share", "Equal share", equal, {}});
    }

    // Minimum-viable arrangement: only the floors.
    {
        AllocationResult minimal;
        minimal.status = core::SolverStatus::FeasibleHeuristic;
        minimal.statusDetail = "minimum-viable arrangement: floors only";
        core::Duration used{};
        double objective = 0.0;
        for (const auto& candidate : problem.candidates) {
            const core::Duration effort = candidate.effectiveMinimum();
            used += effort;
            const double value = benefitOf(benefit, candidate, effort);
            minimal.entries.push_back(AllocationEntry{candidate.id, effort, value});
            objective += value;
        }
        minimal.objectiveValue = objective;
        minimal.status = used > problem.budget ? core::SolverStatus::Infeasible
                                               : core::SolverStatus::FeasibleHeuristic;
        alternatives.push_back(AllocationAlternative{"minimum-viable", "Minimum viable", minimal, {}});
    }

    // Describe the trade-offs of each alternative against the objective plan.
    const AllocationResult& reference = alternatives.front().result;
    for (std::size_t index = 1; index < alternatives.size(); ++index) {
        auto& alternative = alternatives[index];
        for (const auto& entry : alternative.result.entries) {
            const auto match = std::find_if(
                reference.entries.begin(),
                reference.entries.end(),
                [&](const AllocationEntry& referenceEntry) { return referenceEntry.candidateId == entry.candidateId; });
            if (match == reference.entries.end()) {
                continue;
            }
            const double deltaMinutes = entry.allocated.minutes() - match->allocated.minutes();
            if (std::fabs(deltaMinutes) < 0.5) {
                continue;
            }
            std::ostringstream stream;
            stream << entry.candidateId << ": " << (deltaMinutes > 0 ? "+" : "") << deltaMinutes
                   << " min vs objective plan";
            alternative.tradeoffs.push_back(stream.str());
        }
        const double deltaObjective = alternative.result.objectiveValue - reference.objectiveValue;
        std::ostringstream stream;
        stream << "objective: " << (deltaObjective >= 0 ? "+" : "") << deltaObjective;
        alternative.tradeoffs.push_back(stream.str());
    }

    return alternatives;
}

} // namespace equilorien::allocation
