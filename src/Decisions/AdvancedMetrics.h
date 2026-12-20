#pragma once

#include "Decisions/Models.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// Declared inputs for the advanced metrics of specification section 11.1.
// Every field is a core::Metric, so an absent value stays Unknown instead of
// becoming zero. Only metrics whose inputs are actually supplied are computed.
struct AdvancedMetricInputs {
    core::Metric<core::Duration> sessionLength;
    core::Metric<core::Duration> setupTime;
    core::Metric<core::Duration> switchTime;
    core::Metric<int> interruptionCount;
    core::Metric<core::Duration> externalProcessingTime;
    core::Metric<int> recurrenceCount;
    core::Metric<double> partialCreditFraction; // 0..1
    core::Metric<core::Duration> recoveryEffort;
    core::Metric<double> estimateValue;
    core::Metric<double> estimateIntervalWidth;
    core::Metric<core::Duration> futureWorkload;
    core::Metric<int> alternativeCount;
    std::vector<core::Metric<double>> riskExposures;
    core::Metric<int> delegatableComponents;
    core::Metric<core::Duration> commitmentChangeCost;
};

struct AdvancedMetricValue {
    MetricKind kind;
    core::Availability availability{core::Availability::Unknown};
    std::optional<double> value;
    std::string unit;
    std::string basis;
};

// Computes the advanced metrics that the declared inputs support:
//   InterruptionCost        = interruptionCount * switchTime
//   ExternalProcessingTime  = input
//   Recurrence              = input
//   PartialCreditBehavior   = input
//   RecoveryEffort          = input
//   ConfidenceInEstimates   = 1 / (1 + interval width)   (derived, not a probability)
//   FutureWorkload          = input
//   AvailabilityOfAlternatives = input
//   RiskConcentration       = sum((exposure / total)^2) (Herfindahl index)
//   DelegationPossibilities = input
//   CostOfChangingCommitments = input
// A metric with any missing required input is returned as Unknown with no
// value, never as zero.
[[nodiscard]] std::vector<AdvancedMetricValue> computeAdvancedMetrics(const AdvancedMetricInputs& inputs);

} // namespace equilorien::decisions
