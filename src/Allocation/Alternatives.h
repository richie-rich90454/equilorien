#pragma once

#include "Allocation/Types.h"

#include <cstddef>
#include <string>
#include <vector>

namespace equilorien::allocation {

struct AllocationAlternative {
    std::string id;
    std::string label;
    AllocationResult result;
    // What distinguishes this alternative from the objective-maximizing one.
    std::vector<std::string> tradeoffs;
};

// Produces genuinely distinct arrangements, not cosmetic re-orderings:
//   - objective maximum (DP when tractable, otherwise marginal),
//   - equal-share comparison (an even split within each candidate's bounds),
//   - minimum-viable arrangement (mandatory floors only).
[[nodiscard]] std::vector<AllocationAlternative> generateAlternatives(const AllocationProblem& problem,
                                                                      const BenefitFunction& benefit);

// Indices of the non-dominated vectors (maximization in every dimension).
// A vector dominates another when it is no worse in every dimension and
// strictly better in at least one, beyond the tolerance.
[[nodiscard]] std::vector<std::size_t> paretoFront(const std::vector<std::vector<double>>& vectors,
                                                   double tolerance = 1e-9);

} // namespace equilorien::allocation
