#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Scheduler.h"

#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

scheduling::SchedulingInput baseInput()
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17))};
    return input;
}

scheduling::Activity makeActivity(std::string id, core::Duration effort,
                                  std::vector<std::string> participants = {"p"})
{
    scheduling::Activity activity;
    activity.id = std::move(id);
    activity.remainingEffort = effort;
    activity.minSessionLength = core::Duration::fromMinutes(30);
    activity.participantIds = std::move(participants);
    return activity;
}

} // namespace

TEST(schedulerPlacesIntoEarliestWindow)
{
    auto input = baseInput();
    input.activities = {makeActivity("A", core::Duration::fromMinutes(120))};
    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 9));
    EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 2, 11));
    EXPECT_TRUE(plan.value().unallocated.empty());
}

TEST(schedulerRespectsFixedEventsAndProtectedTime)
{
    auto input = baseInput();
    input.fixedEvents.push_back({"e1", "standup", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, false});
    input.protectedWindows.push_back({"w1", span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)), "focus", true});
    input.activities = {makeActivity("A", core::Duration::fromMinutes(60))};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 11));
    EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 2, 12));
}

TEST(schedulerRespectsLockedEntries)
{
    auto input = baseInput();
    input.lockedEntries.push_back({"lock1", "", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, {}, true});
    input.activities = {makeActivity("A", core::Duration::fromMinutes(60))};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 10));
}

TEST(schedulerRespectsSetupBuffer)
{
    auto input = baseInput();
    input.fixedEvents.push_back({"e1", "standup", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, false});
    auto activity = makeActivity("A", core::Duration::fromMinutes(60));
    activity.setupBuffer = core::Duration::fromMinutes(30);
    input.activities = {activity};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 10, 30));
}

TEST(schedulerKeepsTravelBufferBetweenSessions)
{
    auto input = baseInput();
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12))};
    auto activity = makeActivity("A", core::Duration::fromMinutes(120));
    activity.maxSessionLength = core::Duration::fromMinutes(60);
    activity.transitionBuffer = core::Duration::fromMinutes(15);
    input.activities = {activity};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 2u);
    EXPECT_EQ(plan.value().sessions[1].interval.begin(), utc(2026, 3, 2, 10, 15));
}

TEST(schedulerSplitsRespectingMaxSessionLength)
{
    auto input = baseInput();
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 14))};
    auto activity = makeActivity("A", core::Duration::fromMinutes(240));
    activity.maxSessionLength = core::Duration::fromMinutes(90);
    input.activities = {activity};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 3u);
    core::Duration total;
    for (const auto& session : plan.value().sessions) {
        EXPECT_TRUE(session.effort <= core::Duration::fromMinutes(90));
        EXPECT_TRUE(session.effort >= core::Duration::fromMinutes(30));
        total += session.effort;
    }
    EXPECT_EQ(total, core::Duration::fromMinutes(240));
}

TEST(schedulerHonoursContiguousRequirement)
{
    auto input = baseInput();
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)),
                                 span(utc(2026, 3, 2, 11), utc(2026, 3, 2, 13))};
    auto activity = makeActivity("A", core::Duration::fromMinutes(120));
    activity.contiguousOnly = true;
    input.activities = {activity};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 11));

    auto impossible = input;
    impossible.activities[0].remainingEffort = core::Duration::fromMinutes(180);
    auto infeasible = scheduling::buildSchedule(impossible);
    EXPECT_TRUE(infeasible.hasValue());
    EXPECT_EQ(infeasible.value().status, core::SolverStatus::Infeasible);
    EXPECT_EQ(infeasible.value().unallocated.size(), 1u);
}

TEST(schedulerReportsDeadlineInfeasibilityHonestly)
{
    auto input = baseInput();
    auto activity = makeActivity("A", core::Duration::fromMinutes(120));
    activity.deadline = utc(2026, 3, 2, 8, 30);
    input.activities = {activity};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().status, core::SolverStatus::Infeasible);
    EXPECT_EQ(plan.value().sessions.size(), 0u);
    EXPECT_EQ(plan.value().unallocated.size(), 1u);
}

TEST(schedulerReportsSearchCutoffWithoutClaimingInfeasibility)
{
    auto input = baseInput();
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 11))};
    input.resources = {{"r", "room", 1, {}}};
    auto first = makeActivity("A", core::Duration::fromMinutes(120), {});
    auto second = makeActivity("B", core::Duration::fromMinutes(120), {});
    first.requiredResourceIds = {"r"};
    second.requiredResourceIds = {"r"};
    input.activities = {first, second};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().status, core::SolverStatus::NoFeasibleWithinLimit);
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().unallocated.size(), 1u);
}

TEST(schedulerHonoursResourceCapacity)
{
    auto input = baseInput();
    input.horizon = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12));
    input.availabilityWindows.clear();
    input.resources = {{"r", "room", 2, {}}};
    auto first = makeActivity("A", core::Duration::fromMinutes(120), {});
    auto second = makeActivity("B", core::Duration::fromMinutes(120), {});
    first.requiredResourceIds = {"r"};
    second.requiredResourceIds = {"r"};
    input.activities = {first, second};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_EQ(plan.value().sessions.size(), 2u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), plan.value().sessions[1].interval.begin());
}

