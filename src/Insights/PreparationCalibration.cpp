#include "Insights/PreparationCalibration.h"

#include "Insights/Statistics.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace equilorien::insights {

namespace {

constexpr const char* kCaution =
    "Correlation does not imply causation: a higher score after longer preparation does not prove "
    "that preparation caused it. Difficulty, prior knowledge, assessment length and other factors "
    "may explain the association.";

std::string formatDouble(double value, int decimals = 3)
{
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(decimals) << value;
    return stream.str();
}

} // namespace

PreparationAnalysis analyzePreparation(
    const std::vector<PreparationObservation>& observations,
    const PreparationAnalysisConfig& config)
{
    PreparationAnalysis analysis;
    analysis.caution = kCaution;

    std::vector<double> preparedMinutes;
    std::vector<double> scoreFractions;
    preparedMinutes.reserve(observations.size());
    scoreFractions.reserve(observations.size());

    for (const auto& observation : observations) {
        const double maxPoints = observation.maxScore.points();
        const double prepared = observation.minutesPrepared.minutes();
        if (!(maxPoints > 0.0) || !(prepared >= 0.0) || !std::isfinite(prepared)) {
            ++analysis.excludedInvalidCount;
            continue;
        }
        const double fraction = std::clamp(observation.resultingScore.points() / maxPoints, 0.0, 1.0);
        preparedMinutes.push_back(prepared);
        scoreFractions.push_back(fraction);
    }

    analysis.sampleSize = preparedMinutes.size();
    const std::size_t required = std::max<std::size_t>(1, config.minimumSampleSize);
    if (analysis.sampleSize == 0) {
        analysis.reason = "no valid preparation observations";
        return analysis;
    }

    analysis.hasDescriptiveStatistics = analysis.sampleSize >= required;
    if (!analysis.hasDescriptiveStatistics) {
        analysis.reason = "insufficient observations for a descriptive summary: "
            + std::to_string(analysis.sampleSize) + " available, " + std::to_string(required) + " required";
        return analysis;
    }

    analysis.meanPreparedMinutes = statistics::mean(preparedMinutes);
    analysis.standardDeviationPreparedMinutes = statistics::sampleStandardDeviation(preparedMinutes);
    analysis.meanScoreFraction = statistics::mean(scoreFractions);
    analysis.standardDeviationScoreFraction = statistics::sampleStandardDeviation(scoreFractions);
    analysis.correlationPreparationScore = statistics::pearsonCorrelation(preparedMinutes, scoreFractions);

    if (config.configuredModel && config.configuredModel->assumesLinearEfficiency) {
        const auto slopePerMinute = statistics::linearSlope(preparedMinutes, scoreFractions);
        if (slopePerMinute) {
            AssumedEfficiencyEstimate estimate;
            estimate.modelId = config.configuredModel->modelId;
            estimate.scoreFractionPerPreparedHour = *slopePerMinute * 60.0;
            estimate.label = "Assumption-based estimate under model '" + config.configuredModel->modelId
                + "' (assumes score improvement is proportional to preparation time). "
                  "It is not a causal estimate: " + formatDouble(estimate.scoreFractionPerPreparedHour)
                + " score fraction per prepared hour is descriptive under that assumption only.";
            analysis.assumedEfficiency = std::move(estimate);
        } else {
            analysis.reason = "configured efficiency model was not estimated: preparation time has no variation";
        }
    }

    return analysis;
}

} // namespace equilorien::insights
