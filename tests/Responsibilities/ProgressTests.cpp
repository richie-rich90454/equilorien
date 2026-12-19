#include "TestHarness.h"

#include "Responsibilities/Progress.h"

using namespace equilorien::responsibilities;

TEST(ProgressLinearBelowThreshold)
{
    const CompletionCurve curve{1.0, 0.0};
    EXPECT_NEAR(completionValue(0.0, curve), 0.0, 1e-12);
    EXPECT_NEAR(completionValue(0.85, curve), 0.85, 1e-12);
    EXPECT_NEAR(completionValue(0.95, curve), 0.95, 1e-12);
    // Without a crossed threshold, 95% is only ten points better than 85%.
    EXPECT_NEAR(marginalCompletionValue(0.85, 0.95, curve), 0.10, 1e-12);
    EXPECT_FALSE(reachedThreshold(0.95, curve));
    EXPECT_TRUE(reachedThreshold(1.0, curve));
}

TEST(ProgressThresholdMakesLastPartDisproportionate)
{
    const CompletionCurve curve{0.8, 0.1};
    EXPECT_NEAR(completionValue(0.79, curve), 0.79, 1e-12);
    EXPECT_NEAR(completionValue(0.81, curve), 0.91, 1e-12);
    // The same 0.02 step yields 0.02 elsewhere and 0.12 across the threshold.
    EXPECT_NEAR(marginalCompletionValue(0.50, 0.52, curve), 0.02, 1e-12);
    EXPECT_NEAR(marginalCompletionValue(0.79, 0.81, curve), 0.12, 1e-12);
}

TEST(ProgressValueIsCapped)
{
    const CompletionCurve curve{0.5, 0.5};
    EXPECT_NEAR(completionValue(1.0, curve), 1.0, 1e-12);
    EXPECT_NEAR(completionValue(0.6, curve), 1.0, 1e-12);
}

TEST(ProgressMakeProgressClampsAndFlags)
{
    const CompletionCurve curve{0.9, 0.2};
    const Progress below = makeProgress(0.5, curve);
    EXPECT_NEAR(below.fraction, 0.5, 1e-12);
    EXPECT_FALSE(below.reachedCompletionThreshold);

    const Progress exact = makeProgress(0.9, curve);
    EXPECT_TRUE(exact.reachedCompletionThreshold);

    const Progress above = makeProgress(1.5, curve);
    EXPECT_NEAR(above.fraction, 1.0, 1e-12);
    EXPECT_TRUE(above.reachedCompletionThreshold);

    const Progress negative = makeProgress(-0.3, 0.5);
    EXPECT_NEAR(negative.fraction, 0.0, 1e-12);
    EXPECT_FALSE(negative.reachedCompletionThreshold);
}
