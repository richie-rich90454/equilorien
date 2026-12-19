#include "Academics/Recovery.h"

#include "TestHarness.h"

#include <chrono>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

RecoveryAttempt attempt(double score, int minute, bool approved = true)
{
    RecoveryAttempt result;
    result.score = score;
    result.maxScore = 100;
    result.recordedAt = core::Instant(std::chrono::seconds(minute * 60));
    result.approved = approved;
    return result;
}

RecoveryPolicy policy(RecoveryKind kind)
{
    RecoveryPolicy result;
    result.kind = kind;
    result.eligible = true;
    return result;
}

double effective(const core::Result<RecoveryOutcome>& outcome)
{
    return outcome.hasValue() ? outcome.value().effectivePercent.value_or(-1.0) : -1.0;
}

} // namespace

TEST(recoveryNoneAndExtension)
{
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::None), {attempt(80, 0), attempt(90, 10)})), 80.0,
                1e-9);
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::Extension), {attempt(80, 0), attempt(90, 10)})),
                80.0, 1e-9);
}

TEST(recoveryFullRetakeAndReplacement)
{
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::FullRetake), {attempt(80, 0), attempt(90, 10)})),
                90.0, 1e-9);
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::Replacement), {attempt(80, 0), attempt(90, 10)})),
                90.0, 1e-9);
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::MostRecent), {attempt(90, 0), attempt(70, 10)})),
                70.0, 1e-9);
}

TEST(recoveryPartial)
{
    RecoveryPolicy partial = policy(RecoveryKind::Partial);
    partial.partialWeight = 0.5;
    EXPECT_NEAR(effective(evaluateRecovery(partial, {attempt(80, 0), attempt(90, 10)})), 85.0, 1e-9);
    // A worse retake never lowers the recorded grade.
    EXPECT_NEAR(effective(evaluateRecovery(partial, {attempt(80, 0), attempt(60, 10)})), 80.0, 1e-9);
}

TEST(recoveryHighestRetainedAndUnlimited)
{
    const std::vector<RecoveryAttempt> attempts{attempt(80, 0), attempt(60, 10), attempt(90, 20)};
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::HighestRetained), attempts)), 90.0, 1e-9);
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::Unlimited), attempts)), 90.0, 1e-9);
}

TEST(recoveryAverage)
{
    const std::vector<RecoveryAttempt> attempts{attempt(80, 0), attempt(60, 10), attempt(90, 20)};
    const auto outcome = evaluateRecovery(policy(RecoveryKind::Average), attempts);
    EXPECT_NEAR(effective(outcome), 230.0 / 3.0, 1e-9);
    // Each attempt is counted exactly once.
    EXPECT_EQ(outcome.value().countedAttempts.size(), std::size_t{3});
}

TEST(recoveryIneligible) {
    RecoveryPolicy ineligible = policy(RecoveryKind::HighestRetained);
    ineligible.eligible = false;
    EXPECT_NEAR(effective(evaluateRecovery(ineligible, {attempt(80, 0), attempt(90, 10)})), 80.0, 1e-9);
}

TEST(recoveryCapped)
{
    RecoveryPolicy capped = policy(RecoveryKind::Capped);
    capped.capPercent = 85;
    const auto outcome = evaluateRecovery(capped, {attempt(95, 0), attempt(80, 10)});
    EXPECT_TRUE(outcome.hasValue());
    EXPECT_NEAR(outcome.value().effectivePercent.value_or(-1), 85.0, 1e-9);
    EXPECT_TRUE(outcome.value().capApplied);

    capped.capPercent.reset();
    EXPECT_FALSE(evaluateRecovery(capped, {attempt(95, 0)}).hasValue());
}

TEST(recoveryCorrection)
{
    RecoveryAttempt correction = attempt(70, 10);
    correction.correction = true;
    const auto outcome = evaluateRecovery(policy(RecoveryKind::Correction),
                                          {attempt(80, 0), correction, attempt(90, 20)});
    EXPECT_NEAR(effective(outcome), 70.0, 1e-9);
}

TEST(recoveryConditional)
{
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::Conditional), {attempt(80, 0), attempt(90, 10)})),
                90.0, 1e-9);
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::Conditional), {attempt(80, 0), attempt(70, 10)})),
                80.0, 1e-9);
}

TEST(recoveryTeacherApproval)
{
    RecoveryPolicy approval = policy(RecoveryKind::TeacherApproval);
    approval.requiresApproval = true;
    auto outcome = evaluateRecovery(approval, {attempt(80, 0), attempt(95, 10, false)});
    EXPECT_TRUE(outcome.hasValue());
    EXPECT_TRUE(outcome.value().awaitingApproval);
    EXPECT_NEAR(outcome.value().effectivePercent.value_or(-1), 80.0, 1e-9);

    outcome = evaluateRecovery(approval, {attempt(80, 0), attempt(95, 10, true)});
    EXPECT_FALSE(outcome.value().awaitingApproval);
    EXPECT_NEAR(outcome.value().effectivePercent.value_or(-1), 95.0, 1e-9);
}

TEST(recoveryLimitedAttempts)
{
    RecoveryPolicy limited = policy(RecoveryKind::LimitedAttempts);
    limited.maxAttempts = 2;
    const auto outcome = evaluateRecovery(limited, {attempt(80, 0), attempt(90, 10), attempt(100, 20)});
    EXPECT_NEAR(effective(outcome), 90.0, 1e-9);
    EXPECT_TRUE(outcome.value().attemptsRemaining == std::optional<int>(0));

    limited.maxAttempts = 4;
    const auto withRoom = evaluateRecovery(limited, {attempt(80, 0), attempt(90, 10)});
    EXPECT_TRUE(withRoom.value().attemptsRemaining == std::optional<int>(2));
}

TEST(recoveryAlternativeAndResubmission)
{
    RecoveryAttempt alternative = attempt(90, 10);
    alternative.alternativeAssignment = true;
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::AlternativeAssignment),
                                          {attempt(80, 0), alternative, attempt(70, 20)})),
                90.0, 1e-9);

    RecoveryAttempt resubmission = attempt(95, 20);
    resubmission.resubmission = true;
    EXPECT_NEAR(effective(evaluateRecovery(policy(RecoveryKind::Resubmission),
                                          {attempt(80, 0), attempt(70, 10), resubmission})),
                95.0, 1e-9);
}

TEST(recoveryWindowAndUnknown)
{
    RecoveryPolicy recent = policy(RecoveryKind::MostRecent);
    recent.windowStart = core::Instant(std::chrono::seconds(0));
    recent.windowEnd = core::Instant(std::chrono::seconds(100 * 60));
    // The retake at minute 200 is outside the window and is ignored.
    EXPECT_NEAR(effective(evaluateRecovery(recent, {attempt(80, 0), attempt(95, 200)})), 80.0, 1e-9);

    EXPECT_FALSE(evaluateRecovery(policy(RecoveryKind::Unknown), {attempt(80, 0)}).hasValue());
    const auto empty = evaluateRecovery(policy(RecoveryKind::None), {});
    EXPECT_TRUE(empty.hasValue());
    EXPECT_FALSE(empty.value().effectivePercent.has_value());
}
