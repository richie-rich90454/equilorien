#pragma once

#include "Decisions/Consequences.h"
#include "Decisions/MinimumInput.h"
#include "Decisions/Models.h"
#include "Decisions/Preferences.h"
#include "Decisions/Recovery.h"
#include "Decisions/ValueOfInformation.h"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// Specification section 38: the engine decides between actions, not between
// responsibilities. A responsibility with no action cannot be decided.
enum class ActionKind {
    CompleteNow,
    Split,
    MinimumRequiredPortion,
    Delegate,
    RequestExtension,
    RescheduleCompetingCommitment,
    DoNothing
};

[[nodiscard]] const char* toString(ActionKind kind) noexcept;

// A hard constraint is never traded away. A soft constraint is reported as a
// trade-off instead of making the alternative infeasible.
struct DecisionConstraint {
    std::string id;
    std::string description;
    bool required{true};
};

// One concrete action for one responsibility. The engine never invents an
// action: everything it evaluates was declared by the caller.
struct ActionOption {
    std::string id;
    ActionKind kind{ActionKind::CompleteNow};
    core::Duration effortNow;
    core::Duration deferredEffort;
    // Waiting, external processing or travel that does not consume the user's
    // active effort but does consume calendar time (section 44).
    core::Duration elapsedTime;
    std::string delegatedTo;
    std::optional<core::Duration> extensionGranted;
    std::string rescheduledCommitmentId;
    // Recovery option to compose when this action depends on a retake,
    // resubmission or extension.
    std::string recoveryOptionId;
    // Constraint ids this action would violate if chosen.
    std::vector<std::string> violatedConstraintIds;
    // Resources the action needs. A resource not declared in
    // DecisionContext::resourceIds makes the action violate a hard requirement.
    std::vector<std::string> requiredResourceIds;
};

struct ResponsibilityDecision {
    responsibilities::Responsibility responsibility;
    std::vector<ActionOption> actions;
};

// An input whose true value is not yet known. The engine re-evaluates the
// whole decision for each plausible value and lets the generic
// value-of-information analyser decide which one is worth asking about.
struct UncertainDecisionInput {
    enum class Role {
        AvailableEffort,
        PreparationEfficiency,
        RecoveryAvailability
    };

    std::string id;
    std::string label;
    Role role{Role::AvailableEffort};
    std::vector<double> plausibleValues;
};

struct DecisionContext {
    EvaluationContext evaluation;
    std::vector<core::Interval> availableWindows;
    std::vector<core::Interval> commitments;
    std::vector<core::Interval> protectedTime;
    std::vector<Preference> preferences;
    std::vector<DecisionConstraint> constraints;
    std::vector<std::string> resourceIds;
    std::vector<UncertainDecisionInput> uncertainInputs;
    // Fallback levels 3 and 4 for remaining effort, keyed by responsibility id
    // and by "remaining-effort:<responsibility id>" respectively.
    std::map<std::string, core::Metric<core::Duration>> historicalDurations;
    std::map<std::string, InputCandidate> approvedPresets;
    std::map<std::string, DeadlineConsequenceModel> deadlineConsequences;
    core::Instant now{};
    bool allowBuiltInAssumptions{true};
    std::size_t maxCombinations{4096};
};

struct ActionOutcome {
    std::string responsibilityId;
    std::string actionId;
    ActionKind kind{ActionKind::CompleteNow};
    core::Duration effortNow;
    core::Duration deferredEffort;
    core::Duration elapsedTime;
    OutcomeEstimate benefit;
    DurationEstimate duration;
    std::optional<RecoveryAssessment> recovery;
    ConsequenceEvaluation consequence;
    ResolvedInput remainingEffort;
    core::Availability availability{core::Availability::Unknown};
    std::vector<std::string> notes;
};

struct DecisionAlternative {
    std::string id;
    std::string label;
    std::vector<ActionOutcome> outcomes;
    core::Duration totalEffortNow;
    core::Duration totalDeferredEffort;
    core::Duration totalElapsedTime;
    // Present only when every outcome has a usable value in one common unit.
    std::optional<double> objectiveValue;
    std::string objectiveUnit;
    core::Availability availability{core::Availability::Unknown};
    std::vector<std::string> tradeoffs;
    std::vector<std::string> violatedConstraints;
    bool respectsProtectedRequirements{true};
    bool feasible{true};
};

struct DecisionResult {
    std::string objectiveId;
    std::vector<DecisionAlternative> alternatives; // best first
    std::vector<std::string> paretoAlternativeIds;
    ValueOfInformationReport valueOfInformation;
    core::SolverStatus status{core::SolverStatus::InvalidInput};
    std::string statusDetail;
    std::size_t evaluatedCombinations{0};
    bool truncated{false};
};

// Evaluates every feasible combination of declared actions under one decision
// context. Alternatives keep their separate outcome dimensions; objectiveValue
// is only produced when the outcomes are actually comparable, and it is never
// a weighted sum of semantically different metrics.
class DecisionEngine {
public:
    DecisionEngine(
        const BenefitModel& benefit,
        const DurationModel& duration,
        const RecoveryModel* recovery = nullptr);

    [[nodiscard]] DecisionResult evaluate(
        const DecisionContext& context,
        const std::vector<ResponsibilityDecision>& decisions) const;

private:
    [[nodiscard]] DecisionResult evaluateInternal(
        const DecisionContext& context,
        const std::vector<ResponsibilityDecision>& decisions,
        const std::map<std::string, double>& overrides,
        bool withValueOfInformation) const;

    const BenefitModel& benefit_;
    const DurationModel& duration_;
    const RecoveryModel* recovery_;
};

// ---------------------------------------------------------------------------
// Example production models (clearly labeled examples, not the only models)
// ---------------------------------------------------------------------------

// Assessment-preparation benefit with a linear region, a declared knee and
// diminishing returns afterwards. The outcome is an improvement in assessment
// score points, so zero effort is worth zero improvement.
class PreparationBenefitModel final : public BenefitModel {
public:
    struct Parameters {
        double pointsPerHour{12.0};
        double diminishingAfterHours{1.0};
        double diminishingFactor{0.5};
        double maximumImprovement{40.0};

        Parameters() = default;
    };

    PreparationBenefitModel();
    explicit PreparationBenefitModel(Parameters parameters);

    [[nodiscard]] OutcomeEstimate evaluate(
        const responsibilities::Responsibility& responsibility,
        const EffortAllocation& effort,
        const EvaluationContext& context) const override;

private:
    Parameters parameters_;
};

// Three-point duration from the responsibility's declared effort estimate.
// When only remaining effort is known the three points coincide and the
// estimate is marked Known; when neither is known the estimate is Unknown.
class ThreePointDurationModel final : public DurationModel {
public:
    [[nodiscard]] DurationEstimate estimate(
        const responsibilities::Responsibility& responsibility,
        const EvaluationContext& context) const override;
};

// Data adapter for a caller that already has declared recovery options. It is
// an example of a RecoveryModel, not a policy of its own.
class DeclaredRecoveryModel final : public RecoveryModel {
public:
    std::map<std::string, std::vector<RecoveryOption>> optionsByResponsibility;

    [[nodiscard]] std::vector<RecoveryOption> enumerate(
        const responsibilities::Responsibility& responsibility,
        const EvaluationContext& context) const override;
};

} // namespace equilorien::decisions
