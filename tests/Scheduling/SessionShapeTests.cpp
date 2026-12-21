#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <string>
#include <vector>

#include <cmath>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

scheduling::SchedulingInput baseInput(core::Instant begin, core::Instant end)
{
    scheduling::SchedulingInput input;
    input.horizon = span(begin, end);
    input.availabilityWindows = {span(begin, end)};
    return input;
}

scheduling::Activity makeActivity(std::string id, core::Duration effort)
{
    scheduling::Activity activity;
    activity.id = std::move(id);
    activity.remainingEffort = effort;
    activity.minSessionLength = core::Duration::fromMinutes(15);
    activity.participantIds = {"p"};
    return activity;
}

} // namespace

TEST(sessionShapePreferredLengthSplitsWork)
{
    auto input = baseInput(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    auto activity = makeActivity("A", core::Duration::fromMinutes(120));
    activity.maxSessionLength = core::Duration::fromMinutes(60);
    activity.shape.preferredLength = core::Duration::fromMinutes(45);
    input.activities = {activity};

    const auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_TRUE(plan.value().unallocated.empty());
    EXPECT_EQ(plan.value().sessions.size(), 3u);
    if (plan.value().sessions.size() == 3u) {
        EXPECT_EQ(plan.value().sessions[0].effort, core::Duration::fromMinutes(45));
        EXPECT_EQ(plan.value().sessions[1].effort, core::Duration::fromMinutes(45));
        EXPECT_EQ(plan.value().sessions[2].effort, core::Duration::fromMinutes(30));
    }
    for (const auto& session : plan.value().sessions) {
        EXPECT_TRUE(session.effort <= core::Duration::fromMinutes(60));
        EXPECT_TRUE(session.effort >= core::Duration::fromMinutes(15));
    }
}

TEST(sessionShapeMinimumGapSeparatesSessions)
{
    auto input = baseInput(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    auto activity = makeActivity("A", core::Duration::fromMinutes(60));
    activity.maxSessionLength = core::Duration::fromMinutes(30);
    activity.shape.minimumGap = core::Duration::fromMinutes(60);
    input.activities = {activity};

    const auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_TRUE(plan.value().unallocated.empty());
    EXPECT_EQ(plan.value().sessions.size(), 2u);
    if (plan.value().sessions.size() == 2u) {
        const auto& first = plan.value().sessions[0].interval;
        const auto& second = plan.value().sessions[1].interval;
        EXPECT_TRUE(second.begin() >= first.end() + core::Duration::fromMinutes(60).value());
    }
    EXPECT_TRUE(scheduling::validatePlan(input, plan.value()).count(scheduling::IssueSeverity::Error) == 0u);
}

TEST(sessionShapeDailyCapMovesToNextDay)
{
    auto input = baseInput(utc(2026, 3, 2, 0), utc(2026, 3, 4, 0));
    auto activity = makeActivity("A", core::Duration::fromMinutes(60));
    activity.maxSessionLength = core::Duration::fromMinutes(30);
    activity.shape.maximumSessionsPerDay = 1;
    input.activities = {activity};

    const auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_TRUE(plan.value().unallocated.empty());
    EXPECT_EQ(plan.value().sessions.size(), 2u);
    if (plan.value().sessions.size() == 2u) {
        const std::int64_t firstDay =
            core::floorDiv(plan.value().sessions[0].interval.begin().time_since_epoch().count(), 86400);
        const std::int64_t secondDay =
            core::floorDiv(plan.value().sessions[1].interval.begin().time_since_epoch().count(), 86400);
        EXPECT_TRUE(secondDay > firstDay);
    }
}

TEST(sessionShapeSwitchingPenaltyGrowsWithSessionCount)
{
    scheduling::SchedulingInput input;
    auto activity = makeActivity("A", core::Duration::fromMinutes(60));
    activity.shape.switchingPenaltyMinutes = 10.0;
    input.activities = {activity};

    scheduling::Plan one;
    one.sessions.push_back({"s1", "A", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {}, {}, core::Duration::fromMinutes(60)});
    scheduling::Plan two = one;
    two.sessions.push_back({"s2", "A", span(utc(2026, 3, 3, 9), utc(2026, 3, 3, 10)), {}, {}, core::Duration::fromMinutes(60)});

    const double oneCost = scheduling::evaluatePlanCost(input, one);
    const double twoCost = scheduling::evaluatePlanCost(input, two);
    EXPECT_NEAR(oneCost, 0.0, 1e-12);
    EXPECT_NEAR(twoCost, 10.0, 1e-12);
}

TEST(sessionShapeRetentionFavoursReviewNearDeadline)
{
    scheduling::SchedulingInput input;
    auto activity = makeActivity("A", core::Duration::fromMinutes(60));
    activity.deadline = utc(2026, 3, 4, 12);
    activity.shape.retentionHalfLifeHours = 24.0;
    activity.shape.retentionPenaltyMinutes = 100.0;
    input.activities = {activity};

    scheduling::Plan nearDeadline;
    nearDeadline.sessions.push_back(
        {"s1", "A", span(utc(2026, 3, 4, 9), utc(2026, 3, 4, 10)), {}, {}, core::Duration::fromMinutes(60)});
    scheduling::Plan farFromDeadline;
    farFromDeadline.sessions.push_back(
        {"s1", "A", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {}, {}, core::Duration::fromMinutes(60)});

    const double nearCost = scheduling::evaluatePlanCost(input, nearDeadline);
    const double farCost = scheduling::evaluatePlanCost(input, farFromDeadline);
    EXPECT_TRUE(nearCost < farCost);
    EXPECT_NEAR(nearCost, 100.0 * (1.0 - std::pow(0.5, 2.0 / 24.0)), 1e-9);
}

TEST(sessionShapeValidatorReportsGapViolation)
{
    auto input = baseInput(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    auto activity = makeActivity("A", core::Duration::fromMinutes(60));
    activity.shape.minimumGap = core::Duration::fromMinutes(60);
    input.activities = {activity};

    scheduling::Plan plan;
    plan.sessions.push_back({"s1", "A", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 9, 30)), {}, {}, core::Duration::fromMinutes(30)});
    plan.sessions.push_back({"s2", "A", span(utc(2026, 3, 2, 9, 45), utc(2026, 3, 2, 10, 15)), {}, {}, core::Duration::fromMinutes(30)});

    const auto report = scheduling::validatePlan(input, plan);
    bool found = false;
    for (const auto& issue : report.issues) {
        if (issue.code == "session-spacing") {
            found = true;
        }
    }
    EXPECT_TRUE(found);
}
