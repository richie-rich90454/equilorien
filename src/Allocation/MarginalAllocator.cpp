#include "Allocation/Allocator.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace equilorien::allocation {

namespace {

constexpr int kMaxConcavitySamples = 512;

struct CandidateMarginal {
    bool hasRoom{false};
    double perMinute{-std::numeric_limits<double>::infinity()};
    core::Duration increment;
    std::string id;
};

} // namespace

AllocationResult solveMarginal(const AllocationProblem& problem, const BenefitFunction& benefit)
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

    std::map<std::string, core::Duration> allocated;
    core::Duration used{};
    for (const auto& candidate : problem.candidates) {
        allocated[candidate.id] = candidate.effectiveMinimum();
        used += candidate.effectiveMinimum();
    }

    if (used > problem.budget) {
        result.status = core::SolverStatus::Infeasible;
        result.statusDetail = "mandatory minimum allocations exceed the available budget";
        for (const auto& candidate : problem.candidates) {
            result.entries.push_back(AllocationEntry{candidate.id, candidate.effectiveMinimum(), 0.0});
            result.unallocated.push_back(candidate.id);
        }
        return result;
    }

    // Establish whether this instance actually satisfies the concavity
    // assumption that makes greedy allocation exact.
    bool concave = true;
    for (const auto& candidate : problem.candidates) {
        const core::Duration floorValue = candidate.effectiveMinimum();
        double previous = std::numeric_limits<double>::infinity();
        int samples = 0;
        for (core::Duration effort = floorValue;
             effort + candidate.increment <= candidate.maximum && samples < kMaxConcavitySamples;
             effort += candidate.increment, ++samples) {
            const double marginal = (benefit(candidate, effort + candidate.increment) - benefit(candidate, effort)) /
                                    candidate.increment.minutes();
            if (marginal > previous + problem.tolerance) {
                concave = false;
            }
            previous = marginal;
        }
    }

    for (;;) {
        CandidateMarginal best;
        for (const auto& candidate : problem.candidates) {
            const core::Duration current = allocated[candidate.id];
            if (current + candidate.increment > candidate.maximum) {
                continue;
            }
            if (used + candidate.increment > problem.budget) {
                continue;
            }
            const double marginal = (benefit(candidate, current + candidate.increment) - benefit(candidate, current)) /
                                    candidate.increment.minutes();
            if (marginal <= problem.tolerance) {
                continue;
            }
            const bool better = !best.hasRoom || marginal > best.perMinute + problem.tolerance ||
                                (std::fabs(marginal - best.perMinute) <= problem.tolerance && candidate.id < best.id);
            if (better) {
                best = CandidateMarginal{true, marginal, candidate.increment, candidate.id};
            }
        }
        if (!best.hasRoom) {
            break;
        }
        allocated[best.id] += best.increment;
        used += best.increment;
    }

    double objective = 0.0;
    for (const auto& candidate : problem.candidates) {
        const double value = benefit(candidate, allocated[candidate.id]);
        result.entries.push_back(AllocationEntry{candidate.id, allocated[candidate.id], value});
        objective += value;
        if (allocated[candidate.id].isZero()) {
            result.unallocated.push_back(candidate.id);
        }
    }
    result.objectiveValue = objective;
    result.status = concave ? core::SolverStatus::ProvenOptimal : core::SolverStatus::FeasibleHeuristic;
    result.statusDetail = concave ? "separable discrete concave problem: greedy allocation is optimal"
                                  : "marginal benefits are not non-increasing: greedy allocation is a heuristic";
    return result;
}

} // namespace equilorien::allocation
