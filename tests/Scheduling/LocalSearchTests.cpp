#include "TestHarness.h"
#include "TestHelpers.h"

#include "Scheduling/LocalSearch.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <atomic>
#include <memory>

using namespace equilorien;
using namespace equilorien::testing;

namespace {

scheduling::SchedulingInput window(core::Instant begin, core::Instant end)
{
    scheduling::SchedulingInput input;
    input.horizon = span(begin, end);
    input.availabilityWindows = {span(begin, end)};
    scheduling::Activity activity;
    activity.id = "A";
    activity.remainingEffort = core::Duration::fromMinutes(60);
    activity.minSessionLength = core::Duration::fromMinutes(30);
    activity.participantIds = {"p"};
    input.activities = {activity};
    return input;
}

void addSoftProtected(scheduling::SchedulingInput& input, std::string windowId, core::Interval interval,
                      double penalty)
{
    input.protectedWindows.push_back({windowId, interval, "focus", false});
    scheduling::Constraint constraint;
    constraint.id = "soft-" + windowId;
    constraint.kind = scheduling::ConstraintKind::ProtectedTime;
    constraint.affectedEntityIds = {windowId};
    constraint.strength = scheduling::ConstraintStrength::Soft;
    constraint.penalty = penalty;
    input.constraints.push_back(std::move(constraint));
}

} // namespace

TEST(local_search_improves_the_greedy_schedule)
{
    auto input = window(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12));
    addSoftProtected(input, "w1", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), 1.0);

    const auto built = scheduling::buildSchedule(input);
    EXPECT_TRUE(built.hasValue());
    EXPECT_NEAR(built.value().softCost, 60.0, 1e-9);

    scheduling::LocalSearchOptions options;
    options.granularity = std::chrono::minutes{15};
    const scheduling::LocalSearchResult result = scheduling::improveSchedule(input, built.value(), options);

    EXPECT_TRUE(result.finalCost < result.initialCost);
    EXPECT_NEAR(result.finalCost, 0.0, 1e-9);
    EXPECT_EQ(result.status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_FALSE(result.provenOptimal);
    EXPECT_EQ(result.seed, options.seed);
    EXPECT_TRUE(result.acceptedMoves > 0);
    EXPECT_FALSE(scheduling::validatePlan(input, result.plan).hasErrors());
}

TEST(local_search_never_moves_a_locked_entry)
{
    auto input = window(utc(2026, 3, 2, 9), utc(2026, 3, 2, 13));
    input.lockedEntries.push_back({"lock1", "", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 10)), {"p"}, {}, true});
    addSoftProtected(input, "w1", span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)), 1.0);

    const auto built = scheduling::buildSchedule(input);
    EXPECT_TRUE(built.hasValue());
    const auto result = scheduling::improveSchedule(input, built.value());

    EXPECT_FALSE(scheduling::validatePlan(input, result.plan).hasErrors());
    for (const auto& session : result.plan.sessions) {
        EXPECT_FALSE(session.interval.overlaps(input.lockedEntries.front().interval));
    }
    // The locked entry is input, not plan state, so it is still exactly there.
    EXPECT_EQ(input.lockedEntries.front().interval.begin(), utc(2026, 3, 2, 9));
}

TEST(local_search_returns_cancelled)
{
    auto input = window(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12));
    const auto built = scheduling::buildSchedule(input);
    EXPECT_TRUE(built.hasValue());

    auto flag = std::make_shared<std::atomic_bool>(true);
    scheduling::LocalSearchOptions options;
    options.budget.cancellation = scheduling::CancellationToken::fromFlag(flag);
    const auto result = scheduling::improveSchedule(input, built.value(), options);
    EXPECT_EQ(result.status, core::SolverStatus::Cancelled);
    EXPECT_EQ(result.terminationReason, std::string("cancelled"));
}

TEST(local_search_inserts_unallocated_work)
{
    auto input = window(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12));
    scheduling::Plan initial;
    initial.status = core::SolverStatus::NoFeasibleWithinLimit;
    initial.unallocated.push_back({"A", core::Duration::fromMinutes(60), "not placed"});

    const auto result = scheduling::improveSchedule(input, initial);
    EXPECT_EQ(result.plan.sessions.size(), 1u);
    EXPECT_TRUE(result.plan.unallocated.empty());
    EXPECT_TRUE(result.acceptedMoves >= 1);
    EXPECT_FALSE(scheduling::validatePlan(input, result.plan).hasErrors());
}

TEST(local_search_merges_adjacent_sessions)
{
    auto input = window(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12));
    scheduling::Plan initial;
    initial.status = core::SolverStatus::FeasibleHeuristic;
    initial.sessions.push_back({"s1", "A", span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 9, 30)), {}, {"p"},
                                core::Duration::fromMinutes(30)});
    initial.sessions.push_back({"s2", "A", span(utc(2026, 3, 2, 9, 30), utc(2026, 3, 2, 10)), {}, {"p"},
                                core::Duration::fromMinutes(30)});

    const auto result = scheduling::improveSchedule(input, initial);
    EXPECT_EQ(result.plan.sessions.size(), 1u);
    EXPECT_FALSE(scheduling::validatePlan(input, result.plan).hasErrors());
}

TEST(local_search_splits_to_avoid_soft_protected_time)
{
    auto input = window(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11, 30));
    input.availabilityWindows = {span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 10, 30)),
                                 span(utc(2026, 3, 2, 11), utc(2026, 3, 2, 11, 30))};
    addSoftProtected(input, "w1", span(utc(2026, 3, 2, 10, 30), utc(2026, 3, 2, 11)), 1.0);

    scheduling::Plan initial;
    initial.status = core::SolverStatus::FeasibleHeuristic;
    initial.sessions.push_back({"s1", "A", span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 11)), {}, {"p"},
                                core::Duration::fromMinutes(60)});

    const auto result = scheduling::improveSchedule(input, initial);
    EXPECT_NEAR(result.finalCost, 0.0, 1e-9);
    EXPECT_EQ(result.plan.sessions.size(), 2u);
    EXPECT_FALSE(scheduling::validatePlan(input, result.plan).hasErrors());
}
