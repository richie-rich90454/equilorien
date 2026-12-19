#include "Insights/DurationCalibration.h"

#include "TestHarness.h"

#include <chrono>
#include <string>
#include <vector>

using equilorien::core::Duration;
using equilorien::core::Instant;
using equilorien::insights::CalibrationScope;
using equilorien::insights::DurationCalibrationConfig;
using equilorien::insights::DurationObservation;
using equilorien::insights::ObservationId;
using equilorien::insights::calibrateDuration;
using equilorien::insights::calibrateDurationByGroup;

namespace {

Instant daysAfterEpoch(int days)
{
    return Instant(std::chrono::seconds(static_cast<std::int64_t>(days) * 86400));
}

DurationObservation observation(
    int index,
    const std::string& type,
    const std::string& domain,
    double estimatedMinutes,
    double actualMinutes,
    Instant completedAt)
{
    DurationObservation record;
    record.id = ObservationId("obs-" + std::to_string(index));
    record.responsibilityTypeId = type;
    record.domainId = domain;
    record.estimated = Duration::fromMinutes(estimatedMinutes);
    record.actual = Duration::fromMinutes(actualMinutes);
    record.completedAt = completedAt;
    return record;
}

DurationCalibrationConfig deterministicConfig()
{
    DurationCalibrationConfig config;
    config.proposalIdFactory = [] { return std::string("proposal-fixed"); };
    return config;
}

} // namespace

TEST(insufficientDataReturnsNoProposal)
{
    std::vector<DurationObservation> observations;
    for (int i = 0; i < 3; ++i) {
        observations.push_back(observation(i, "study", "academics", 60.0, 90.0, daysAfterEpoch(i)));
    }

    CalibrationScope scope;
    scope.responsibilityTypeId = "study";
    const auto outcome = calibrateDuration(observations, scope, deterministicConfig());

    EXPECT_FALSE(outcome.hasProposal());
    EXPECT_TRUE(!outcome.reason.empty());
    EXPECT_TRUE(outcome.reason.find("insufficient") != std::string::npos);
    EXPECT_EQ(outcome.statistics.sampleSize, static_cast<std::size_t>(3));
}

TEST(unspecifiedScopeRefusesToPoolUnrelatedWork)
{
    std::vector<DurationObservation> observations;
    for (int i = 0; i < 5; ++i) {
        observations.push_back(observation(i, i < 3 ? "study" : "chores", "mixed", 60.0, 90.0, daysAfterEpoch(i)));
    }

    const auto outcome = calibrateDuration(observations, CalibrationScope{}, deterministicConfig());
    EXPECT_FALSE(outcome.hasProposal());
    EXPECT_TRUE(outcome.reason.find("scope") != std::string::npos);
}

TEST(medianRatioIsReported)
{
    std::vector<DurationObservation> observations;
    const double actualMinutes[] = {90.0, 120.0, 120.0, 150.0, 180.0};
    for (int i = 0; i < 5; ++i) {
        observations.push_back(observation(i, "study", "academics", 60.0, actualMinutes[i], daysAfterEpoch(i)));
    }

    CalibrationScope scope;
    scope.responsibilityTypeId = "study";
    const auto outcome = calibrateDuration(observations, scope, deterministicConfig());

    EXPECT_TRUE(outcome.hasProposal());
    EXPECT_NEAR(outcome.statistics.medianActualToEstimatedRatio, 2.0, 1e-9);
    EXPECT_NEAR(outcome.statistics.medianEstimatedToActualRatio, 0.5, 1e-9);
    EXPECT_NEAR(outcome.statistics.madOfRatio, 0.5, 1e-9);
    EXPECT_NEAR(outcome.statistics.substantialOverrunFrequency, 1.0, 1e-9);
    EXPECT_NEAR(outcome.proposal->suggestedMultiplier, 2.0, 1e-9);
    EXPECT_EQ(outcome.proposal->supportingObservationIds.size(), static_cast<std::size_t>(5));
    EXPECT_EQ(outcome.proposal->id, std::string("proposal-fixed"));
}

