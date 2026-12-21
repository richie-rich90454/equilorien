#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

scheduling::SchedulingInput baseInput()
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    input.activities = {scheduling::Activity{"A", "resp-A", "Activity A", core::Duration::fromMinutes(120),
                                             core::Duration::fromMinutes(30), core::Duration::zero(), false,
                                             std::nullopt, std::nullopt, {"r"}, {"p"},
                                             core::Duration::zero(), core::Duration::zero(), core::Duration::zero(), {}}};
    input.resources = {{"r", "room", 1, {}}};
    return input;
}

scheduling::PlanSession makeSession(std::string id,
                                    std::string activityId,
                                    core::Instant begin,
                                    core::Instant end,
                                    std::vector<std::string> participants = {"p"},
                                    std::vector<std::string> resources = {})
{
    scheduling::PlanSession session;
    session.id = std::move(id);
    session.activityId = std::move(activityId);
    session.interval = span(begin, end);
    session.participantIds = std::move(participants);
    session.resourceIds = std::move(resources);
    session.effort = session.interval.duration();
    return session;
}

bool hasCode(const scheduling::ValidationReport& report, const std::string& code)
{
    for (const auto& issue : report.issues) {
        if (issue.code == code) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST(validatorAcceptsConstructedPlan)
{
    const auto input = baseInput();
    auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    const auto report = scheduling::validatePlan(input, plan.value());
    EXPECT_FALSE(report.hasErrors());
}

TEST(validatorCatchesOverlap)
{
    auto input = baseInput();
    input.resources.clear();
    input.activities[0].requiredResourceIds.clear();
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)),
                     makeSession("A#1", "A", utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10, 30))};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "overlap"));
}

TEST(validatorCatchesDeadlineViolation)
{
    auto input = baseInput();
    input.activities[0].deadline = utc(2026, 3, 2, 10);
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9), utc(2026, 3, 2, 11), {"p"}, {"r"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "deadline"));
}

TEST(validatorCatchesResourceOverCapacity)
{
    auto input = baseInput();
    input.activities.push_back(scheduling::Activity{"B", "resp-B", "Activity B", core::Duration::fromMinutes(60),
                                                    core::Duration::fromMinutes(30), core::Duration::zero(), false,
                                                    std::nullopt, std::nullopt, {"r"}, {"p2"},
                                                    core::Duration::zero(), core::Duration::zero(), core::Duration::zero(), {}});
    input.activities[0].remainingEffort = core::Duration::fromMinutes(60);
    input.activities[0].participantIds = {"p1"};

    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9), utc(2026, 3, 2, 10), {"p1"}, {"r"}),
                     makeSession("B#0", "B", utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10, 30), {"p2"}, {"r"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "resource-capacity"));
}

TEST(validatorCatchesLockedCommitmentViolation)
{
    auto input = baseInput();
    input.activities[0].remainingEffort = core::Duration::fromMinutes(60);
    input.lockedEntries.push_back({"lock1", "", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, {}, true});
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10, 30), {"p"}, {"r"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "locked-commitment"));
}

TEST(validatorCatchesEffortMismatch)
{
    auto input = baseInput();
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9), utc(2026, 3, 2, 10), {"p"}, {"r"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "effort-consistency"));
}

TEST(validatorCatchesProtectedTimeViolation)
{
    auto input = baseInput();
    input.activities[0].remainingEffort = core::Duration::fromMinutes(60);
    input.protectedWindows.push_back({"w1", span(utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10)), "focus", true});
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9), utc(2026, 3, 2, 10), {"p"}, {"r"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "protected-time"));

    input.protectedWindows[0].hard = false;
    const auto soft = scheduling::validatePlan(input, plan);
    EXPECT_FALSE(soft.hasErrors());
    EXPECT_TRUE(hasCode(soft, "protected-time"));
}

TEST(validatorCatchesTravelBufferViolation)
{
    auto input = baseInput();
    input.activities[0].transitionBuffer = core::Duration::fromMinutes(15);
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9), utc(2026, 3, 2, 10), {"p"}, {"r"}),
                     makeSession("A#1", "A", utc(2026, 3, 2, 10, 5), utc(2026, 3, 2, 11, 5), {"p"}, {"r"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "travel-buffer"));
}

TEST(validatorCatchesDependencyViolation)
{
    auto input = baseInput();
    input.activities = {
        scheduling::Activity{"A", "resp-A", "A", core::Duration::fromMinutes(60), core::Duration::fromMinutes(30),
                             core::Duration::zero(), false, std::nullopt, std::nullopt, {}, {"p"},
                             core::Duration::zero(), core::Duration::zero(), core::Duration::zero(), {}},
        scheduling::Activity{"B", "resp-B", "B", core::Duration::fromMinutes(60), core::Duration::fromMinutes(30),
                             core::Duration::zero(), false, std::nullopt, std::nullopt, {}, {"p"},
                             core::Duration::zero(), core::Duration::zero(), core::Duration::zero(), {}}};
    input.dependencies = {{"A", "B", scheduling::DependencyKind::FinishToStart, core::Duration::zero(), true}};
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 10), utc(2026, 3, 2, 11), {"p"}),
                     makeSession("B#0", "B", utc(2026, 3, 2, 9), utc(2026, 3, 2, 10), {"p"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "dependency"));
}

TEST(validatorCatchesParticipantOverlapWithFixedEvent)
{
    auto input = baseInput();
    input.activities[0].remainingEffort = core::Duration::fromMinutes(60);
    input.fixedEvents.push_back({"e1", "standup", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, false});
    scheduling::Plan plan;
    plan.sessions = {makeSession("A#0", "A", utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10, 30), {"p"}, {"r"})};
    const auto report = scheduling::validatePlan(input, plan);
    EXPECT_TRUE(report.hasErrors());
    EXPECT_TRUE(hasCode(report, "participant-overlap"));
}
