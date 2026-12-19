#include "Academics/Objectives.h"

#include "TestHarness.h"

#include <vector>

using namespace equilorien::academics;

TEST(objectiveWeightedImprovement)
{
    EXPECT_NEAR(weightedImprovement({70, 80}, {80, 80}, {2, 1}), 20.0, 1e-12);
    ObjectiveSpec spec;
    spec.kind = ObjectiveKind::MaximizeWeightedImprovement;
    spec.weights = {2, 1};
    EXPECT_NEAR(evaluateObjective(spec, {70, 80}, {80, 80}), 20.0, 1e-12);
}

TEST(objectiveThresholdShortfall)
{
    const std::vector<double> shortfall = thresholdShortfall({70, 85, 95}, {75, 90, 90});
    EXPECT_EQ(shortfall.size(), std::size_t{3});
    EXPECT_NEAR(shortfall[0], 5.0, 1e-12);
    EXPECT_NEAR(shortfall[1], 5.0, 1e-12);
    EXPECT_NEAR(shortfall[2], 0.0, 1e-12);
    EXPECT_NEAR(totalShortfall({70, 85, 95}, {75, 90, 90}), 10.0, 1e-12);

    ObjectiveSpec spec;
    spec.kind = ObjectiveKind::ProtectThresholds;
    spec.targets = {75, 90};
    EXPECT_NEAR(evaluateObjective(spec, {}, {70, 85}), -10.0, 1e-12);
    EXPECT_NEAR(evaluateObjective(spec, {}, {80, 95}), 0.0, 1e-12);
}

TEST(objectiveLexicographic)
{
    const std::vector<std::size_t> priority{1, 0};
    EXPECT_TRUE(lexicographicallyBetter({80, 90}, {90, 80}, priority));
    EXPECT_FALSE(lexicographicallyBetter({90, 80}, {80, 90}, priority));
    // Equal on the first key, better on the second.
    EXPECT_TRUE(lexicographicallyBetter({80, 90}, {80, 85}, priority));
    const std::vector<double> key = lexicographicKey({10, 20, 30}, {2, 0});
    EXPECT_EQ(key.size(), std::size_t{3});
    EXPECT_NEAR(key[0], 30.0, 1e-12);
    EXPECT_NEAR(key[1], 10.0, 1e-12);
    EXPECT_NEAR(key[2], 20.0, 1e-12);
}

TEST(objectiveBalanceAndMaximin)
{
    EXPECT_NEAR(balanceScore({80, 80}), 0.0, 1e-12);
    EXPECT_TRUE(balanceScore({80, 80}) > balanceScore({70, 90}));
    EXPECT_NEAR(maximin({70, 90}), 70.0, 1e-12);

    ObjectiveSpec balance;
    balance.kind = ObjectiveKind::Balance;
    EXPECT_TRUE(evaluateObjective(balance, {}, {80, 80}) > evaluateObjective(balance, {}, {70, 90}));

    ObjectiveSpec minimum;
    minimum.kind = ObjectiveKind::MaximizeMinimum;
    EXPECT_NEAR(evaluateObjective(minimum, {}, {70, 90}), 70.0, 1e-12);
}
