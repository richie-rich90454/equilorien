#include "TestHarness.h"

#include "Responsibilities/Responsibility.h"

#include <set>
#include <vector>

using namespace equilorien::responsibilities;
namespace core = equilorien::core;

namespace {

const std::vector<LifecycleState>& allStates()
{
    static const std::vector<LifecycleState> states = {
        LifecycleState::Inbox, LifecycleState::Active, LifecycleState::Planned,
        LifecycleState::InProgress, LifecycleState::Paused, LifecycleState::Blocked,
        LifecycleState::AwaitingOther, LifecycleState::Completed, LifecycleState::Submitted,
        LifecycleState::AwaitingEvaluation, LifecycleState::Cancelled, LifecycleState::Expired,
        LifecycleState::Archived};
    return states;
}

bool allowed(LifecycleState from, LifecycleState to)
{
    return validateLifecycleTransition(from, to).ok();
}

} // namespace

TEST(LifecycleSelfTransitionsRejected)
{
    for (const LifecycleState state : allStates()) {
        EXPECT_FALSE(allowed(state, state));
    }
}

TEST(LifecycleAllStatesAreReachableFromInbox)
{
    std::set<LifecycleState> reached{LifecycleState::Inbox};
    std::vector<LifecycleState> frontier{LifecycleState::Inbox};
    while (!frontier.empty()) {
        const LifecycleState current = frontier.back();
        frontier.pop_back();
        for (const LifecycleState target : allStates()) {
            if (allowed(current, target) && reached.insert(target).second) {
                frontier.push_back(target);
            }
        }
    }
    for (const LifecycleState state : allStates()) {
        EXPECT_TRUE(reached.contains(state));
    }
}

TEST(LifecycleTerminalStatesOnlyReopenIntoInbox)
{
    for (const LifecycleState state : allStates()) {
        for (const LifecycleState target : allStates()) {
            if (!isTerminalState(state)) {
                EXPECT_FALSE(allowed(state, target) && target == LifecycleState::Inbox);
                continue;
            }
            EXPECT_EQ(allowed(state, target), target == LifecycleState::Inbox);
        }
    }
}

TEST(LifecycleBlockedCannotStartWork)
{
    EXPECT_FALSE(canStartWork(LifecycleState::Blocked));
    EXPECT_FALSE(allowed(LifecycleState::Blocked, LifecycleState::InProgress));
    for (const LifecycleState target : allStates()) {
        if (allowed(LifecycleState::Blocked, target)) {
            // A release may land in a work-capable state, but never directly in
            // an in-progress state while the block is still in force.
            EXPECT_FALSE(target == LifecycleState::InProgress);
        }
    }
    EXPECT_TRUE(allowed(LifecycleState::Blocked, LifecycleState::Active));
    EXPECT_TRUE(allowed(LifecycleState::Blocked, LifecycleState::Planned));
}

TEST(LifecycleSubmissionIsNotEvaluation)
{
    EXPECT_TRUE(allowed(LifecycleState::Completed, LifecycleState::Submitted));
    EXPECT_TRUE(allowed(LifecycleState::Submitted, LifecycleState::AwaitingEvaluation));
    EXPECT_TRUE(allowed(LifecycleState::AwaitingEvaluation, LifecycleState::Archived));
    EXPECT_TRUE(allowed(LifecycleState::Completed, LifecycleState::Archived));
    EXPECT_FALSE(allowed(LifecycleState::InProgress, LifecycleState::Submitted));
    EXPECT_FALSE(allowed(LifecycleState::Inbox, LifecycleState::Submitted));

    EXPECT_TRUE(requiresEvaluation(LifecycleState::Submitted));
    EXPECT_TRUE(requiresEvaluation(LifecycleState::AwaitingEvaluation));
    EXPECT_FALSE(requiresEvaluation(LifecycleState::Completed));
    // Submitted work satisfies prerequisites even before a grade exists.
    EXPECT_TRUE(isFinishedState(LifecycleState::Submitted));
}

TEST(LifecycleCompletionAndReopenRules)
{
    EXPECT_TRUE(allowed(LifecycleState::Completed, LifecycleState::InProgress));
    EXPECT_TRUE(allowed(LifecycleState::AwaitingEvaluation, LifecycleState::InProgress));
    EXPECT_FALSE(allowed(LifecycleState::Cancelled, LifecycleState::Completed));
    EXPECT_FALSE(allowed(LifecycleState::Archived, LifecycleState::Active));
    EXPECT_TRUE(allowed(LifecycleState::Cancelled, LifecycleState::Inbox));
    EXPECT_TRUE(allowed(LifecycleState::Expired, LifecycleState::Inbox));
    EXPECT_TRUE(allowed(LifecycleState::Archived, LifecycleState::Inbox));
}

TEST(LifecyclePredicates)
{
    EXPECT_TRUE(isTerminalState(LifecycleState::Archived));
    EXPECT_FALSE(isTerminalState(LifecycleState::Completed));
    EXPECT_TRUE(isClosedState(LifecycleState::Submitted));
    EXPECT_TRUE(isClosedState(LifecycleState::Cancelled));
    EXPECT_FALSE(isClosedState(LifecycleState::InProgress));
    EXPECT_FALSE(isFinishedState(LifecycleState::Cancelled));
    EXPECT_FALSE(isFinishedState(LifecycleState::Expired));
    EXPECT_TRUE(isFinishedState(LifecycleState::Archived));

    EXPECT_TRUE(canStartWork(LifecycleState::Active));
    EXPECT_TRUE(canStartWork(LifecycleState::Planned));
    EXPECT_TRUE(canStartWork(LifecycleState::InProgress));
    EXPECT_FALSE(canStartWork(LifecycleState::Blocked));
    EXPECT_FALSE(canStartWork(LifecycleState::Paused));
    EXPECT_FALSE(canStartWork(LifecycleState::AwaitingOther));
    EXPECT_FALSE(canStartWork(LifecycleState::Inbox));
}

TEST(LifecycleInvalidTransitionReportsValidationError)
{
    const core::Status status = validateLifecycleTransition(LifecycleState::Blocked,
        LifecycleState::InProgress);
    EXPECT_FALSE(status.ok());
    EXPECT_EQ(static_cast<int>(status.error().code), static_cast<int>(core::ErrorCode::Validation));
    EXPECT_FALSE(status.error().message.empty());
}
