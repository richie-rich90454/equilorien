#pragma once

#include "Core/Types.h"
#include "Insights/CalibrationProposal.h"
#include "Insights/Observations.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::insights {

// Which observations count as comparable. At least one dimension must be
// given: a plumbing task and an exam are not interchangeable.
struct CalibrationScope {
    std::optional<std::string> responsibilityTypeId;
    std::optional<std::string> domainId;

    [[nodiscard]] bool isSpecified() const
    {
        return responsibilityTypeId.has_value() || domainId.has_value();
    }
    [[nodiscard]] bool matches(const DurationObservation& observation) const;
    [[nodiscard]] std::string describe() const;
};

struct DurationCalibrationConfig {
    std::size_t minimumSampleSize{5};
    // Recency half-life for exponential weighting.
    core::Duration halfLife{core::Duration::fromMinutes(60.0 * 24.0 * 90.0)};
    // A session counts as a substantial overrun when
    // actual >= substantialOverrunRatio * estimated.
    double substantialOverrunRatio{1.25};
    // Reference time for recency. Defaults to the latest completedAt in the
    // comparable sample.
    std::optional<core::Instant> asOf;
    // Deterministic ids can be injected by tests.
    std::function<std::string()> proposalIdFactory;

    DurationCalibrationConfig();
};

struct DurationCalibrationStatistics {
    std::size_t sampleSize{0};
    std::size_t excludedInvalidCount{0};
    core::Duration medianEstimated{};
    core::Duration medianActual{};
    // median(estimated / actual)
    double medianEstimatedToActualRatio{0.0};
    // median(actual / estimated): the empirical correction to apply to estimates.
    double medianActualToEstimatedRatio{0.0};
    // Robust spread of actual/estimated: MAD around its median.
    double madOfRatio{0.0};
    double iqrOfRatio{0.0};
    double substantialOverrunFrequency{0.0};
    // Recency-weighted median of actual/estimated.
    double recencyWeightedMedianRatio{0.0};
    // Mean recency weight in [0, 1].
    double meanFreshness{0.0};
    double halfLifeDays{0.0};
    core::Instant referenceTime{};
};

struct DurationCalibrationOutcome {
    CalibrationScope scope;
    // Present only when the sample was sufficient. Anything else returns no
    // proposal plus an explicit reason; no correction is fabricated.
    std::optional<CalibrationProposal> proposal;
    std::string reason;
    DurationCalibrationStatistics statistics;

    [[nodiscard]] bool hasProposal() const { return proposal.has_value(); }
};

// Calibrates one explicit scope. When the scope specifies nothing, no
// proposal is produced: use calibrateDurationByGroup instead of pooling
// unrelated work.
[[nodiscard]] DurationCalibrationOutcome calibrateDuration(
    const std::vector<DurationObservation>& observations,
    const CalibrationScope& scope,
    const DurationCalibrationConfig& config = {});

// Calibrates each (responsibility type, domain) group independently. Groups
// are never merged.
[[nodiscard]] std::vector<DurationCalibrationOutcome> calibrateDurationByGroup(
    const std::vector<DurationObservation>& observations,
    const DurationCalibrationConfig& config = {});

} // namespace equilorien::insights
