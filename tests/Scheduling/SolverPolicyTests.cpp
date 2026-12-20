#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/Scheduler.h"
#include "Scheduling/SolverBudget.h"

#include <atomic>
#include <memory>
#include <string>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

scheduling::SchedulingInput baseInput()
{
    scheduling::SchedulingInput input;
    input.horizon = span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18));
    input.availabilityWindows = {span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 17))};
    scheduling::Activity activity;
    activity.id = "A";
    activity.remainingEffort = core::Duration::fromMinutes(60);
    activity.minSessionLength = core::Duration::fromMinutes(30);
    activity.participantIds = {"p"};
    input.activities = {activity};
    return input;
}

} // namespace

TEST(solver_modes_order_their_limits)
{
    const auto immediate = scheduling::SolverBudget::forMode(scheduling::SolverMode::Immediate);
    const auto interactive = scheduling::SolverBudget::forMode(scheduling::SolverMode::Interactive);
    const auto extended = scheduling::SolverBudget::forMode(scheduling::SolverMode::Extended);
    const auto thorough = scheduling::SolverBudget::forMode(scheduling::SolverMode::Thorough);
    const auto reference = scheduling::SolverBudget::forMode(scheduling::SolverMode::Reference);
    EXPECT_TRUE(immediate.iterationLimit() < interactive.iterationLimit());
    EXPECT_TRUE(interactive.iterationLimit() < extended.iterationLimit());
    EXPECT_TRUE(extended.iterationLimit() < thorough.iterationLimit());
    EXPECT_TRUE(thorough.iterationLimit() < reference.iterationLimit());
    EXPECT_TRUE(immediate.nodeLimit() < reference.nodeLimit());
}

TEST(solver_budget_cancellation_returns_cancelled)
{
    auto flag = std::make_shared<std::atomic_bool>(true);
    scheduling::SolverBudget budget;
    budget.cancellation = scheduling::CancellationToken::fromFlag(flag);
    const auto plan = scheduling::buildSchedule(baseInput(), budget);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_EQ(plan.value().status, core::SolverStatus::Cancelled);

    flag->store(false);
    const auto resumed = scheduling::buildSchedule(baseInput(), budget);
    EXPECT_TRUE(resumed.hasValue());
    EXPECT_TRUE(resumed.value().status != core::SolverStatus::Cancelled);
}

TEST(solver_rejects_a_result_from_an_outdated_revision)
{
    auto input = baseInput();
    input.sourceRevision = 3;
    const auto stale = scheduling::buildSchedule(input, scheduling::SolverBudget{}, 4);
    EXPECT_TRUE(stale.hasValue());
    EXPECT_EQ(stale.value().status, core::SolverStatus::Stale);
    EXPECT_EQ(stale.value().sourceRevision, 3u);

    const auto current = scheduling::buildSchedule(input, scheduling::SolverBudget{}, 3);
    EXPECT_TRUE(current.hasValue());
    EXPECT_TRUE(current.value().status != core::SolverStatus::Stale);
    EXPECT_TRUE(scheduling::isStale(3, 4));
    EXPECT_FALSE(scheduling::isStale(3, 3));
}

TEST(solver_reports_progress_and_respects_a_deadline)
{
    scheduling::SolverBudget budget;
    int calls = 0;
    double lastCost = 0.0;
    budget.progress = [&](const scheduling::SolverProgress& progress) {
        ++calls;
        lastCost = progress.bestCost;
    };
    const auto plan = scheduling::buildSchedule(baseInput(), budget);
    EXPECT_TRUE(plan.hasValue());
    EXPECT_TRUE(calls > 0);
    (void)lastCost;

    budget.deadline = utc(2020, 1, 1); // already in the past
    const auto expired = scheduling::buildSchedule(baseInput(), budget);
    EXPECT_TRUE(expired.hasValue());
    EXPECT_EQ(expired.value().status, core::SolverStatus::NoFeasibleWithinLimit);
    EXPECT_TRUE(expired.value().sessions.empty());
}

TEST(best_candidate_is_retained)
{
    scheduling::BestCandidate<int> best;
    EXPECT_FALSE(best.hasValue());
    best.consider(10, 5.0);
    best.consider(20, 3.0);
    best.consider(30, 7.0);
    EXPECT_TRUE(best.hasValue());
    EXPECT_EQ(best.value(), 20);
    EXPECT_NEAR(best.cost(), 3.0, 1e-9);
    EXPECT_EQ(best.updates(), 2);
}

TEST(plan_carries_the_canonical_representation)
{
    auto input = baseInput();
    input.sourceRevision = 7;
    input.context.planId = "plan-1";
    input.context.scenarioId = "scenario-9";
    input.context.timeZoneId = "Europe/Berlin";

    const auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    const auto& value = plan.value();
    EXPECT_EQ(value.sourceRevision, 7u);
    EXPECT_EQ(value.context.planId, std::string("plan-1"));
    EXPECT_EQ(value.context.scenarioId, std::string("scenario-9"));
    EXPECT_EQ(value.objective.name, std::string("soft-cost"));
    EXPECT_FALSE(value.modelVersion.empty());
    EXPECT_FALSE(value.assumptions.empty());
    EXPECT_NEAR(value.softCost, scheduling::evaluatePlanCost(input, value), 1e-9);
}

TEST(plan_lists_unsatisfied_soft_constraints)
{
    auto input = baseInput();
    input.protectedWindows.push_back({"w1", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), "focus", false});
    scheduling::Constraint constraint;
    constraint.id = "soft1";
    constraint.kind = scheduling::ConstraintKind::ProtectedTime;
    constraint.affectedEntityIds = {"w1"};
    constraint.strength = scheduling::ConstraintStrength::Soft;
    constraint.penalty = 2.0;
    input.constraints = {constraint};

    const auto plan = scheduling::buildSchedule(input);
    EXPECT_TRUE(plan.hasValue());
    const auto& value = plan.value();
    EXPECT_EQ(value.sessions.size(), 1u);
    EXPECT_EQ(value.unsatisfiedSoft.size(), 1u);
    EXPECT_NEAR(value.softCost, 120.0, 1e-9); // 60 minutes * penalty 2
    if (!value.unsatisfiedSoft.empty()) {
        EXPECT_EQ(value.unsatisfiedSoft.front().constraintId, std::string("soft1"));
    }
}
