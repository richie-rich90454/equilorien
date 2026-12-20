#pragma once

#include "Allocation/Types.h"

#include <functional>
#include <string>
#include <vector>

namespace equilorien::allocation {

struct SacrificeItem {
    std::string candidateId;
    core::Duration demanded;
    core::Duration allocated;
    core::Duration unfulfilled;
    double consequence{0.0};
    std::string reason;
};

struct SacrificePlan {
    core::Duration capacity;
    core::Duration demand;
    core::Duration shortfall;
    double totalConsequence{0.0};
    std::vector<SacrificeItem> items;
    AllocationResult allocation;
};

// Cost of leaving `unfulfilled` effort undone for a candidate. The user or a
// domain policy supplies this; the allocator does not invent consequences.
using ConsequenceFunction = std::function<double(const AllocationCandidate&, core::Duration unfulfilled)>;

// Builds the best feasible allocation and then states exactly what remains
// unfinished and what it costs. A plan that knowingly leaves work unfinished may
// be the best feasible plan, but it must never pretend to fit everything.
[[nodiscard]] SacrificePlan planMinimumSacrifice(const AllocationProblem& problem, const BenefitFunction& benefit,
                                                 const ConsequenceFunction& consequence);

} // namespace equilorien::allocation
