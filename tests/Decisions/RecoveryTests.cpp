#include "Decisions/Recovery.h"
#include "TestHarness.h"

#include <optional>
#include <vector>

namespace {

using namespace equilorien::decisions;
using namespace equilorien::core;

OutcomeEstimate estimate(double value, Availability availability = Availability::Known)
{
    return OutcomeEstimate{value, std::nullopt, std::nullopt, "points", availability, "test"};
}

RecoveryComparison baseComparison()
{
    RecoveryComparison comparison;
    comparison.prepareNow = estimate(65.0);
    comparison.limitedPreparation = estimate(70.0);
    comparison.recovery.id = "retake";
    comparison.recovery.description = "retake the assessment";
    comparison.recovery.requiredEffort = Duration::fromMinutes(30.0);
    comparison.recovery.expectedScore = 90.0;
    comparison.recovery.availability = Availability::Known;
    comparison.policy = AttemptPolicy::BestOf;
    return comparison;
}

} // namespace

TEST(attempt_policy_never_adds_attempts)
{
    const std::vector<AttemptOutcome> attempts{
        AttemptOutcome{70.0, Availability::Known},
        AttemptOutcome{90.0, Availability::Known}};

    EXPECT_NEAR(*applyAttemptPolicy(AttemptPolicy::BestOf, attempts), 90.0, 1e-12);
    EXPECT_NEAR(*applyAttemptPolicy(AttemptPolicy::Average, attempts), 80.0, 1e-12);
    EXPECT_NEAR(*applyAttemptPolicy(AttemptPolicy::Replacement, attempts), 90.0, 1e-12);
    EXPECT_NEAR(*applyAttemptPolicy(AttemptPolicy::Cap, attempts, 85.0), 85.0, 1e-12);
    // A cap above the best attempt changes nothing.
    EXPECT_NEAR(*applyAttemptPolicy(AttemptPolicy::Cap, attempts, 95.0), 90.0, 1e-12);
}

TEST(recovery_does_not_double_count)
{
    const RecoveryAssessment result = evaluateRecovery(baseComparison());
    EXPECT_TRUE(result.feasible);
    EXPECT_TRUE(result.recoveredOutcome.has_value());
    EXPECT_TRUE(result.recoveryNetValue.has_value());
    EXPECT_TRUE(result.advantageOverPrepareNow.has_value());
    if (result.recoveredOutcome.has_value()) {
        // Never limited + recovery (160) and never importance-scaled.
        EXPECT_NEAR(*result.recoveredOutcome, 90.0, 1e-12);
        EXPECT_TRUE(*result.recoveredOutcome <= 90.0 + 1e-12);
    }
    if (result.advantageOverPrepareNow.has_value()) {
        EXPECT_NEAR(*result.advantageOverPrepareNow, 25.0, 1e-12);
    }
}

TEST(recovery_cap_bounds_the_outcome)
{
    RecoveryComparison comparison = baseComparison();
    comparison.policy = AttemptPolicy::Cap;
    comparison.scoreCap = 85.0;

    const RecoveryAssessment result = evaluateRecovery(comparison);
    EXPECT_TRUE(result.recoveredOutcome.has_value());
    if (result.recoveredOutcome.has_value()) {
        EXPECT_NEAR(*result.recoveredOutcome, 85.0, 1e-12);
    }
}

TEST(recovery_costs_are_subtracted_once)
{
    RecoveryComparison comparison = baseComparison();
    comparison.effortCostPerHour = 20.0; // 30 min -> 10
    comparison.opportunityCost = 5.0;
    comparison.uncertaintyPenalty = 2.0;

    const RecoveryAssessment result = evaluateRecovery(comparison);
    EXPECT_TRUE(result.recoveryNetValue.has_value());
    if (result.recoveryNetValue.has_value()) {
        EXPECT_NEAR(*result.recoveryNetValue, 73.0, 1e-12);
    }
    if (result.advantageOverPrepareNow.has_value()) {
        EXPECT_NEAR(*result.advantageOverPrepareNow, 8.0, 1e-12);
    }
}

TEST(recovery_without_known_outcome_stays_unknown)
{
    RecoveryComparison comparison = baseComparison();
    comparison.recovery.expectedScore = std::nullopt;
    comparison.recovery.availability = Availability::Unknown;

    const RecoveryAssessment result = evaluateRecovery(comparison);
    EXPECT_FALSE(result.recoveredOutcome.has_value());
    EXPECT_EQ(result.availability, Availability::Unknown);
}

TEST(recovery_respects_attempt_and_time_feasibility)
{
    RecoveryComparison comparison = baseComparison();
    comparison.recovery.remainingAttempts = 0;

    RecoveryAssessment result = evaluateRecovery(comparison);
    EXPECT_FALSE(result.feasible);

    comparison = baseComparison();
    comparison.recovery.earliest = std::chrono::sys_seconds{std::chrono::seconds(100)};
    comparison.recovery.latest = std::chrono::sys_seconds{std::chrono::seconds(50)};
    result = evaluateRecovery(comparison);
    EXPECT_FALSE(result.feasible);
}

TEST(recovery_approval_requirement_is_represented)
{
    RecoveryComparison comparison = baseComparison();
    comparison.recovery.requiresApproval = true;

    const RecoveryAssessment result = evaluateRecovery(comparison);
    EXPECT_TRUE(result.requiresApproval);
}
