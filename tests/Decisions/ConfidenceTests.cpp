#include "TestHarness.h"

#include "Decisions/Confidence.h"

#include <string>

using namespace equilorien;
using namespace equilorien::decisions;

TEST(confidence_reports_the_six_dimensions)
{
    ConfidenceInputs inputs;
    inputs.requiredInputs = 4;
    inputs.knownInputs = 4;
    inputs.solverStatus = core::SolverStatus::ProvenOptimal;
    inputs.recommendationStable = true;

    const ConfidenceReport report = buildConfidenceReport(inputs);
    EXPECT_EQ(report.dimensions.size(), std::size_t{6});
    for (const char* id : {"data-completeness", "estimation-quality", "model-applicability", "schedule-feasibility",
                           "solution-quality", "recommendation-stability"}) {
        EXPECT_TRUE(report.find(id) != nullptr);
        EXPECT_TRUE(report.find(id)->level != ConfidenceLevel::Unknown);
    }
}

TEST(confidence_data_completeness_reflects_known_inputs)
{
    ConfidenceInputs inputs;
    inputs.requiredInputs = 8;

    inputs.knownInputs = 3;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("data-completeness")->level == ConfidenceLevel::Low);
    inputs.knownInputs = 6;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("data-completeness")->level == ConfidenceLevel::Medium);
    inputs.knownInputs = 8;
    ConfidenceDimension dimension = *buildConfidenceReport(inputs).find("data-completeness");
    EXPECT_TRUE(dimension.level == ConfidenceLevel::High);
    EXPECT_TRUE(dimension.detail.find("8 of 8") != std::string::npos);

    ConfidenceInputs undeclared;
    EXPECT_TRUE(buildConfidenceReport(undeclared).find("data-completeness")->level == ConfidenceLevel::Unknown);
}

TEST(confidence_estimation_quality_distinguishes_defaults_from_estimates)
{
    ConfidenceInputs inputs;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("estimation-quality")->level == ConfidenceLevel::High);

    inputs.estimatedInputs = 2;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("estimation-quality")->level == ConfidenceLevel::Medium);

    inputs.defaultedInputs = 1;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("estimation-quality")->level == ConfidenceLevel::Low);
}

TEST(confidence_model_applicability_is_explicit)
{
    ConfidenceInputs inputs;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("model-applicability")->level == ConfidenceLevel::High);
    inputs.modelAssumptionsSatisfied = false;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("model-applicability")->level == ConfidenceLevel::Low);
}

TEST(confidence_schedule_feasibility_uses_validation_and_status)
{
    ConfidenceInputs inputs;
    inputs.solverStatus = core::SolverStatus::FeasibleHeuristic;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("schedule-feasibility")->level == ConfidenceLevel::High);

    inputs.validatorErrorCount = 2;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("schedule-feasibility")->level == ConfidenceLevel::Low);

    ConfidenceInputs unknown;
    unknown.solverStatus = core::SolverStatus::NoFeasibleWithinLimit;
    EXPECT_TRUE(buildConfidenceReport(unknown).find("schedule-feasibility")->level == ConfidenceLevel::Unknown);

    ConfidenceInputs infeasible;
    infeasible.solverStatus = core::SolverStatus::Infeasible;
    EXPECT_TRUE(buildConfidenceReport(infeasible).find("schedule-feasibility")->level == ConfidenceLevel::Low);
}

TEST(confidence_solution_quality_never_overclaims)
{
    ConfidenceInputs inputs;
    inputs.solverStatus = core::SolverStatus::ProvenOptimal;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("solution-quality")->level == ConfidenceLevel::High);

    inputs.solverStatus = core::SolverStatus::FeasibleHeuristic;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("solution-quality")->level == ConfidenceLevel::Medium);

    inputs.solverStatus = core::SolverStatus::Infeasible;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("solution-quality")->level == ConfidenceLevel::Low);

    inputs.solverStatus = core::SolverStatus::Cancelled;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("solution-quality")->level == ConfidenceLevel::Unknown);
}

TEST(confidence_stability_is_unknown_until_analyzed)
{
    ConfidenceInputs inputs;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("recommendation-stability")->level == ConfidenceLevel::Unknown);
    inputs.recommendationStable = false;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("recommendation-stability")->level == ConfidenceLevel::Low);
    inputs.recommendationStable = true;
    EXPECT_TRUE(buildConfidenceReport(inputs).find("recommendation-stability")->level == ConfidenceLevel::High);
}

TEST(confidence_has_no_aggregate_score)
{
    // The report is a list of dimensions; there is deliberately no overall
    // percentage or single confidence number.
    const ConfidenceReport report = buildConfidenceReport({});
    EXPECT_TRUE(report.find("overall") == nullptr);
    EXPECT_TRUE(report.find("confidence") == nullptr);
}
