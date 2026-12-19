#pragma once

#include "Academics/Preparation.h"
#include "Allocation/Types.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <string>
#include <vector>

namespace equilorien::application {

// One assessment as the allocation engine needs it. The effective course weight
// is supplied by the grading policy (see Academics), not guessed from a
// major/minor label.
struct PreparationAssessment {
    std::string id;
    std::string title;
    double courseWeightPercent{0.0};
    core::Availability weightAvailability{core::Availability::Known};
    academics::PreparationCurve curve;
    core::Duration estimatedPreparation;
    core::Availability recoveryAvailability{core::Availability::Unknown};
};

struct PreparationRequest {
    std::vector<PreparationAssessment> assessments;
    core::Duration availableTime;
    core::Duration increment{core::Duration::fromMinutes(15)};
    // Used only when an assessment's weight is unknown; every use is reported
    // as an assumption.
    double defaultWeightPercent{10.0};
};

struct PreparationAllocation {
    std::string assessmentId;
    core::Duration allocated;
    // Score fraction before and after the allocation.
    double baseScoreFraction{0.0};
    double scoreFraction{0.0};
    // Improvement in course-grade percentage points.
    double courseGradePoints{0.0};
    // Course-grade points per additional increment at the current allocation.
    double nextMarginal{0.0};
};

struct PreparationPlan {
    std::vector<PreparationAllocation> entries;
    double objectiveValue{0.0};
    core::SolverStatus status{core::SolverStatus::InvalidInput};
    std::string statusDetail;
    // Weight increase at which an unfunded assessment would start receiving
    // effort, under the other current assumptions. Clearly an approximation.
    std::vector<std::pair<std::string, double>> weightThresholds;
    std::vector<std::string> missingInformationPrompts;
    std::vector<std::string> sacrificeNotes;
    std::vector<std::string> assumptions;
    std::vector<std::string> alternativeSummaries;
};

// Allocates limited preparation time across assessments by expected course-grade
// improvement, using the exact discrete solver when the state space allows and
// the marginal heuristic otherwise.
[[nodiscard]] PreparationPlan planPreparation(const PreparationRequest& request);

} // namespace equilorien::application
