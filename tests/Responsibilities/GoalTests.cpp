#include "Responsibilities/Goal.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <string>
#include <utility>
#include <vector>

using namespace equilorien::responsibilities;
using equilorien::testing::responsibilityId;

namespace {

Goal makeGoal(double target, double current)
{
    Goal goal;
    goal.id = GoalId("g1");
    goal.title = "Finish the thesis";
    goal.targetValue = target;
    goal.currentValue = current;
    return goal;
}

} // namespace

TEST(GoalProgressIsClampedAndMeasurable)
{
    Goal goal = makeGoal(10.0, 4.0);
    EXPECT_NEAR(goal.progressFraction(), 0.4, 1e-12);
    EXPECT_FALSE(goal.achieved());

    goal.currentValue = 12.0;
    EXPECT_NEAR(goal.progressFraction(), 1.0, 1e-12);
    EXPECT_TRUE(goal.achieved());

    // A target of zero (or less) is already met, not a division by zero.
    goal = makeGoal(0.0, 0.0);
    EXPECT_NEAR(goal.progressFraction(), 1.0, 1e-12);
    EXPECT_TRUE(goal.achieved());
}

TEST(GoalIsDistinctFromResponsibility)
{
    Goal goal = makeGoal(1.0, 0.0);
    goal.domainId = "academics";
    goal.anchor = responsibilityId("r1");
    // A goal has no lifecycle state and no work session; it points at the
    // responsibilities that do the work instead.
    goal.contributingResponsibilities = {responsibilityId("r1"), responsibilityId("r2")};
    EXPECT_EQ(goal.contributingResponsibilities.size(), std::size_t{2});
    EXPECT_TRUE(goal.anchor.has_value());
}

TEST(GoalAggregatesContributingProgress)
{
    Goal goal = makeGoal(1.0, 0.0);
    goal.contributingResponsibilities = {responsibilityId("a"), responsibilityId("b")};
    EXPECT_NEAR(aggregatedProgress(goal, {{responsibilityId("a"), 0.5}, {responsibilityId("b"), 1.0}}),
        0.75, 1e-12);
    // A stalled contributor is visible: the average is not rounded up.
    EXPECT_NEAR(aggregatedProgress(goal, {{responsibilityId("a"), 0.0}, {responsibilityId("b"), 1.0}}),
        0.5, 1e-12);
    // Contributions outside the goal's list are ignored.
    EXPECT_NEAR(aggregatedProgress(goal, {{responsibilityId("c"), 1.0}}), 0.0, 1e-12);
    // An unlisted goal averages everything it is given.
    Goal free = makeGoal(1.0, 0.0);
    EXPECT_NEAR(aggregatedProgress(free, {{responsibilityId("a"), 0.5}, {responsibilityId("b"), 1.0}}),
        0.75, 1e-12);
}
