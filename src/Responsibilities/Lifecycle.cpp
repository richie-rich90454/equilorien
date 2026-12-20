#include "Responsibilities/Responsibility.h"

#include <string>

namespace equilorien::responsibilities {
namespace {

// Transition matrix. Semantics, state by state:
//
// Inbox              triage only. May be accepted (Active), scheduled
//                    (Planned), or dropped (Cancelled/Expired).
// Active             accepted but not scheduled. May be planned, started,
//                    paused, blocked, handed to somebody else, completed
//                    directly (short task), cancelled or expired.
// Planned            scheduled. Same exits as Active plus back to Active when
//                    unscheduled.
// InProgress         work is happening. May pause, block, wait, complete,
//                    cancel or expire.
// Paused             deliberately stopped. Resume into Active/Planned/
//                    InProgress; may also block, wait, cancel or expire.
// Blocked            a prerequisite is unresolved. It may NOT enter
//                    InProgress: work must not start while blocked. It is
//                    released into Active/Planned/Paused once the prerequisite
//                    resolves, or into AwaitingOther if it now waits on input.
// AwaitingOther      waiting for input from another person. May resume into
//                    Active/Planned/InProgress, become Blocked/Paused, or be
//                    cancelled/expired.
// Completed          work is done, nothing submitted yet. May be submitted,
//                    archived, or reopened for corrections.
// Submitted          handed in but not graded. May move to
//                    AwaitingEvaluation, back to Completed (returned for
//                    correction) or Archived when no grade is expected.
// AwaitingEvaluation submitted and waiting for a grade. Ends in Archived once
//                    graded; may be reopened into InProgress for a retake.
// Cancelled          terminal. Explicit reopen only: Cancelled -> Inbox.
// Expired            terminal. Explicit reopen only: Expired -> Inbox (e.g.
//                    after extending a deadline).
// Archived           terminal. Explicit restore only: Archived -> Inbox.
//
// Self transitions are rejected: a transition must change the state.
bool isAllowed(LifecycleState from, LifecycleState to)
{
    switch (from) {
    case LifecycleState::Inbox:
        return to == LifecycleState::Active || to == LifecycleState::Planned
            || to == LifecycleState::Cancelled || to == LifecycleState::Expired;
    case LifecycleState::Active:
        return to == LifecycleState::Planned || to == LifecycleState::InProgress
            || to == LifecycleState::Paused || to == LifecycleState::Blocked
            || to == LifecycleState::AwaitingOther || to == LifecycleState::Completed
            || to == LifecycleState::Cancelled || to == LifecycleState::Expired;
    case LifecycleState::Planned:
        return to == LifecycleState::Active || to == LifecycleState::InProgress
            || to == LifecycleState::Paused || to == LifecycleState::Blocked
            || to == LifecycleState::AwaitingOther || to == LifecycleState::Cancelled
            || to == LifecycleState::Expired;
    case LifecycleState::InProgress:
        return to == LifecycleState::Paused || to == LifecycleState::Blocked
            || to == LifecycleState::AwaitingOther || to == LifecycleState::Completed
            || to == LifecycleState::Cancelled || to == LifecycleState::Expired;
    case LifecycleState::Paused:
        return to == LifecycleState::Active || to == LifecycleState::Planned
            || to == LifecycleState::InProgress || to == LifecycleState::Blocked
            || to == LifecycleState::AwaitingOther || to == LifecycleState::Cancelled
            || to == LifecycleState::Expired;
    case LifecycleState::Blocked:
        return to == LifecycleState::Active || to == LifecycleState::Planned
            || to == LifecycleState::Paused || to == LifecycleState::AwaitingOther
            || to == LifecycleState::Cancelled || to == LifecycleState::Expired;
    case LifecycleState::AwaitingOther:
        return to == LifecycleState::Active || to == LifecycleState::Planned
            || to == LifecycleState::InProgress || to == LifecycleState::Paused
            || to == LifecycleState::Blocked || to == LifecycleState::Cancelled
            || to == LifecycleState::Expired;
    case LifecycleState::Completed:
        return to == LifecycleState::Submitted || to == LifecycleState::AwaitingEvaluation
            || to == LifecycleState::InProgress || to == LifecycleState::Archived;
    case LifecycleState::Submitted:
        return to == LifecycleState::AwaitingEvaluation || to == LifecycleState::Completed
            || to == LifecycleState::Archived;
    case LifecycleState::AwaitingEvaluation:
        return to == LifecycleState::Archived || to == LifecycleState::InProgress;
    case LifecycleState::Cancelled:
    case LifecycleState::Expired:
    case LifecycleState::Archived:
        return to == LifecycleState::Inbox;
    }
    return false;
}

} // namespace

core::Status validateLifecycleTransition(LifecycleState from, LifecycleState to)
{
    if (from == to) {
        return core::makeError(core::ErrorCode::Validation,
            std::string("lifecycle transition must change state, both are ") + toString(from));
    }
    if (!isAllowed(from, to)) {
        return core::makeError(core::ErrorCode::Validation,
            std::string("lifecycle transition from ") + toString(from) + " to " + toString(to)
                + " is not permitted");
    }
    return {};
}

bool isTerminalState(LifecycleState state)
{
    return state == LifecycleState::Cancelled || state == LifecycleState::Expired
        || state == LifecycleState::Archived;
}

bool isClosedState(LifecycleState state)
{
    return state == LifecycleState::Completed || state == LifecycleState::Submitted
        || state == LifecycleState::AwaitingEvaluation || isTerminalState(state);
}

bool isFinishedState(LifecycleState state)
{
    return state == LifecycleState::Completed || state == LifecycleState::Submitted
        || state == LifecycleState::AwaitingEvaluation || state == LifecycleState::Archived;
}

bool canStartWork(LifecycleState state)
{
    return state == LifecycleState::Active || state == LifecycleState::Planned
        || state == LifecycleState::InProgress;
}

bool requiresEvaluation(LifecycleState state)
{
    return state == LifecycleState::Submitted || state == LifecycleState::AwaitingEvaluation;
}

const char* toString(LifecycleState state)
{
    switch (state) {
    case LifecycleState::Inbox: return "inbox";
    case LifecycleState::Active: return "active";
    case LifecycleState::Planned: return "planned";
    case LifecycleState::InProgress: return "in-progress";
    case LifecycleState::Paused: return "paused";
    case LifecycleState::Blocked: return "blocked";
    case LifecycleState::AwaitingOther: return "awaiting-other";
    case LifecycleState::Completed: return "completed";
    case LifecycleState::Submitted: return "submitted";
    case LifecycleState::AwaitingEvaluation: return "awaiting-evaluation";
    case LifecycleState::Cancelled: return "cancelled";
    case LifecycleState::Expired: return "expired";
    case LifecycleState::Archived: return "archived";
    }
    return "unknown";
}

const char* toString(DependencyType type)
{
    switch (type) {
    case DependencyType::FinishToStart: return "finish-to-start";
    case DependencyType::StartToStart: return "start-to-start";
    case DependencyType::FinishToFinish: return "finish-to-finish";
    case DependencyType::SoftPrerequisite: return "soft-prerequisite";
    case DependencyType::InformationDependency: return "information";
    case DependencyType::SharedPreparation: return "shared-preparation";
    case DependencyType::SharedResource: return "shared-resource";
    case DependencyType::MutuallyExclusive: return "mutually-exclusive";
    case DependencyType::ParentChild: return "parent-child";
    case DependencyType::ParticipantDependency: return "participant";
    case DependencyType::Substitution: return "substitution";
    case DependencyType::RecoveryAttempt: return "recovery-attempt";
    }
    return "unknown";
}

const char* toString(ConstraintKind kind)
{
    switch (kind) {
    case ConstraintKind::TimeWindow: return "time-window";
    case ConstraintKind::Resource: return "resource";
    case ConstraintKind::Eligibility: return "eligibility";
    case ConstraintKind::Approval: return "approval";
    case ConstraintKind::Location: return "location";
    case ConstraintKind::Policy: return "policy";
    case ConstraintKind::Other: return "other";
    }
    return "unknown";
}

bool isOrderingDependency(DependencyType type)
{
    // These types impose a direction on work. A cycle among them is impossible.
    switch (type) {
    case DependencyType::FinishToStart:
    case DependencyType::StartToStart:
    case DependencyType::FinishToFinish:
    case DependencyType::SoftPrerequisite:
    case DependencyType::ParentChild:
    case DependencyType::RecoveryAttempt:
        return true;
    // Associations that are symmetric or informational. A cycle containing one
    // of these is a valid association (shared resource, alternatives, ...),
    // not an impossible schedule.
    case DependencyType::InformationDependency:
    case DependencyType::SharedPreparation:
    case DependencyType::SharedResource:
    case DependencyType::MutuallyExclusive:
    case DependencyType::ParticipantDependency:
    case DependencyType::Substitution:
        return false;
    }
    return false;
}

} // namespace equilorien::responsibilities
