#include "Projects/Project.h"

namespace equilorien::projects {

const char* toString(ProjectState state)
{
    switch (state) {
    case ProjectState::Proposed: return "proposed";
    case ProjectState::Active: return "active";
    case ProjectState::Paused: return "paused";
    case ProjectState::Blocked: return "blocked";
    case ProjectState::Completed: return "completed";
    case ProjectState::Cancelled: return "cancelled";
    case ProjectState::Archived: return "archived";
    }
    return "unknown";
}

const char* toString(ApprovalState state)
{
    switch (state) {
    case ApprovalState::NotRequested: return "not-requested";
    case ApprovalState::Requested: return "requested";
    case ApprovalState::Granted: return "granted";
    case ApprovalState::Denied: return "denied";
    case ApprovalState::Expired: return "expired";
    }
    return "unknown";
}

} // namespace equilorien::projects
