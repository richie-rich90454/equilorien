#include "Academics/Preparation.h"

#include "TestHarness.h"

#include <cmath>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

PreparationCurve linear(double base, double max)
{
    PreparationCurve curve;
    curve.kind = CurveKind::Linear;
    curve.baseScore = base;
    curve.maxScore = max;
    curve.minutesToMax = 100;
    return curve;
}

} // namespace

TEST(preparationLinearCurve)
{
    const PreparationCurve curve = linear(0.2, 0.9);
    EXPECT_NEAR(scoreAt(curve, 0), 0.2, 1e-12);
    EXPECT_NEAR(scoreAt(curve, 50), 0.55, 1e-12);
    EXPECT_NEAR(scoreAt(curve, 200), 0.9, 1e-12);
    EXPECT_NEAR(marginalBenefit(curve, 50, 10), (scoreAt(curve, 60) - scoreAt(curve, 50)) / 10.0, 1e-12);
    EXPECT_TRUE(validateCurve(curve).ok());
}

TEST(preparationDiminishingReturns)
{
    PreparationCurve curve;
    curve.kind = CurveKind::DiminishingReturns;
    curve.baseScore = 0.0;
    curve.maxScore = 1.0;
    curve.diminishingTauMinutes = 60;
    EXPECT_NEAR(scoreAt(curve, 60), 1.0 - std::exp(-1.0), 1e-12);
    EXPECT_NEAR(scoreAt(curve, 0), 0.0, 1e-12);
    // Marginal benefit decreases with time.
    EXPECT_TRUE(marginalBenefit(curve, 10, 10) > marginalBenefit(curve, 100, 10));
    EXPECT_TRUE(isMonotoneNonDecreasing(curve, 300, 5));
}

TEST(preparationControlPoints)
{
    PreparationCurve curve;
    curve.kind = CurveKind::ControlPoints;
    curve.baseScore = 0.0;
    curve.maxScore = 1.0;
    curve.controlPoints = {{30, 0.2}, {60, 0.6}, {120, 0.9}};
    EXPECT_NEAR(scoreAt(curve, 0), 0.0, 1e-12);
    EXPECT_NEAR(scoreAt(curve, 45), 0.4, 1e-12);
    EXPECT_NEAR(scoreAt(curve, 60), 0.6, 1e-12);
    EXPECT_NEAR(scoreAt(curve, 200), 0.9, 1e-12);
    EXPECT_TRUE(validateCurve(curve).ok());
    EXPECT_TRUE(isMonotoneNonDecreasing(curve, 150, 1));
}

TEST(preparationControlPointValidation)
{
    PreparationCurve decreasing;
    decreasing.kind = CurveKind::ControlPoints;
    decreasing.controlPoints = {{30, 0.6}, {60, 0.2}};
    EXPECT_FALSE(validateCurve(decreasing).ok());
    EXPECT_FALSE(isMonotoneNonDecreasing(decreasing, 100, 1));

    PreparationCurve unsorted;
    unsorted.kind = CurveKind::ControlPoints;
    unsorted.controlPoints = {{60, 0.2}, {30, 0.4}};
    EXPECT_FALSE(validateCurve(unsorted).ok());
}

TEST(preparationThresholdIsNonConcave)
{
    PreparationCurve curve;
    curve.kind = CurveKind::Threshold;
    curve.baseScore = 0.1;
    curve.maxScore = 1.0;
    curve.minutesToMax = 120;
    curve.thresholdMinutes = 60;
    curve.thresholdPreScore = 0.4;
    curve.thresholdPostScore = 0.7;
    EXPECT_NEAR(scoreAt(curve, 30), 0.25, 1e-12);
    EXPECT_NEAR(scoreAt(curve, 60), 0.7, 1e-12);
    EXPECT_NEAR(scoreAt(curve, 90), 0.85, 1e-12);
    EXPECT_TRUE(validateCurve(curve).ok());
    EXPECT_TRUE(isMonotoneNonDecreasing(curve, 120, 1));
    // The interval containing the jump has a higher average benefit than one
    // after it, even though the later interval starts higher.
    EXPECT_TRUE(marginalBenefit(curve, 50, 20) > marginalBenefit(curve, 70, 20));

    PreparationCurve invalid = curve;
    invalid.thresholdPostScore = 0.2;
    EXPECT_FALSE(validateCurve(invalid).ok());
}

TEST(preparationUncertaintyRange)
{
    CurveUncertainty uncertainty;
    uncertainty.low = linear(0.1, 0.5);
    uncertainty.typical = linear(0.2, 0.7);
    uncertainty.high = linear(0.3, 0.9);
    const ScoreRange range = uncertaintyAt(uncertainty, 50);
    EXPECT_TRUE(range.low < range.typical);
    EXPECT_TRUE(range.typical < range.high);
    EXPECT_NEAR(range.typical, 0.45, 1e-12);
}

TEST(preparationAssessmentScore)
{
    Assessment assessment;
    assessment.maxScore = core::Metric<double>::known(200);
    const auto score = expectedAssessmentScore(assessment, linear(0.0, 1.0), 50);
    EXPECT_TRUE(score.hasValue());
    EXPECT_NEAR(score.value(), 100.0, 1e-12);

    Assessment unknownMaximum;
    EXPECT_FALSE(expectedAssessmentScore(unknownMaximum, linear(0.0, 1.0), 50).hasValue());
}
