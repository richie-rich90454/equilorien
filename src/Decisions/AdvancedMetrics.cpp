#include "Decisions/AdvancedMetrics.h"

#include "Decisions/Metrics.h"

#include <algorithm>
#include <cmath>

namespace equilorien::decisions {
namespace {

int availabilityRank(core::Availability availability)
{
    switch (availability) {
    case core::Availability::Known: return 0;
    case core::Availability::Derived: return 1;
    case core::Availability::Estimated: return 2;
    case core::Availability::Defaulted: return 3;
    case core::Availability::Unknown: return 4;
    case core::Availability::NotApplicable: return 5;
    }
    return 5;
}

core::Availability combine(core::Availability a, core::Availability b)
{
    return availabilityRank(a) >= availabilityRank(b) ? a : b;
}

bool usable(core::Availability availability)
{
    return availability != core::Availability::Unknown
        && availability != core::Availability::NotApplicable;
}

std::string unitOf(MetricKind kind, const std::string& declared)
{
    if (!declared.empty()) {
        return declared;
    }
    const MetricDefinition* definition = findMetricDefinition(kind);
    return definition != nullptr ? definition->unit : std::string{};
}

AdvancedMetricValue unknown(MetricKind kind, std::string basis)
{
    return AdvancedMetricValue{
        kind,
        core::Availability::Unknown,
        std::nullopt,
        unitOf(kind, {}),
        std::move(basis)};
}

AdvancedMetricValue declared(MetricKind kind, double value, core::Availability availability, std::string unit, std::string basis)
{
    return AdvancedMetricValue{kind, availability, value, unitOf(kind, unit), std::move(basis)};
}

AdvancedMetricValue durationMetric(MetricKind kind, const core::Metric<core::Duration>& metric, const std::string& basis)
{
    if (!metric.hasValue() || !usable(metric.availability())) {
        return unknown(kind, basis + ": input is not known");
    }
    return declared(kind, metric.value().minutes(), metric.availability(), metric.provenance().unit, basis);
}

AdvancedMetricValue countMetric(MetricKind kind, const core::Metric<int>& metric, const std::string& basis)
{
    if (!metric.hasValue() || !usable(metric.availability())) {
        return unknown(kind, basis + ": input is not known");
    }
    return declared(kind, static_cast<double>(metric.value()), metric.availability(), metric.provenance().unit, basis);
}

AdvancedMetricValue fractionMetric(MetricKind kind, const core::Metric<double>& metric, const std::string& basis)
{
    if (!metric.hasValue() || !usable(metric.availability())) {
        return unknown(kind, basis + ": input is not known");
    }
    return declared(kind, metric.value(), metric.availability(), metric.provenance().unit, basis);
}

} // namespace

std::vector<AdvancedMetricValue> computeAdvancedMetrics(const AdvancedMetricInputs& inputs)
{
    std::vector<AdvancedMetricValue> values;
    values.reserve(11);

    if (inputs.interruptionCount.hasValue() && inputs.switchTime.hasValue()
        && usable(inputs.interruptionCount.availability()) && usable(inputs.switchTime.availability())) {
        const double count = static_cast<double>(inputs.interruptionCount.value());
        values.push_back(declared(
            MetricKind::InterruptionCost,
            count * inputs.switchTime.value().minutes(),
            combine(inputs.interruptionCount.availability(), inputs.switchTime.availability()),
            "minutes",
            "interruption count multiplied by the declared switching time"));
    } else {
        values.push_back(unknown(MetricKind::InterruptionCost, "requires an interruption count and a switching time"));
    }

    values.push_back(durationMetric(
        MetricKind::ExternalProcessingTime, inputs.externalProcessingTime, "declared external processing time"));
    values.push_back(countMetric(MetricKind::Recurrence, inputs.recurrenceCount, "declared recurrence count"));
    values.push_back(fractionMetric(
        MetricKind::PartialCreditBehavior, inputs.partialCreditFraction, "declared partial-credit fraction"));
    values.push_back(durationMetric(MetricKind::RecoveryEffort, inputs.recoveryEffort, "declared recovery effort"));

    if (inputs.estimateIntervalWidth.hasValue() && usable(inputs.estimateIntervalWidth.availability())) {
        const double width = std::max(0.0, inputs.estimateIntervalWidth.value());
        values.push_back(declared(
            MetricKind::ConfidenceInEstimates,
            1.0 / (1.0 + width),
            core::Availability::Derived,
            "relative-precision-0-1",
            "derived from the declared estimate interval width; a relative precision, not a probability"));
    } else {
        values.push_back(unknown(
            MetricKind::ConfidenceInEstimates, "requires a declared estimate interval width"));
    }

    values.push_back(durationMetric(MetricKind::FutureWorkload, inputs.futureWorkload, "declared future workload"));
    values.push_back(countMetric(
        MetricKind::AvailabilityOfAlternatives, inputs.alternativeCount, "declared number of alternatives"));
    values.push_back(countMetric(
        MetricKind::DelegationPossibilities, inputs.delegatableComponents, "declared delegable components"));
    values.push_back(durationMetric(
        MetricKind::CostOfChangingCommitments, inputs.commitmentChangeCost, "declared commitment change cost"));

    // Risk concentration is only meaningful when every exposure is known; a
    // partially known set would understate the concentration.
    bool exposuresKnown = !inputs.riskExposures.empty();
    double total = 0.0;
    for (const auto& exposure : inputs.riskExposures) {
        if (!exposure.hasValue() || !usable(exposure.availability())) {
            exposuresKnown = false;
            break;
        }
        total += std::max(0.0, exposure.value());
    }
    if (exposuresKnown && total > 0.0) {
        double index = 0.0;
        for (const auto& exposure : inputs.riskExposures) {
            const double share = std::max(0.0, exposure.value()) / total;
            index += share * share;
        }
        values.push_back(declared(
            MetricKind::RiskConcentration,
            index,
            core::Availability::Derived,
            "index-0-1",
            "Herfindahl index over the declared risk exposures"));
    } else {
        values.push_back(unknown(
            MetricKind::RiskConcentration,
            exposuresKnown ? "total risk exposure is zero" : "requires every risk exposure to be known"));
    }

    return values;
}

} // namespace equilorien::decisions
