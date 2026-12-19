#pragma once

#include "Core/Time.h"
#include "Core/Types.h"
#include "Decisions/Models.h"
#include "Responsibilities/Responsibility.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::allocation {

// Evaluates the objective benefit of giving a candidate a quantity of effort.
// It is a plain function so that allocation mathematics does not depend on the
// persistence layer or on a particular benefit model.
using BenefitFunction = std::function<double(const struct AllocationCandidate&, core::Duration)>;

struct AllocationCandidate {
    std::string id;
    std::string label;
    std::string domainId;
    // Shared-preparation group: candidates in the same group draw on the same
    // underlying learning investment and may not be double counted by a
    // higher-level model.
    std::string groupId;
    core::Duration minimum;
    core::Duration maximum;
    core::Duration increment{core::Duration::fromMinutes(15)};
    // When true the minimum is a hard floor. Otherwise the effective floor is 0.
    bool mandatoryMinimum{false};
    // Converts the benefit model's outcome unit into the objective unit.
    double objectiveScale{1.0};

    [[nodiscard]] core::Duration effectiveMinimum() const
    {
        return mandatoryMinimum ? minimum : core::Duration::zero();
    }
};

struct AllocationProblem {
    core::Duration budget;
    std::vector<AllocationCandidate> candidates;
    std::string objectiveId;
    double tolerance{1e-9};
};

struct AllocationEntry {
    std::string candidateId;
    core::Duration allocated;
    double benefit{0.0};
};

struct AllocationResult {
    std::vector<AllocationEntry> entries;
    double objectiveValue{0.0};
    core::SolverStatus status{core::SolverStatus::InvalidInput};
    std::string statusDetail;
    // Candidates that could not receive even their mandatory minimum, or that
    // received no allocation at all.
    std::vector<std::string> unallocated;
    // Objective value as a function of the usable budget (from the DP table
    // when available). Always non-decreasing for non-negative benefits.
    std::vector<std::pair<core::Duration, double>> valueFunction;
};

// Adapts a domain benefit model into an allocation benefit function.
[[nodiscard]] BenefitFunction makeBenefitFunction(
    const decisions::BenefitModel& model,
    const responsibilities::Responsibility& responsibility,
    const decisions::EvaluationContext& context);

[[nodiscard]] core::Status validateProblem(const AllocationProblem& problem);

} // namespace equilorien::allocation