TEST(schedulerOrdersDependenciesWithLag)
{
    auto input = baseInput();
    input.activities = {makeActivity("A", core::Duration::fromMinutes(120)),
                        makeActivity("B", core::Duration::fromMinutes(60))};
    input.dependencies = {{"A", "B", scheduling::DependencyKind::FinishToStart,
                           core::Duration::fromMinutes(30), true}};

    auto order = scheduling::topologicalOrder(input.activities, input.dependencies);
    EXPECT_TRUE(order.hasValue());
    EXPECT_EQ(order.value().size(), 2u);
    EXPECT_EQ(order.value()[0], std::string("A"));

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 2u);
    core::Instant aEnd = utc(2026, 3, 2, 9);
    core::Instant bBegin = utc(2026, 3, 2, 9);
    for (const auto& session : plan.value().sessions) {
        if (session.activityId == "A") {
            aEnd = session.interval.end();
        } else if (session.activityId == "B") {
            bBegin = session.interval.begin();
        }
    }
    EXPECT_TRUE(bBegin >= aEnd + std::chrono::minutes(30));
}

TEST(schedulerReportsDependencyCycle)
{
    auto input = baseInput();
    input.activities = {makeActivity("A", core::Duration::fromMinutes(60)),
                        makeActivity("B", core::Duration::fromMinutes(60))};
    input.dependencies = {{"A", "B", scheduling::DependencyKind::FinishToStart, core::Duration::zero(), true},
                          {"B", "A", scheduling::DependencyKind::FinishToStart, core::Duration::zero(), true}};

    auto order = scheduling::topologicalOrder(input.activities, input.dependencies);
    EXPECT_FALSE(order.hasValue());
    EXPECT_EQ(order.error().code, core::ErrorCode::Conflict);

    auto plan = scheduling::buildSchedule(input);
    EXPECT_FALSE(plan.hasValue());
    EXPECT_EQ(plan.error().code, core::ErrorCode::Conflict);
}

TEST(schedulerHandlesCrossMidnightWindows)
{
    auto input = baseInput();
    input.horizon = span(utc(2026, 3, 2, 21), utc(2026, 3, 3, 6));
    input.availabilityWindows = {span(utc(2026, 3, 2, 22), utc(2026, 3, 3, 2))};
    input.activities = {makeActivity("A", core::Duration::fromMinutes(180))};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 22));
    EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 3, 1));
}

TEST(schedulerSoftVsHardProtectedWindow)
{
    auto input = baseInput();
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12))};
    input.protectedWindows.push_back({"w1", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), "focus", false});
    input.constraints.push_back({"c1", scheduling::ConstraintKind::ProtectedTime, {"w1"}, "user",
                                 scheduling::ConstraintStrength::Soft, {}, 2.0,
                                 scheduling::UnsatisfiedBehavior::Penalize});
    input.activities = {makeActivity("A", core::Duration::fromMinutes(120))};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 9));
    EXPECT_EQ(plan.value().sessions[0].interval.end(), utc(2026, 3, 2, 11));
    EXPECT_NEAR(plan.value().softCost, 120.0, 1e-9);

    input.protectedWindows[0].hard = true;
    auto shifted = scheduling::buildSchedule(input);
    EXPECT_TRUE(shifted.hasValue());
    EXPECT_EQ(shifted.value().sessions.size(), 1u);
    EXPECT_EQ(shifted.value().sessions[0].interval.begin(), utc(2026, 3, 2, 10));
    EXPECT_EQ(shifted.value().sessions[0].interval.end(), utc(2026, 3, 2, 12));
    EXPECT_EQ(shifted.value().softCost, 0.0);
    EXPECT_EQ(shifted.value().status, core::SolverStatus::FeasibleHeuristic);
}

TEST(schedulerRejectsUnenforceableHardConstraint)
{
    auto input = baseInput();
    input.activities = {makeActivity("A", core::Duration::fromMinutes(60))};
    input.constraints.push_back({"c1", scheduling::ConstraintKind::Custom, {"A"}, "user",
                                 scheduling::ConstraintStrength::Hard, {}, 0.0,
                                 scheduling::UnsatisfiedBehavior::Reject});
    auto plan = scheduling::buildSchedule(input);
    EXPECT_FALSE(plan.hasValue());
    EXPECT_EQ(plan.error().code, core::ErrorCode::Unsupported);
}

TEST(schedulerRespectsEarliestStart)
{
    auto input = baseInput();
    auto activity = makeActivity("A", core::Duration::fromMinutes(60));
    activity.earliestStart = utc(2026, 3, 2, 10);
    input.activities = {activity};

    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().sessions.size(), 1u);
    EXPECT_EQ(plan.value().sessions[0].interval.begin(), utc(2026, 3, 2, 10));
}
