#pragma once

#include "Allocation/Types.h"

#include <cstddef>

namespace equilorien::allocation {

// Deterministic greedy allocation by successive marginal benefit.
//
// Exact (proven optimal) only for the separable discrete concave problem: every
// candidate's marginal benefit must be non-increasing over its increments. When
// that property is violated the result is reported as a heuristic, never as an
// optimum.
[[nodiscard]] AllocationResult solveMarginal(const AllocationProblem& problem, const BenefitFunction& benefit);

// Multiple-choice knapsack over discretized effort levels.
//
//     D_i(b) = max_{x in X_i, x <= b} [ D_{i-1}(b - x) + U_i(x) ]
//
// Exact for the modeled separable discrete problem even with threshold or
// otherwise non-concave benefits. It is not evidence about shared dependencies
// that the model does not represent.
[[nodiscard]] AllocationResult solveDynamicProgram(
    const AllocationProblem& problem,
    const BenefitFunction& benefit,
    std::size_t maxStates = 2'000'000);

} // namespace equilorien::allocation
