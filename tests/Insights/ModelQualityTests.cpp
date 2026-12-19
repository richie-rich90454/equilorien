#include "Insights/ModelQuality.h"

#include "TestHarness.h"

#include <cmath>
#include <string>
#include <vector>

using equilorien::core::Duration;
using equilorien::insights::DurationObservation;
using equilorien::insights::ObservationId;
using equilorien::insights::ProjectionObservation;
using equilorien::insights::evaluateModelQuality;
using equilorien::insights::summarizeProjectionError;

namespace {

DurationObservation durationObservation(
    int index,
    const std::string& type,
    double estimatedMinutes,
    double actualMinutes)
{
    DurationObservation record;
    record.id = ObservationId("dur-" + std::to_string(index));
    record.responsibilityTypeId = type;
    record.domainId = "academics";
    record.estimated = Duration::fromMinutes(estimatedMinutes);
    record.actual = Duration::fromMinutes(actualMinutes);
    return record;
}

ProjectionObservation scoreObservation(int index, const std::string& type, double projected, double recorded)
{
    ProjectionObservation record;
    record.id = ObservationId("score-" + std::to_string(index));
    record.responsibilityTypeId = type;
    record.domainId = "academics";
    record.projectedScore = projected;
    record.recordedScore = recorded;
    return record;
}

const equilorien::insights::ErrorSummary* findGroup(
    const std::vector<equilorien::insights::GroupedErrorSummary>& groups,
    const std::string& key)
{
    for (const auto& group : groups) {
        if (group.key == key) {
            return &group.summary;
        }
    }
    return nullptr;
}

} // namespace

TEST(errorSummaryComputesMaeRmseAndBias)
{
    const auto summary = summarizeProjectionError({10.0, 20.0, 30.0}, {12.0, 18.0, 36.0});

    EXPECT_EQ(summary.count, static_cast<std::size_t>(3));
    EXPECT_NEAR(summary.meanAbsoluteError, 10.0 / 3.0, 1e-9);
    EXPECT_NEAR(summary.rootMeanSquaredError, std::sqrt(44.0 / 3.0), 1e-9);
    EXPECT_NEAR(summary.bias, -2.0, 1e-9);
    EXPECT_TRUE(summary.hasSamples());
}

TEST(modelQualityReportsPerTypeBreakdown)
{
    std::vector<DurationObservation> durations;
    durations.push_back(durationObservation(0, "study", 60.0, 90.0));
    durations.push_back(durationObservation(1, "study", 120.0, 100.0));
    durations.push_back(durationObservation(2, "chores", 30.0, 30.0));

    std::vector<ProjectionObservation> scores;
    scores.push_back(scoreObservation(0, "study", 80.0, 70.0));
    scores.push_back(scoreObservation(1, "study", 60.0, 65.0));

    const auto report = evaluateModelQuality(durations, scores);

    EXPECT_EQ(report.durationOverall.count, static_cast<std::size_t>(3));
    EXPECT_NEAR(report.durationOverall.meanAbsoluteError, 50.0 / 3.0, 1e-9);
    EXPECT_NEAR(report.durationOverall.bias, -10.0 / 3.0, 1e-9);

    const auto* studyDuration = findGroup(report.durationByResponsibilityType, "study");
    EXPECT_TRUE(studyDuration != nullptr);
    if (studyDuration != nullptr) {
        EXPECT_EQ(studyDuration->count, static_cast<std::size_t>(2));
        EXPECT_NEAR(studyDuration->meanAbsoluteError, 25.0, 1e-9);
        EXPECT_NEAR(studyDuration->bias, -5.0, 1e-9);
    }

    const auto* choresDuration = findGroup(report.durationByResponsibilityType, "chores");
    EXPECT_TRUE(choresDuration != nullptr);
    if (choresDuration != nullptr) {
        EXPECT_EQ(choresDuration->count, static_cast<std::size_t>(1));
        EXPECT_NEAR(choresDuration->meanAbsoluteError, 0.0, 1e-9);
    }

    EXPECT_EQ(report.scoreOverall.count, static_cast<std::size_t>(2));
    EXPECT_NEAR(report.scoreOverall.meanAbsoluteError, 7.5, 1e-9);
    EXPECT_NEAR(report.scoreOverall.bias, 2.5, 1e-9);
    EXPECT_NEAR(report.scoreOverall.rootMeanSquaredError, std::sqrt(62.5), 1e-9);

    const auto* studyScore = findGroup(report.scoreByResponsibilityType, "study");
    EXPECT_TRUE(studyScore != nullptr);
    if (studyScore != nullptr) {
        EXPECT_EQ(studyScore->count, static_cast<std::size_t>(2));
    }
}

TEST(modelQualityWithNoObservationsReportsZeroSamples)
{
    const auto report = evaluateModelQuality({}, {});
    EXPECT_FALSE(report.durationOverall.hasSamples());
    EXPECT_FALSE(report.scoreOverall.hasSamples());
    EXPECT_TRUE(report.durationByResponsibilityType.empty());
    EXPECT_TRUE(report.scoreByResponsibilityType.empty());
}
