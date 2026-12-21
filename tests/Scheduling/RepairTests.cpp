#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Repair.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::testing;
using scheduling::ChangeKind;

namespace {

scheduling::SchedulingInput repairInput()
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17));
    input.activities = {
        scheduling::Activity{"A", "resp-A", "A", core::Duration::fromMinutes(120), core::Duration::fromMinutes(30),
                             core::Duration::zero(), false, std::nullopt, std::nullopt, {}, {"p"},
                             core::Duration::zero(), core::Duration::zero(), core::Duration::zero(), {}},
        scheduling::Activity{"B", "resp-B", "B", core::Duration::fromMinutes(120), core::Duration::fromMinutes(30),
                             core::Duration::zero(), false, std::nullopt, std::nullopt, {}, {"p"},
                             core::Duration::zero(), core::Duration::zero(), core::Duration::zero(), {}}};
    return input;
}

core::Duration effortOf(const scheduling::Plan& plan, const std::string& activityId)
{
    core::Duration total;
    for (const auto& session : plan.sessions) {
        if (session.activityId == activityId) {
            total += session.effort;
        }
    }
    return total;
}

bool hasSession(const scheduling::Plan& plan, const std::string& activityId,
                core::Instant begin, core::Instant end)
{
    return std::any_of(plan.sessions.begin(), plan.sessions.end(), [&](const scheduling::PlanSession& session) {
        return session.activityId == activityId && session.interval.begin() == begin
            && session.interval.end() == end;
    });
}

bool anyOverlap(const scheduling::Plan& plan, core::Interval interval)
{
    return std::any_of(plan.sessions.begin(), plan.sessions.end(), [&](const scheduling::PlanSession& session) {
        return session.interval.overlaps(interval);
    });
}

scheduling::ScheduleChange change(ChangeKind kind, std::string entityId, core::Duration delta = {})
{
    scheduling::ScheduleChange result;
    result.kind = kind;
    result.entityId = std::move(entityId);
    result.delta = delta;
    return result;
}

} // namespace

TEST(repairRespectsFreezeHorizonAndLocks)
{
    auto input = repairInput();
    input.lockedEntries.push_back({"lock", "", span(utc(2026, 3, 2, 15), utc(2026, 3, 2, 16)), {"p"}, {}, true});
    auto incumbent = scheduling::buildSchedule(input);
    EXPECT_TRUE(incumbent.hasValue());

    scheduling::RepairRequest request;
    request.input = input;
    request.incumbent = incumbent.value();
    request.freeze.freezeUntil = utc(2026, 3, 2, 12);
    request.changes = {change(ChangeKind::Overrun, "B", core::Duration::fromMinutes(60))};

    auto result = scheduling::repairPlan(request);
    EXPECT_TRUE(result.hasValue());
    EXPECT_TRUE(result.value().proposed);
    EXPECT_TRUE(hasSession(result.value().plan, "B", utc(2026, 3, 2, 11), utc(2026, 3, 2, 13)));
    EXPECT_EQ(effortOf(result.value().plan, "B"), core::Duration::fromMinutes(180));
    EXPECT_FALSE(anyOverlap(result.value().plan, span(utc(2026, 3, 2, 15), utc(2026, 3, 2, 16))));
    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
}

TEST(repairReplansAroundNewCommitment)
{
    auto input = repairInput();
    auto incumbent = scheduling::buildSchedule(input);
    EXPECT_TRUE(incumbent.hasValue());

    scheduling::RepairRequest request;
    request.input = input;
    request.incumbent = incumbent.value();
    request.freeze.freezeUntil = utc(2026, 3, 2, 10);
    auto commitment = change(ChangeKind::NewCommitment, "e-new");
    commitment.newInterval = span(utc(2026, 3, 2, 11, 30), utc(2026, 3, 2, 12, 30));
    commitment.participantIds = {"p"};
    commitment.note = "meeting";
    request.changes = {commitment};

    auto result = scheduling::repairPlan(request);
    EXPECT_TRUE(result.hasValue());
    EXPECT_TRUE(result.value().proposed);
    EXPECT_TRUE(hasSession(result.value().plan, "A", utc(2026, 3, 2, 9), utc(2026, 3, 2, 11)));
    EXPECT_FALSE(anyOverlap(result.value().plan, span(utc(2026, 3, 2, 11, 30), utc(2026, 3, 2, 12, 30))));
    EXPECT_TRUE(result.value().disruption.movedEntries >= 1);
    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
}

