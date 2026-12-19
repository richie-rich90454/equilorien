#include "Decisions/Consequences.h"
#include "Decisions/Slack.h"
#include "TestHarness.h"

#include <chrono>
#include <optional>

namespace {

using namespace equilorien::decisions;
using namespace equilorien::core;

Instant at(int minutes)
{
    return Instant(std::chrono::seconds(minutes * 60));
}

} // namespace

TEST(deadline_consequence_kinds_are_distinct)
{
    DeadlineConsequenceModel model;
    model.deadline = at(60);
    model.unit = "points";

    model.kind = ConsequenceKind::BinaryEligibilityLoss;
    const ConsequenceEvaluation late = evaluateDeadlineConsequence(model, at(90));
    EXPECT_EQ(late.availability, Availability::Known);
    EXPECT_TRUE(late.eligibilityLost);
    EXPECT_NEAR(late.magnitude, 1.0, 1e-12);
    const ConsequenceEvaluation onTime = evaluateDeadlineConsequence(model, at(30));
    EXPECT_FALSE(onTime.eligibilityLost);
    EXPECT_NEAR(onTime.magnitude, 0.0, 1e-12);

    model.kind = ConsequenceKind::FixedLatePenalty;
    model.fixedPenalty = 5.0;
    EXPECT_NEAR(evaluateDeadlineConsequence(model, at(90)).magnitude, 5.0, 1e-12);
    EXPECT_NEAR(evaluateDeadlineConsequence(model, at(60)).magnitude, 0.0, 1e-12);

    model.kind = ConsequenceKind::IncreasingLatePenalty;
    model.fixedPenalty = 0.0;
    model.perHourPenalty = 10.0;
    model.compoundingRate = 0.0;
    EXPECT_NEAR(evaluateDeadlineConsequence(model, at(90)).magnitude, 5.0, 1e-12); // 30 min = 0.5 h

    model.kind = ConsequenceKind::StepwisePenalty;
    model.fixedPenalty = 1.0;
    model.steps = {PenaltyStep{Duration::fromMinutes(30.0), 2.0}, PenaltyStep{Duration::fromMinutes(60.0), 8.0}};
    EXPECT_NEAR(evaluateDeadlineConsequence(model, at(90)).magnitude, 3.0, 1e-12);
    EXPECT_NEAR(evaluateDeadlineConsequence(model, at(130)).magnitude, 9.0, 1e-12);

    model.kind = ConsequenceKind::ReducedRecoveryOptions;
    model.recoveryOptionsLost = 2;
    const ConsequenceEvaluation reduced = evaluateDeadlineConsequence(model, at(90));
    EXPECT_NEAR(reduced.magnitude, 2.0, 1e-12);
    EXPECT_EQ(reduced.unit, std::string("recovery options"));

    model.kind = ConsequenceKind::DelayedDependents;
    model.dependentDelays = {Duration::fromMinutes(10.0), Duration::fromMinutes(5.0)};
    EXPECT_NEAR(evaluateDeadlineConsequence(model, at(90)).magnitude, 15.0, 1e-12);

    model.kind = ConsequenceKind::ParticipantInconvenience;
    model.inconvenience = Ordinal::High;
    EXPECT_NEAR(evaluateDeadlineConsequence(model, at(90)).magnitude, 4.0, 1e-12);
}

TEST(deadline_consequence_unknown_completion_is_not_zero)
{
    DeadlineConsequenceModel model;
    model.kind = ConsequenceKind::BinaryEligibilityLoss;
    model.deadline = at(60);

    const ConsequenceEvaluation unknown = evaluateDeadlineConsequence(model, std::nullopt);
    EXPECT_EQ(unknown.availability, Availability::Unknown);
    EXPECT_FALSE(unknown.eligibilityLost);
    EXPECT_FALSE(unknown.lateness.has_value());
}

TEST(slack_subtracts_blocked_time_and_minimum_sessions)
{
    SlackInput input;
    input.availableWindows = {Interval(at(0), at(120))};
    input.commitments = {Interval(at(30), at(60))};
    input.protectedTime = {Interval(at(60), at(75))};
    input.remainingEffort = Metric<Duration>::known(Duration::fromMinutes(60.0));
    input.minimumSessionLength = Duration::fromMinutes(30.0);

    const SlackResult result = computeSlack(input);
    EXPECT_EQ(result.availability, Availability::Known);
    EXPECT_NEAR(result.feasibleCapacity.minutes(), 75.0, 1e-9);
    EXPECT_NEAR(result.slack.minutes(), 15.0, 1e-9);
    EXPECT_TRUE(result.feasible);
    EXPECT_FALSE(result.hasNegativeSlack);
}

TEST(slack_reports_a_negative_balance_explicitly)
{
    SlackInput input;
    input.availableWindows = {Interval(at(0), at(120))};
    input.commitments = {Interval(at(30), at(60))};
    input.protectedTime = {Interval(at(60), at(75))};
    input.remainingEffort = Metric<Duration>::known(Duration::fromMinutes(90.0));
    input.minimumSessionLength = Duration::fromMinutes(30.0);

    const SlackResult result = computeSlack(input);
    EXPECT_NEAR(result.slack.minutes(), -15.0, 1e-9);
    EXPECT_TRUE(result.hasNegativeSlack);
    EXPECT_FALSE(result.feasible);
}

TEST(slack_respects_deadline_and_short_fragments)
{
    SlackInput input;
    input.availableWindows = {Interval(at(0), at(120))};
    input.commitments = {Interval(at(20), at(60))};
    input.protectedTime = {Interval(at(60), at(110))};
    input.remainingEffort = Metric<Duration>::known(Duration::fromMinutes(5.0));
    input.minimumSessionLength = Duration::fromMinutes(30.0);

    const SlackResult result = computeSlack(input);
    EXPECT_NEAR(result.feasibleCapacity.minutes(), 0.0, 1e-9);
    EXPECT_NEAR(result.slack.minutes(), -5.0, 1e-9);

    input.deadline = at(90);
    input.commitments.clear();
    input.protectedTime.clear();
    const SlackResult withDeadline = computeSlack(input);
    EXPECT_NEAR(withDeadline.feasibleCapacity.minutes(), 90.0, 1e-9);
    EXPECT_NEAR(withDeadline.slack.minutes(), 85.0, 1e-9);
}

TEST(slack_unknown_effort_differs_from_known_zero)
{
    SlackInput input;
    input.availableWindows = {Interval(at(0), at(60))};
    input.minimumSessionLength = Duration::zero();

    input.remainingEffort = Metric<Duration>::unknown();
    const SlackResult unknown = computeSlack(input);
    EXPECT_EQ(unknown.availability, Availability::Unknown);
    EXPECT_NEAR(unknown.slack.minutes(), 0.0, 1e-9);

    input.remainingEffort = Metric<Duration>::known(Duration::zero());
    const SlackResult zero = computeSlack(input);
    EXPECT_EQ(zero.availability, Availability::Known);
    EXPECT_NEAR(zero.slack.minutes(), 60.0, 1e-9);

    input.availableWindows.clear();
    const SlackResult knownZero = computeSlack(input);
    EXPECT_EQ(knownZero.availability, Availability::Known);
    EXPECT_NEAR(knownZero.slack.minutes(), 0.0, 1e-9);
    EXPECT_TRUE(knownZero.feasible);
}
