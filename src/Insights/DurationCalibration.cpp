#include "Insights/DurationCalibration.h"

#include "Core/Uuid.h"
#include "Insights/Statistics.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <sstream>
#include <tuple>
#include <utility>

namespace equilorien::insights {

namespace {

constexpr double kSecondsPerDay = 24.0 * 60.0 * 60.0;

std::string formatDouble(double value, int decimals = 2)
{
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(decimals) << value;
    return stream.str();
}

core::Duration medianDuration(std::vector<core::Duration> durations)
{
    if (durations.empty()) {
        return core::Duration::zero();
    }
    std::sort(durations.begin(), durations.end());
    const std::size_t size = durations.size();
    if (size % 2 == 1) {
        return durations[size / 2];
    }
    const double minutes = 0.5
        * (durations[size / 2 - 1].minutes() + durations[size / 2].minutes());
    return core::Duration::fromMinutes(minutes);
}

} // namespace

bool CalibrationScope::matches(const DurationObservation& observation) const
{
    if (responsibilityTypeId && observation.responsibilityTypeId != *responsibilityTypeId) {
        return false;
    }
    if (domainId && observation.domainId != *domainId) {
        return false;
    }
    return true;
}

std::string CalibrationScope::describe() const
{
    std::ostringstream stream;
    stream << "type=" << (responsibilityTypeId ? *responsibilityTypeId : "*")
           << " domain=" << (domainId ? *domainId : "*");
    return stream.str();
}

DurationCalibrationConfig::DurationCalibrationConfig()
    : proposalIdFactory([] { return core::generateUuidV4(); })
{
}

DurationCalibrationOutcome calibrateDuration(
    const std::vector<DurationObservation>& observations,
    const CalibrationScope& scope,
    const DurationCalibrationConfig& config)
{
    DurationCalibrationOutcome outcome;
    outcome.scope = scope;
    auto& stats = outcome.statistics;

    if (!scope.isSpecified()) {
        outcome.reason = "calibration scope must specify a responsibility type and/or domain; "
                         "unrelated tasks are not interchangeable";
        return outcome;
    }

    std::vector<const DurationObservation*> comparable;
    for (const auto& observation : observations) {
        if (scope.matches(observation)) {
            comparable.push_back(&observation);
        }
    }

    std::vector<const DurationObservation*> usable;
    usable.reserve(comparable.size());
    for (const DurationObservation* observation : comparable) {
        if (observation->estimated.seconds() <= 0 || observation->actual.seconds() <= 0
            || !std::isfinite(observation->estimated.minutes())
            || !std::isfinite(observation->actual.minutes())) {
            ++stats.excludedInvalidCount;
            continue;
        }
        usable.push_back(observation);
    }
    stats.sampleSize = usable.size();

    const std::size_t required = std::max<std::size_t>(1, config.minimumSampleSize);
    if (stats.sampleSize < required) {
        outcome.reason = "insufficient comparable observations for " + scope.describe() + ": "
            + std::to_string(stats.sampleSize) + " available, " + std::to_string(required) + " required";
        return outcome;
    }

    core::Instant reference = config.asOf.value_or(usable.front()->completedAt);
    if (!config.asOf) {
        for (const DurationObservation* observation : usable) {
            reference = std::max(reference, observation->completedAt);
        }
    }
    stats.referenceTime = reference;

    const double halfLifeSeconds = static_cast<double>(config.halfLife.seconds());
    stats.halfLifeDays = halfLifeSeconds / kSecondsPerDay;

    std::vector<double> estimatedMinutes;
    std::vector<double> actualMinutes;
    std::vector<double> estimatedToActual;
    std::vector<double> actualToEstimated;
    std::vector<double> weights;
    estimatedMinutes.reserve(stats.sampleSize);
    actualMinutes.reserve(stats.sampleSize);
    estimatedToActual.reserve(stats.sampleSize);
    actualToEstimated.reserve(stats.sampleSize);
    weights.reserve(stats.sampleSize);

    std::size_t substantialOverruns = 0;
    for (const DurationObservation* observation : usable) {
        const double estimated = observation->estimated.minutes();
        const double actual = observation->actual.minutes();
        estimatedMinutes.push_back(estimated);
        actualMinutes.push_back(actual);
        estimatedToActual.push_back(estimated / actual);
        actualToEstimated.push_back(actual / estimated);
        if (actual >= config.substantialOverrunRatio * estimated) {
            ++substantialOverruns;
        }
        const double ageSeconds = static_cast<double>(
            std::chrono::duration_cast<std::chrono::seconds>(reference - observation->completedAt).count());
        weights.push_back(statistics::halfLifeWeight(ageSeconds, halfLifeSeconds));
    }

    std::vector<core::Duration> estimates;
    std::vector<core::Duration> actuals;
    estimates.reserve(usable.size());
    actuals.reserve(usable.size());
    for (const DurationObservation* observation : usable) {
        estimates.push_back(observation->estimated);
        actuals.push_back(observation->actual);
    }
    stats.medianEstimated = medianDuration(std::move(estimates));
    stats.medianActual = medianDuration(std::move(actuals));

    stats.medianEstimatedToActualRatio = statistics::median(estimatedToActual);
    stats.medianActualToEstimatedRatio = statistics::median(actualToEstimated);
    stats.madOfRatio = statistics::medianAbsoluteDeviation(actualToEstimated);
    stats.iqrOfRatio = statistics::interquartileRange(actualToEstimated);
    stats.substantialOverrunFrequency =
        static_cast<double>(substantialOverruns) / static_cast<double>(stats.sampleSize);
    stats.recencyWeightedMedianRatio = statistics::weightedMedian(actualToEstimated, weights);
    stats.meanFreshness = statistics::mean(weights);
    if (!std::isfinite(stats.recencyWeightedMedianRatio)) {
        stats.recencyWeightedMedianRatio = stats.medianActualToEstimatedRatio;
    }

    CalibrationProposal proposal;
    proposal.id = config.proposalIdFactory ? config.proposalIdFactory() : core::generateUuidV4();
    proposal.targetModel = "duration.estimate";
    proposal.suggestedMultiplier = stats.medianActualToEstimatedRatio;
    proposal.confidence = ConfidenceDimensions{
        stats.sampleSize, stats.madOfRatio, stats.meanFreshness};
    proposal.supportingObservationIds.reserve(usable.size());
    for (const DurationObservation* observation : usable) {
        proposal.supportingObservationIds.push_back(observation->id);
    }
    proposal.rationale = "Duration calibration for " + scope.describe() + " from "
        + std::to_string(stats.sampleSize) + " comparable observations: median actual/estimated ratio "
        + formatDouble(stats.medianActualToEstimatedRatio) + " (median estimated/actual "
        + formatDouble(stats.medianEstimatedToActualRatio) + "), MAD "
        + formatDouble(stats.madOfRatio) + ", IQR " + formatDouble(stats.iqrOfRatio)
        + ", substantial overruns " + formatDouble(100.0 * stats.substantialOverrunFrequency, 1) + "%, "
        + "recency-weighted ratio " + formatDouble(stats.recencyWeightedMedianRatio) + " with a "
        + formatDouble(stats.halfLifeDays, 1) + "-day half-life. "
          "This is a suggestion only: it is not applied automatically, and the historical observations "
          "are not modified.";
    outcome.proposal = std::move(proposal);
    return outcome;
}

std::vector<DurationCalibrationOutcome> calibrateDurationByGroup(
    const std::vector<DurationObservation>& observations,
    const DurationCalibrationConfig& config)
{
    std::map<std::pair<std::string, std::string>, std::vector<DurationObservation>> groups;
    for (const auto& observation : observations) {
        groups[{observation.responsibilityTypeId, observation.domainId}].push_back(observation);
    }

    std::vector<DurationCalibrationOutcome> outcomes;
    outcomes.reserve(groups.size());
    for (const auto& [key, group] : groups) {
        CalibrationScope scope;
        scope.responsibilityTypeId = key.first;
        scope.domainId = key.second;
        outcomes.push_back(calibrateDuration(group, scope, config));
    }
    return outcomes;
}

} // namespace equilorien::insights