TEST(repairExpandsAffectedHorizonOnlyWhenLocalRepairFails)
{
    auto input = repairInput();
    auto incumbent = scheduling::buildSchedule(input);
    EXPECT_TRUE(incumbent.hasValue());

    scheduling::RepairRequest request;
    request.input = input;
    request.incumbent = incumbent.value();
    request.freeze.freezeUntil = utc(2026, 3, 2, 13); // freezes A and B
    auto commitment = change(ChangeKind::NewCommitment, "e-new");
    commitment.newInterval = span(utc(2026, 3, 2, 11, 30), utc(2026, 3, 2, 12, 30));
    commitment.participantIds = {"p"};
    request.changes = {commitment};

    auto result = scheduling::repairPlan(request);
    EXPECT_TRUE(result.hasValue());
    EXPECT_TRUE(result.value().proposed);
    EXPECT_FALSE(hasSession(result.value().plan, "B", utc(2026, 3, 2, 11), utc(2026, 3, 2, 13)));
    EXPECT_FALSE(anyOverlap(result.value().plan, span(utc(2026, 3, 2, 11, 30), utc(2026, 3, 2, 12, 30))));
    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
}

TEST(repairDoesNotProposeImmaterialChange)
{
    auto input = repairInput();
    auto incumbent = scheduling::buildSchedule(input);
    EXPECT_TRUE(incumbent.hasValue());

    scheduling::RepairRequest request;
    request.input = input;
    request.incumbent = incumbent.value();
    request.changes = {change(ChangeKind::MovedDeadline, "A")};
    request.changes[0].newDeadline = utc(2026, 3, 3);

    auto result = scheduling::repairPlan(request);
    EXPECT_TRUE(result.hasValue());
    EXPECT_FALSE(result.value().proposed);
    EXPECT_EQ(result.value().plan.sessions.size(), incumbent.value().sessions.size());
}

TEST(repairHandlesCancellation)
{
    auto input = repairInput();
    auto incumbent = scheduling::buildSchedule(input);
    EXPECT_TRUE(incumbent.hasValue());

    scheduling::RepairRequest request;
    request.input = input;
    request.incumbent = incumbent.value();
    request.changes = {change(ChangeKind::Cancellation, "B")};

    auto result = scheduling::repairPlan(request);
    EXPECT_TRUE(result.hasValue());
    EXPECT_TRUE(result.value().proposed);
    EXPECT_EQ(effortOf(result.value().plan, "B"), core::Duration::zero());
    EXPECT_TRUE(result.value().disruption.movedEntries >= 1);
    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
}

TEST(repairHandlesEarlyCompletion)
{
    auto input = repairInput();
    auto incumbent = scheduling::buildSchedule(input);
    EXPECT_TRUE(incumbent.hasValue());

    scheduling::RepairRequest request;
    request.input = input;
    request.incumbent = incumbent.value();
    request.changes = {change(ChangeKind::EarlyCompletion, "B", core::Duration::fromMinutes(60))};

    auto result = scheduling::repairPlan(request);
    EXPECT_TRUE(result.hasValue());
    EXPECT_TRUE(result.value().proposed);
    EXPECT_EQ(effortOf(result.value().plan, "B"), core::Duration::fromMinutes(60));
    EXPECT_FALSE(scheduling::validatePlan(result.value().input, result.value().plan).hasErrors());
}

TEST(repairReportsRepeatedlyMovedResponsibilities)
{
    auto input = repairInput();
    auto incumbent = scheduling::buildSchedule(input);
    EXPECT_TRUE(incumbent.hasValue());

    scheduling::RepairRequest request;
    request.input = input;
    request.incumbent = incumbent.value();
    request.freeze.freezeUntil = utc(2026, 3, 2, 10);
    auto commitment = change(ChangeKind::NewCommitment, "e-new");
    commitment.newInterval = span(utc(2026, 3, 2, 11, 30), utc(2026, 3, 2, 12, 30));
    commitment.participantIds = {"p"};
    request.changes = {commitment};
    request.previousMoveCounts = {{"B", 1}};

    auto result = scheduling::repairPlan(request);
    EXPECT_TRUE(result.hasValue());
    const auto& repeated = result.value().disruption.repeatedlyMovedResponsibilities;
    EXPECT_TRUE(std::find(repeated.begin(), repeated.end(), "B") != repeated.end());
}
