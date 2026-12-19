#include "Insights/ModelQuality.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace equilorien::insights {

ErrorSummary summarizeProjectionError(
    const std::vector<double>& projected,
    const std::vector<double>& actual)
{
    ErrorSummary summary;
    const std::size_t pairs = std::min(projected.size(), actual.size());
    if (pairs == 0) {
        return summary;
    }

    double absoluteTotal = 0.0;
    double squaredTotal = 0.0;
    double signedTotal = 0.0;
    for (std::size_t i = 0; i < pairs; ++i) {
        const double error = projected[i] - actual[i];
        absoluteTotal += std::fabs(error);
        squaredTotal += error * error;
        signedTotal += error;
    }

    summary.count = pairs;
    summary.meanAbsoluteError = absoluteTotal / static_cast<double>(pairs);
    summary.rootMeanSquaredError = std::sqrt(squaredTotal / static_cast<double>(pairs));
    summary.bias = signedTotal / static_cast<double>(pairs);
    return summary;
}

ModelQualityReport evaluateModelQuality(
    const std::vector<DurationObservation>& durationObservations,
    const std::vector<ProjectionObservation>& scoreObservations)
{
    ModelQualityReport report;

    // Duration: group paired minutes by responsibility type.
    std::map<std::string, std::pair<std::vector<double>, std::vector<double>>> durationGroups;
    auto& durationAll = durationGroups[std::string()];
    for (const auto& observation : durationObservations) {
        if (observation.estimated.seconds() <= 0 || observation.actual.seconds() <= 0) {
            continue;
        }
        const double estimated = observation.estimated.minutes();
        const double actual = observation.actual.minutes();
        durationAll.first.push_back(estimated);
        durationAll.second.push_back(actual);
        auto& group = durationGroups[observation.responsibilityTypeId];
        group.first.push_back(estimated);
        group.second.push_back(actual);
    }
    report.durationOverall = summarizeProjectionError(durationAll.first, durationAll.second);
    for (auto& [key, group] : durationGroups) {
        if (key.empty()) {
            continue;
        }
        report.durationByResponsibilityType.push_back(
            GroupedErrorSummary{key, summarizeProjectionError(group.first, group.second)});
    }

    // Score: group projected vs recorded by responsibility type.
    std::map<std::string, std::pair<std::vector<double>, std::vector<double>>> scoreGroups;
    auto& scoreAll = scoreGroups[std::string()];
    for (const auto& observation : scoreObservations) {
        scoreAll.first.push_back(observation.projectedScore);
        scoreAll.second.push_back(observation.recordedScore);
        auto& group = scoreGroups[observation.responsibilityTypeId];
        group.first.push_back(observation.projectedScore);
        group.second.push_back(observation.recordedScore);
    }
    report.scoreOverall = summarizeProjectionError(scoreAll.first, scoreAll.second);
    for (auto& [key, group] : scoreGroups) {
        if (key.empty()) {
            continue;
        }
        report.scoreByResponsibilityType.push_back(
            GroupedErrorSummary{key, summarizeProjectionError(group.first, group.second)});
    }

    return report;
}

} // namespace equilorien::insights
