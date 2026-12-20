#pragma once

#include "Core/Time.h"
#include "Core/Types.h"
#include "Responsibilities/Responsibility.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// Every calculation happens inside an explicit decision context. The same
// responsibility may receive different recommendations in different contexts.
struct EvaluationContext {
    std::string id;
    core::Interval horizon;
    std::optional<core::Duration> availableEffort;
    std::string objectiveId;
    std::string stateRevision;
    std::string modelVersion;
};

struct EffortAllocation {
    core::Duration duration;
    std::string actionId;
};

// An outcome estimate always carries where it came from and whether it is
// actually known. Confidence is never a single invented percentage.
struct OutcomeEstimate {
    double expectedValue{0.0};
    std::optional<double> lowerBound;
    std::optional<double> upperBound;
    std::string unit;
    core::Availability availability{core::Availability::Unknown};
    std::string basis;
};

struct DurationEstimate {
    core::Duration optimistic;
    core::Duration typical;
    core::Duration conservative;
    core::Availability availability{core::Availability::Estimated};
};

struct RecoveryOption {
    std::string id;
    std::string description;
    core::Duration requiredEffort;
    std::optional<core::Instant> earliest;
    std::optional<core::Instant> latest;
    int remainingAttempts{-1}; // -1 = unknown
    bool requiresApproval{false};
    std::optional<double> scoreCap;
    std::optional<double> expectedScore;
    core::Availability availability{core::Availability::Unknown};
};

// ---------------------------------------------------------------------------
// Model interfaces (see specification section 121)
// ---------------------------------------------------------------------------

class BenefitModel {
public:
    virtual ~BenefitModel() = default;

    [[nodiscard]] virtual OutcomeEstimate evaluate(
        const responsibilities::Responsibility& responsibility,
        const EffortAllocation& effort,
        const EvaluationContext& context) const = 0;
};

class DurationModel {
public:
    virtual ~DurationModel() = default;

    [[nodiscard]] virtual DurationEstimate estimate(
        const responsibilities::Responsibility& responsibility,
        const EvaluationContext& context) const = 0;
};

class RecoveryModel {
public:
    virtual ~RecoveryModel() = default;

    [[nodiscard]] virtual std::vector<RecoveryOption> enumerate(
        const responsibilities::Responsibility& responsibility,
        const EvaluationContext& context) const = 0;
};

// ---------------------------------------------------------------------------
// Metric registry
// ---------------------------------------------------------------------------

// The 20 principal metrics plus advanced ones. MetricKind is an identity, not
// a number that gets summed with other kinds.
enum class MetricKind {
    Importance,
    ActualImpact,
    Urgency,
    DeadlineFlexibility,
    Recoverability,
    Irreversibility,
    Consequence,
    ExpectedBenefit,
    MarginalBenefit,
    Preparedness,
    AchievableImprovement,
    EaseOfImprovement,
    EstimatedTime,
    RemainingEffort,
    TimeSlack,
    DependencyImpact,
    OpportunityCost,
    Uncertainty,
    CognitiveDemand,
    NeglectCost,
    // Advanced
    SetupCost,
    SwitchingCost,
    TravelTime,
    ScheduleDisruption,
    ResourceScarcity,
    PersonalPreference,
    StrategicValue,
    CompletionThreshold,
    HistoricalPerformance,
    LearningTransfer,
    Fatigue,
    CommitmentReliability,
    ParticipantInconvenience,
    FairnessHistory,
    ConsecutivePostponements,
    DiminishingReturns,
    InterruptionCost,
    ExternalProcessingTime,
    Recurrence,
    PartialCreditBehavior,
    RecoveryEffort,
    ConfidenceInEstimates,
    FutureWorkload,
    AvailabilityOfAlternatives,
    RiskConcentration,
    DelegationPossibilities,
    CostOfChangingCommitments
};

struct MetricDefinition {
    MetricKind kind;
    std::string id;
    std::string label;
    std::string semanticType; // "duration", "percentage-points", "probability", ...
    std::string unit;
    bool comparable {false};
};

[[nodiscard]] const std::vector<MetricDefinition>& metricRegistry();

} // namespace equilorien::decisions
