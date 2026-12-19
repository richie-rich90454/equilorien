#include "Insights/PreparationCalibration.h"

#include "TestHarness.h"

#include <string>
#include <vector>

using equilorien::core::Duration;
using equilorien::core::Ordinal;
using equilorien::core::Score;
using equilorien::insights::ObservationId;
using equilorien::insights::PreparationAnalysisConfig;
using equilorien::insights::PreparationEfficiencyModelConfig;
using equilorien::insights::PreparationObservation;
using equilorien::insights::analyzePreparation;

namespace {

PreparationObservation observation(
    int index,
    double preparedMinutes,
    double score,
    double maxScore = 100.0,
    Ordinal difficulty = Ordinal::Medium)
{
    PreparationObservation record;
    record.id = ObservationId("prep-" + std::to_string(index));
    record.assessmentId = "assessment-" + std::to_string(index);
    record.minutesPrepared = Duration::fromMinutes(preparedMinutes);
    record.resultingScore = Score(score);
    record.maxScore = Score(maxScore);
    record.difficulty = difficulty;
    record.preparationMethod = "reading";
    return record;
}

std::vector<PreparationObservation> correlatedSample()
{
    std::vector<PreparationObservation> observations;
    const double minutes[] = {60.0, 120.0, 180.0, 240.0, 300.0, 360.0};
    const double scores[] = {50.0, 55.0, 60.0, 65.0, 70.0, 75.0};
    for (int i = 0; i < 6; ++i) {
        observations.push_back(observation(i, minutes[i], scores[i]));
    }
    return observations;
}

} // namespace

TEST(preparationAnalysisRefusesToClaimCausality)
{
    const auto analysis = analyzePreparation(correlatedSample());

    EXPECT_TRUE(analysis.hasDescriptiveStatistics);
    EXPECT_EQ(analysis.sampleSize, static_cast<std::size_t>(6));
    EXPECT_TRUE(analysis.correlationPreparationScore.has_value());
    EXPECT_NEAR(*analysis.correlationPreparationScore, 1.0, 1e-9);
    EXPECT_TRUE(analysis.caution.find("does not imply causation") != std::string::npos);
    // No efficiency parameter without an explicitly configured model.
    EXPECT_FALSE(analysis.assumedEfficiency.has_value());
}

TEST(preparationAnalysisReportsSpreadAndSampleSize)
{
    const auto analysis = analyzePreparation(correlatedSample());

    EXPECT_EQ(analysis.sampleSize, static_cast<std::size_t>(6));
    EXPECT_NEAR(analysis.meanPreparedMinutes, 210.0, 1e-9);
    EXPECT_TRUE(analysis.standardDeviationPreparedMinutes > 0.0);
    EXPECT_NEAR(analysis.meanScoreFraction, 0.625, 1e-9);
    EXPECT_TRUE(analysis.standardDeviationScoreFraction > 0.0);
}

TEST(efficiencyParameterOnlyUnderConfiguredAssumption)
{
    PreparationAnalysisConfig config;
    config.configuredModel = PreparationEfficiencyModelConfig{"linear-prep", true};

    const auto analysis = analyzePreparation(correlatedSample(), config);
    EXPECT_TRUE(analysis.assumedEfficiency.has_value());
    EXPECT_EQ(analysis.assumedEfficiency->modelId, std::string("linear-prep"));
    // 5 percentage points per 60 minutes = 0.05 score fraction per hour.
    EXPECT_NEAR(analysis.assumedEfficiency->scoreFractionPerPreparedHour, 0.05, 1e-9);
    EXPECT_TRUE(analysis.assumedEfficiency->label.find("Assumption") != std::string::npos);
    EXPECT_TRUE(analysis.assumedEfficiency->label.find("not a causal estimate") != std::string::npos);
}

TEST(preparationAnalysisWithInsufficientDataReportsReason)
{
    std::vector<PreparationObservation> observations;
    observations.push_back(observation(0, 60.0, 50.0));
    observations.push_back(observation(1, 120.0, 55.0));

    PreparationAnalysisConfig config;
    config.configuredModel = PreparationEfficiencyModelConfig{"linear-prep", true};

    const auto analysis = analyzePreparation(observations, config);
    EXPECT_FALSE(analysis.hasDescriptiveStatistics);
    EXPECT_TRUE(!analysis.reason.empty());
    EXPECT_FALSE(analysis.assumedEfficiency.has_value());
    EXPECT_TRUE(!analysis.caution.empty());
}

TEST(preparationAnalysisExcludesInvalidObservations)
{
    std::vector<PreparationObservation> observations = correlatedSample();
    observations.push_back(observation(99, 90.0, 40.0, 0.0));

    const auto analysis = analyzePreparation(observations);
    EXPECT_EQ(analysis.sampleSize, static_cast<std::size_t>(6));
    EXPECT_EQ(analysis.excludedInvalidCount, static_cast<std::size_t>(1));
}