TEST(recencyWeightingFavorsRecentObservations)
{
    std::vector<DurationObservation> observations;
    // Three old observations with ratio 1.0, two recent ones with ratio 3.0.
    for (int i = 0; i < 3; ++i) {
        observations.push_back(observation(i, "study", "academics", 60.0, 60.0, daysAfterEpoch(0)));
    }
    for (int i = 3; i < 5; ++i) {
        observations.push_back(observation(i, "study", "academics", 60.0, 180.0, daysAfterEpoch(100)));
    }

    DurationCalibrationConfig config = deterministicConfig();
    config.halfLife = Duration::fromMinutes(10.0 * 24.0 * 60.0);
    config.asOf = daysAfterEpoch(100);

    CalibrationScope scope;
    scope.responsibilityTypeId = "study";
    const auto outcome = calibrateDuration(observations, scope, config);

    EXPECT_TRUE(outcome.hasProposal());
    EXPECT_NEAR(outcome.statistics.medianActualToEstimatedRatio, 1.0, 1e-9);
    EXPECT_NEAR(outcome.statistics.recencyWeightedMedianRatio, 3.0, 1e-9);
    EXPECT_TRUE(outcome.statistics.recencyWeightedMedianRatio > outcome.statistics.medianActualToEstimatedRatio);
    EXPECT_TRUE(outcome.statistics.meanFreshness > 0.0);
    EXPECT_TRUE(outcome.statistics.meanFreshness < 0.5);
}

TEST(differentResponsibilityTypesAreNotMixed)
{
    std::vector<DurationObservation> observations;
    for (int i = 0; i < 5; ++i) {
        observations.push_back(observation(i, "study", "academics", 60.0, 120.0, daysAfterEpoch(i)));
    }
    for (int i = 5; i < 10; ++i) {
        observations.push_back(observation(i, "chores", "household", 60.0, 30.0, daysAfterEpoch(i)));
    }

    CalibrationScope studyScope;
    studyScope.responsibilityTypeId = "study";
    const auto studyOutcome = calibrateDuration(observations, studyScope, deterministicConfig());
    EXPECT_TRUE(studyOutcome.hasProposal());
    EXPECT_EQ(studyOutcome.statistics.sampleSize, static_cast<std::size_t>(5));
    EXPECT_NEAR(studyOutcome.proposal->suggestedMultiplier, 2.0, 1e-9);

    CalibrationScope choresScope;
    choresScope.responsibilityTypeId = "chores";
    const auto choresOutcome = calibrateDuration(observations, choresScope, deterministicConfig());
    EXPECT_TRUE(choresOutcome.hasProposal());
    EXPECT_NEAR(choresOutcome.proposal->suggestedMultiplier, 0.5, 1e-9);

    int counter = 0;
    DurationCalibrationConfig config;
    config.proposalIdFactory = [&counter] { return "group-" + std::to_string(counter++); };
    const auto grouped = calibrateDurationByGroup(observations, config);
    EXPECT_EQ(grouped.size(), static_cast<std::size_t>(2));
    for (const auto& outcome : grouped) {
        EXPECT_TRUE(outcome.hasProposal());
        EXPECT_EQ(outcome.statistics.sampleSize, static_cast<std::size_t>(5));
    }
}

TEST(invalidObservationsAreExcludedNotGuessed)
{
    std::vector<DurationObservation> observations;
    for (int i = 0; i < 4; ++i) {
        observations.push_back(observation(i, "study", "academics", 60.0, 90.0, daysAfterEpoch(i)));
    }
    observations.push_back(observation(4, "study", "academics", 60.0, 0.0, daysAfterEpoch(4)));

    CalibrationScope scope;
    scope.responsibilityTypeId = "study";
    const auto outcome = calibrateDuration(observations, scope, deterministicConfig());

    EXPECT_FALSE(outcome.hasProposal());
    EXPECT_EQ(outcome.statistics.sampleSize, static_cast<std::size_t>(4));
    EXPECT_EQ(outcome.statistics.excludedInvalidCount, static_cast<std::size_t>(1));
}
