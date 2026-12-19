#include "TestHarness.h"

#include "Projects/Milestone.h"

using namespace equilorien::projects;

TEST(MilestoneUtilityLinearByDefault)
{
    const MilestoneCurve curve;
    EXPECT_NEAR(milestoneUtility(0.0, curve), 0.0, 1e-12);
    EXPECT_NEAR(milestoneUtility(0.5, curve), 0.5, 1e-12);
    EXPECT_NEAR(milestoneUtility(1.0, curve), 1.0, 1e-12);
    EXPECT_NEAR(marginalMilestoneUtility(0.5, 0.6, curve), 0.1, 1e-12);
}

TEST(MilestoneUtilityMakesLastPortionDisproportionate)
{
    // 80% of a deployable artifact is nearly worthless; 100% ships it.
    const MilestoneCurve deployable{1.0, 0.2, 0.0, 1.0};
    EXPECT_NEAR(milestoneUtility(0.8, deployable), 0.16, 1e-12);
    EXPECT_NEAR(milestoneUtility(0.95, deployable), 0.19, 1e-12);
    EXPECT_NEAR(milestoneUtility(1.0, deployable), 1.0, 1e-12);
    EXPECT_NEAR(marginalMilestoneUtility(0.95, 1.0, deployable), 0.81, 1e-12);
    EXPECT_NEAR(marginalMilestoneUtility(0.0, 0.8, deployable), 0.16, 1e-12);
    EXPECT_FALSE(milestoneThresholdReached(0.95, deployable));
    EXPECT_TRUE(milestoneThresholdReached(1.0, deployable));
}

TEST(MilestoneUtilityThresholdBonus)
{
    const MilestoneCurve curve{0.8, 1.0, 0.15, 1.0};
    EXPECT_NEAR(milestoneUtility(0.79, curve), 0.79, 1e-12);
    EXPECT_NEAR(milestoneUtility(0.8, curve), 0.95, 1e-12);
    // A 0.01 step across the threshold is worth 0.16, not 0.01.
    EXPECT_NEAR(marginalMilestoneUtility(0.79, 0.8, curve), 0.16, 1e-12);
    EXPECT_NEAR(marginalMilestoneUtility(0.4, 0.41, curve), 0.01, 1e-12);
}

TEST(MilestoneUtilityExponentShapesCurve)
{
    const MilestoneCurve convex{1.0, 1.0, 0.0, 2.0};
    EXPECT_NEAR(milestoneUtility(0.5, convex), 0.25, 1e-12);

    const MilestoneCurve concave{1.0, 1.0, 0.0, 0.5};
    EXPECT_NEAR(milestoneUtility(0.25, concave), 0.5, 1e-12);
}

TEST(MilestoneUtilityClampsAndCaps)
{
    const MilestoneCurve curve{0.5, 1.0, 0.5, 1.0};
    EXPECT_NEAR(milestoneUtility(-0.5, curve), 0.0, 1e-12);
    EXPECT_NEAR(milestoneUtility(1.5, curve), 1.0, 1e-12);
    EXPECT_TRUE(milestoneThresholdReached(0.8, curve));
    EXPECT_TRUE(milestoneThresholdReached(0.5000000001, curve));
    EXPECT_FALSE(milestoneThresholdReached(0.49, curve));
}
