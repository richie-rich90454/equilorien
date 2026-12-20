#include "Decisions/Metrics.h"

#include <algorithm>
#include <vector>

namespace equilorien::decisions {
namespace {

MetricDefinition define(
    MetricKind kind,
    const char* id,
    const char* label,
    const char* semanticType,
    const char* unit,
    bool comparable)
{
    return MetricDefinition{kind, id, label, semanticType, unit, comparable};
}

} // namespace

const std::vector<MetricDefinition>& metricRegistry()
{
    // One entry per MetricKind, in declaration order. The semantic type is the
    // mathematical nature of the quantity; the unit is what a number means.
    static const std::vector<MetricDefinition> registry{
        // 20 principal metrics
        define(MetricKind::Importance, "importance", "Importance", "impact", "points", true),
        define(MetricKind::ActualImpact, "actual-impact", "Actual impact", "impact", "points", true),
        define(MetricKind::Urgency, "urgency", "Urgency", "time-pressure", "urgency-level", false),
        define(MetricKind::DeadlineFlexibility, "deadline-flexibility", "Deadline flexibility", "flexibility", "minutes", true),
        define(MetricKind::Recoverability, "recoverability", "Recoverability", "probability", "probability", true),
        define(MetricKind::Irreversibility, "irreversibility", "Irreversibility", "degree", "degree-0-1", false),
        define(MetricKind::Consequence, "consequence", "Consequence", "impact", "declared-unit", false),
        define(MetricKind::ExpectedBenefit, "expected-benefit", "Expected benefit", "impact", "benefit-units", true),
        define(MetricKind::MarginalBenefit, "marginal-benefit", "Marginal benefit", "rate", "benefit per minute", true),
        define(MetricKind::Preparedness, "preparedness", "Preparedness", "readiness", "fraction-0-1", true),
        define(MetricKind::AchievableImprovement, "achievable-improvement", "Achievable improvement", "impact", "benefit-units", true),
        define(MetricKind::EaseOfImprovement, "ease-of-improvement", "Ease of improvement", "difficulty", "effort per benefit", false),
        define(MetricKind::EstimatedTime, "estimated-time", "Estimated time", "duration", "minutes", true),
        define(MetricKind::RemainingEffort, "remaining-effort", "Remaining effort", "duration", "minutes", true),
        define(MetricKind::TimeSlack, "time-slack", "Time slack", "duration-balance", "minutes", true),
        define(MetricKind::DependencyImpact, "dependency-impact", "Dependency impact", "impact", "dependent-weighted-points", false),
        define(MetricKind::OpportunityCost, "opportunity-cost", "Opportunity cost", "impact", "benefit-units", true),
        define(MetricKind::Uncertainty, "uncertainty", "Uncertainty", "uncertainty", "interval-width-or-probability", false),
        define(MetricKind::CognitiveDemand, "cognitive-demand", "Cognitive/physical demand", "ordinal", "ordinal", false),
        define(MetricKind::NeglectCost, "neglect-cost", "Neglect/postponement cost", "rate", "benefit-units per day", true),
        // Advanced metrics
        define(MetricKind::SetupCost, "setup-cost", "Setup cost", "duration", "minutes", true),
        define(MetricKind::SwitchingCost, "switching-cost", "Switching cost", "duration", "minutes", true),
        define(MetricKind::TravelTime, "travel-time", "Travel time", "duration", "minutes", true),
        define(MetricKind::ScheduleDisruption, "schedule-disruption", "Schedule disruption", "impact", "disruption-points", false),
        define(MetricKind::ResourceScarcity, "resource-scarcity", "Resource scarcity", "scarcity", "fraction-0-1", true),
        define(MetricKind::PersonalPreference, "personal-preference", "Personal preference", "ordinal", "ordinal", false),
        define(MetricKind::StrategicValue, "strategic-value", "Strategic value", "impact", "points", true),
        define(MetricKind::CompletionThreshold, "completion-threshold", "Completion threshold", "percentage", "percent", true),
        define(MetricKind::HistoricalPerformance, "historical-performance", "Historical performance", "percentage", "percent", true),
        define(MetricKind::LearningTransfer, "learning-transfer", "Learning transfer", "impact", "points", false),
        define(MetricKind::Fatigue, "fatigue", "Fatigue", "ordinal", "ordinal", false),
        define(MetricKind::CommitmentReliability, "commitment-reliability", "Commitment reliability", "probability", "probability", true),
        define(MetricKind::ParticipantInconvenience, "participant-inconvenience", "Participant inconvenience", "ordinal", "ordinal", false),
        define(MetricKind::FairnessHistory, "fairness-history", "Fairness history", "ordinal", "ordinal", false),
        define(MetricKind::ConsecutivePostponements, "consecutive-postponements", "Consecutive postponements", "count", "count", true),
        define(MetricKind::DiminishingReturns, "diminishing-returns", "Diminishing returns", "rate", "benefit per minute per minute", false),
        define(MetricKind::InterruptionCost, "interruption-cost", "Interruption cost", "duration", "minutes", true),
        define(MetricKind::ExternalProcessingTime, "external-processing-time", "External processing time", "duration", "minutes", true),
        define(MetricKind::Recurrence, "recurrence", "Recurrence", "count", "occurrences", true),
        define(MetricKind::PartialCreditBehavior, "partial-credit-behavior", "Partial-credit behavior", "fraction", "fraction-0-1", true),
        define(MetricKind::RecoveryEffort, "recovery-effort", "Recovery effort", "duration", "minutes", true),
        define(MetricKind::ConfidenceInEstimates, "confidence-in-estimates", "Confidence in estimates", "relative-precision", "relative-precision-0-1", true),
        define(MetricKind::FutureWorkload, "future-workload", "Future workload", "duration", "minutes", true),
        define(MetricKind::AvailabilityOfAlternatives, "availability-of-alternatives", "Availability of alternatives", "count", "count", true),
        define(MetricKind::RiskConcentration, "risk-concentration", "Risk concentration", "concentration-index", "index-0-1", true),
        define(MetricKind::DelegationPossibilities, "delegation-possibilities", "Delegation possibilities", "count", "delegable-components", true),
        define(MetricKind::CostOfChangingCommitments, "cost-of-changing-commitments", "Cost of changing commitments", "duration", "minutes", true),
    };
    return registry;
}

const MetricDefinition* findMetricDefinition(MetricKind kind)
{
    const auto& registry = metricRegistry();
    const auto it = std::find_if(registry.begin(), registry.end(), [kind](const MetricDefinition& definition) {
        return definition.kind == kind;
    });
    return it == registry.end() ? nullptr : &*it;
}

bool isComparableAcrossDomains(MetricKind kind)
{
    const MetricDefinition* definition = findMetricDefinition(kind);
    return definition != nullptr && definition->comparable;
}

} // namespace equilorien::decisions
