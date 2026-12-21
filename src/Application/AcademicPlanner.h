#pragma once

#include "Academics/Preparation.h"
#include "Allocation/Types.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::application {

// The substantive academic objectives of PLAN section 28. Each one changes the
// benefit function, the admissible set or the solver pass; none of them is a
// sort filter over an unchanged allocation.
enum class PreparationObjective {
    MaximizeExpectedPerformance,
    MaximizeWeightedImprovement,
    MaximizeImprovementAboveBaseline,
    ProtectGradeThresholds,
    PrioritizeWeakestCourse,
    MinimizeExpectedShortfall,
    PrioritizeIrrecoverableOpportunities,
    MinimizeRecoveryDependence,
    PreserveFuturePreparationCapacity,
    BalanceMasteryAndExamPerformance,
    RespectCourseImportance
};

[[nodiscard]] const char* toString(PreparationObjective objective) noexcept;
[[nodiscard]] std::vector<PreparationObjective> allPreparationObjectives();
[[nodiscard]] int objectiveIndex(PreparationObjective objective) noexcept;
[[nodiscard]] PreparationObjective objectiveFromIndex(int index) noexcept;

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

    // Relative user importance in 0..1. Used by the objectives that respect it;
    // the default 1.0 leaves the other objectives unchanged.
    double importance{1.0};
    // Current and target course grade as a fraction in 0..1. Unknown means the
    // objective that needs them falls back to the documented conservative form.
    std::optional<double> currentGradeFraction;
    std::optional<double> targetGradeFraction;
    // Improvement already expected without further preparation, in score
    // fraction. Used by MaximizeImprovementAboveBaseline.
    std::optional<double> baselineImprovement;
    // Probability that a retake/recovery is actually available, in 0..1.
    std::optional<double> recoveryProbability;
    // Learning topics this assessment draws on, with current mastery in 0..1.
    std::vector<std::pair<std::string, double>> topics;
    // Hard assessment date, used for suggested session placement.
    std::optional<core::Instant> deadline;
    // Floor on the assessment score coming from a goal or a user preference.
    std::optional<double> minimumGradeFraction;
    // Protected preparation time coming from an explicit user preference.
    core::Duration protectedPreparation;
};

struct PreparationRequest {
    std::vector<PreparationAssessment> assessments;
    core::Duration availableTime;
    core::Duration increment{core::Duration::fromMinutes(15)};
    // Used only when an assessment's weight is unknown; every use is reported
    // as an assumption.
    double defaultWeightPercent{10.0};
    PreparationObjective objective{PreparationObjective::MaximizeExpectedPerformance};
};

struct PreparationAllocation {
    std::string assessmentId;
    core::Duration allocated;
    // Score fraction before and after the allocation.
    double baseScoreFraction{0.0};
    double scoreFraction{0.0};
    // Improvement in course-grade percentage points.
    double courseGradePoints{0.0};
    // Effective course weight used for this entry (supplied or defaulted).
    double effectiveWeightPercent{0.0};
    // Course-grade points per additional increment at the current allocation.
    double nextMarginal{0.0};
};

// A concrete preparation step for one assessment, ordered by priority.
struct PreparationAction {
    std::string assessmentId;
    std::string description;
    core::Duration minutes;
};

// A learning topic touched by the allocation and the shared mastery it updates.
struct LearningTopicLink {
    std::string topic;
    double mastery{0.0};
    std::vector<std::string> assessmentIds;
};

struct AcademicConsequence {
    std::string assessmentId;
    std::string description;
    double courseGradePoints{0.0};
};

// What the plan leaves at risk and why.
struct ResidualRisk {
    std::string assessmentId;
    std::string description;
    core::Duration unallocated;
    double weightPercent{0.0};
};

struct RecoveryOpportunity {
    std::string assessmentId;
    std::string description;
    bool available{false};
};

// A sensitivity result beyond the weight threshold: the allocation changed when
// an assumption was perturbed inside a plausible range.
struct PreparationSensitivity {
    std::string assumption;
    double from{0.0};
    double to{1.0};
    std::string outcome;
};

enum class PreparationFeasibility {
    Feasible,
    FeasibleWithShortfall,
    Infeasible,
    InsufficientInformation
};

[[nodiscard]] const char* toString(PreparationFeasibility feasibility) noexcept;

struct SuggestedSession {
    std::string assessmentId;
    core::Duration minutes;
    std::string rationale;
};

struct PreparationPlan {
    std::vector<PreparationAllocation> entries;
    double objectiveValue{0.0};
    core::SolverStatus status{core::SolverStatus::InvalidInput};
    std::string statusDetail;
    PreparationObjective objective{PreparationObjective::MaximizeExpectedPerformance};
    std::string objectiveLabel;
    // Weight increase at which an unfunded assessment would start receiving
    // effort, under the other current assumptions. Clearly an approximation.
    std::vector<std::pair<std::string, double>> weightThresholds;
    std::vector<std::string> missingInformationPrompts;
    std::vector<std::string> sacrificeNotes;
    std::vector<std::string> assumptions;
    std::vector<std::string> alternativeSummaries;

    std::vector<PreparationAction> actions;
    std::vector<LearningTopicLink> learningTopics;
    std::vector<AcademicConsequence> consequences;
    std::vector<ResidualRisk> residualRisks;
    std::vector<RecoveryOpportunity> recoveryOpportunities;
    std::vector<PreparationSensitivity> sensitivity;
    PreparationFeasibility feasibility{PreparationFeasibility::InsufficientInformation};
    std::vector<SuggestedSession> suggestedSessions;
};

// Allocates limited preparation time across assessments by expected course-grade
// improvement, using the exact discrete solver when the state space allows and
// the marginal heuristic otherwise. The request's objective selects the
// formulation; the default reproduces the plain expected-improvement model.
[[nodiscard]] PreparationPlan planPreparation(const PreparationRequest& request);

// One point of the interactive decision frontier: re-running the same
// formulation with a different preparation budget.
struct PreparationFrontierPoint {
    core::Duration budget;
    double objectiveValue{0.0};
    core::Duration allocatedTotal;
    double nextMarginal{0.0};
    bool solved{false};
};

// Recomputes the allocation at evenly spaced budgets. Used by the marginal
// benefit simulator; every point is a real solver run of the same formulation.
// `cancelled` and `progress` are optional; when supplied, the sweep stops at a
// cancellation request (returning the points computed so far) and reports the
// fraction of budgets already solved.
[[nodiscard]] std::vector<PreparationFrontierPoint>
preparationFrontier(const PreparationRequest& request, core::Duration maximumBudget, core::Duration step,
                    const std::function<bool()>& cancelled = {}, const std::function<void(double)>& progress = {});

} // namespace equilorien::application
