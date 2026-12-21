#include "Scheduling/Validator.h"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace equilorien::scheduling {

namespace {

using core::Duration;

bool sharesParticipant(const std::vector<std::string>& a, const std::vector<std::string>& b)
{
    for (const auto& left : a) {
        for (const auto& right : b) {
            if (left == right) {
                return true;
            }
        }
    }
    return false;
}

const Activity* findActivity(const SchedulingInput& input, const std::string& id)
{
    for (const auto& activity : input.activities) {
        if (activity.id == id) {
            return &activity;
        }
    }
    return nullptr;
}

const Resource* findResource(const SchedulingInput& input, const std::string& id)
{
    for (const auto& resource : input.resources) {
        if (resource.id == id) {
            return &resource;
        }
    }
    return nullptr;
}

Interval reservedInterval(const Activity* activity, const PlanSession& session)
{
    if (!activity) {
        return session.interval;
    }
    const Duration before = activity->setupBuffer + activity->travelBuffer;
    return Interval(session.interval.begin() - before.value(),
                    session.interval.end() + activity->transitionBuffer.value());
}

void add(ValidationReport& report, IssueSeverity severity, std::string code, std::string message, std::string entityId)
{
    report.issues.push_back(ValidationIssue{severity, std::move(code), std::move(message), std::move(entityId)});
}

std::string sessionLabel(const PlanSession& session) { return "session '" + session.id + "'"; }

} // namespace

bool ValidationReport::hasErrors() const
{
    return std::any_of(issues.begin(), issues.end(),
                       [](const ValidationIssue& issue) { return issue.severity == IssueSeverity::Error; });
}

std::size_t ValidationReport::count(IssueSeverity severity) const
{
    return static_cast<std::size_t>(std::count_if(
        issues.begin(), issues.end(), [severity](const ValidationIssue& issue) { return issue.severity == severity; }));
}

ValidationReport validatePlan(const SchedulingInput& input, const Plan& plan)
{
    ValidationReport report;

    std::map<std::string, const Activity*> activities;
    for (const auto& activity : input.activities) {
        activities.emplace(activity.id, &activity);
    }

    std::map<std::string, Duration> lockedEffort;
    for (const auto& locked : input.lockedEntries) {
        if (locked.activityId.empty()) {
            continue;
        }
        if (!findActivity(input, locked.activityId)) {
            add(report, IssueSeverity::Error, "referential-integrity",
                "locked entry '" + locked.id + "' references unknown activity '" + locked.activityId + "'", locked.id);
            continue;
        }
        lockedEffort[locked.activityId] += locked.interval.duration();
    }

    for (const auto& dependency : input.dependencies) {
        if (!findActivity(input, dependency.prerequisiteId) || !findActivity(input, dependency.dependentId)) {
            add(report, IssueSeverity::Error, "referential-integrity", "dependency references an unknown activity",
                dependency.prerequisiteId + "->" + dependency.dependentId);
        }
    }

    {
        std::set<std::string> sessionIds;
        for (const auto& session : plan.sessions) {
            if (!sessionIds.insert(session.id).second) {
                add(report, IssueSeverity::Error, "referential-integrity", "duplicate session id '" + session.id + "'",
                    session.id);
            }
            const Activity* activity = findActivity(input, session.activityId);
            if (!activity) {
                add(report, IssueSeverity::Error, "referential-integrity",
                    sessionLabel(session) + " references unknown activity '" + session.activityId + "'", session.id);
            }
            for (const auto& resourceId : session.resourceIds) {
                if (!findResource(input, resourceId)) {
                    add(report, IssueSeverity::Error, "referential-integrity",
                        sessionLabel(session) + " uses unknown resource '" + resourceId + "'", session.id);
                }
            }
            if (activity && !sharesParticipant(session.participantIds, activity->participantIds) &&
                session.participantIds != activity->participantIds) {
                add(report, IssueSeverity::Warning, "selected-action",
                    sessionLabel(session) + " participants do not match the activity", session.id);
            }
        }
        for (const auto& unallocated : plan.unallocated) {
            if (!findActivity(input, unallocated.activityId)) {
                add(report, IssueSeverity::Error, "referential-integrity",
                    "unallocated entry references unknown activity '" + unallocated.activityId + "'",
                    unallocated.activityId);
            }
        }
    }

    // Time and participant overlaps.
    for (std::size_t i = 0; i < plan.sessions.size(); ++i) {
        for (std::size_t j = i + 1; j < plan.sessions.size(); ++j) {
            const PlanSession& a = plan.sessions[i];
            const PlanSession& b = plan.sessions[j];
            if (!sharesParticipant(a.participantIds, b.participantIds) && a.activityId != b.activityId) {
                continue;
            }
            const Activity* activityA = findActivity(input, a.activityId);
            const Activity* activityB = findActivity(input, b.activityId);
            if (a.interval.overlaps(b.interval)) {
                add(report, IssueSeverity::Error, "overlap", sessionLabel(a) + " overlaps " + sessionLabel(b), a.id);
            } else if (reservedInterval(activityA, a).overlaps(reservedInterval(activityB, b))) {
                add(report, IssueSeverity::Error, "travel-buffer",
                    sessionLabel(a) + " buffers collide with " + sessionLabel(b), a.id);
            }
        }
    }

    for (const auto& session : plan.sessions) {
        const Activity* activity = findActivity(input, session.activityId);
        const Interval reserved = reservedInterval(activity, session);

        for (const auto& event : input.fixedEvents) {
            if (!sharesParticipant(session.participantIds, event.participantIds)) {
                continue;
            }
            if (session.interval.overlaps(event.interval)) {
                add(report, IssueSeverity::Error, "participant-overlap",
                    sessionLabel(session) + " overlaps fixed event '" + event.id + "'", session.id);
            } else if (reserved.overlaps(event.interval)) {
                add(report, IssueSeverity::Error, "travel-buffer",
                    sessionLabel(session) + " buffers collide with fixed event '" + event.id + "'", session.id);
            }
        }

        for (const auto& locked : input.lockedEntries) {
            const bool related = sharesParticipant(session.participantIds, locked.participantIds) ||
                                 (!locked.activityId.empty() && locked.activityId == session.activityId);
            if (!related) {
                continue;
            }
            if (session.interval.overlaps(locked.interval)) {
                add(report, IssueSeverity::Error, "locked-commitment",
                    sessionLabel(session) + " overlaps locked entry '" + locked.id + "'", session.id);
            } else if (reserved.overlaps(locked.interval)) {
                add(report, IssueSeverity::Error, "travel-buffer",
                    sessionLabel(session) + " buffers collide with locked entry '" + locked.id + "'", session.id);
            }
        }

        for (const auto& protectedWindow : input.protectedWindows) {
            if (!session.interval.overlaps(protectedWindow.interval)) {
                continue;
            }
            add(report, protectedWindow.hard ? IssueSeverity::Error : IssueSeverity::Warning, "protected-time",
                sessionLabel(session) + " overlaps protected window '" + protectedWindow.id + "'", session.id);
        }

        if (activity && activity->deadline && session.interval.end() > *activity->deadline) {
            add(report, IssueSeverity::Error, "deadline",
                sessionLabel(session) + " ends after the deadline of '" + activity->id + "'", session.id);
        }

        if (activity) {
            std::size_t activitySessions = 0;
            for (const auto& other : plan.sessions) {
                if (other.activityId == activity->id) {
                    ++activitySessions;
                }
            }
            const bool lastShortSession =
                activity->remainingEffort < activity->minSessionLength && activitySessions == 1;
            if (session.effort < activity->minSessionLength && !lastShortSession) {
                add(report, IssueSeverity::Error, "session-length",
                    sessionLabel(session) + " is shorter than the minimum session length", session.id);
            }
            if (!activity->maxSessionLength.isZero() && session.effort > activity->maxSessionLength) {
                add(report, IssueSeverity::Error, "session-length",
                    sessionLabel(session) + " exceeds the maximum session length", session.id);
            }
        }
    }

    // Preparation spacing (PLAN 22): a plan that violates the declared gap or
    // daily session cap is reported, never silently accepted.
    for (const auto& activity : input.activities) {
        const SessionShape& shape = activity.shape;
        if (shape.minimumGap.isZero() && shape.maximumSessionsPerDay == 0) {
            continue;
        }
        std::vector<Interval> intervals;
        for (const auto& session : plan.sessions) {
            if (session.activityId == activity.id) {
                intervals.push_back(session.interval);
            }
        }
        for (const auto& locked : input.lockedEntries) {
            if (locked.activityId == activity.id) {
                intervals.push_back(locked.interval);
            }
        }
        std::sort(intervals.begin(), intervals.end(),
                  [](const Interval& a, const Interval& b) { return a.begin() < b.begin(); });
        std::map<std::int64_t, int> perDay;
        for (std::size_t index = 0; index < intervals.size(); ++index) {
            if (!shape.minimumGap.isZero() && index > 0 &&
                intervals[index].begin() < intervals[index - 1].end() + shape.minimumGap.value()) {
                add(report, IssueSeverity::Error, "session-spacing",
                    "two sessions of '" + activity.id + "' are closer than the declared minimum gap", activity.id);
            }
            if (shape.maximumSessionsPerDay > 0) {
                const std::int64_t day = core::floorDiv(intervals[index].begin().time_since_epoch().count(), 86400);
                if (++perDay[day] > shape.maximumSessionsPerDay) {
                    add(report, IssueSeverity::Error, "session-spacing",
                        "activity '" + activity.id + "' exceeds its daily session cap", activity.id);
                }
            }
        }
    }

    // Resource capacity and availability.
    for (const auto& resource : input.resources) {
        std::vector<const PlanSession*> users;
        for (const auto& session : plan.sessions) {
            if (std::find(session.resourceIds.begin(), session.resourceIds.end(), resource.id) !=
                session.resourceIds.end()) {
                users.push_back(&session);
            } else {
                continue;
            }
            if (!resource.availability.empty()) {
                bool available = false;
                for (const auto& window : resource.availability) {
                    if (window.begin() <= session.interval.begin() && session.interval.end() <= window.end()) {
                        available = true;
                        break;
                    }
                }
                if (!available) {
                    add(report, IssueSeverity::Warning, "resource-availability",
                        sessionLabel(session) + " lies outside the availability of resource '" + resource.id + "'",
                        session.id);
                }
            }
        }
        for (const PlanSession* session : users) {
            int overlapping = 0;
            for (const PlanSession* other : users) {
                if (session->interval.overlaps(other->interval)) {
                    ++overlapping;
                }
            }
            if (overlapping > resource.capacity) {
                add(report, IssueSeverity::Error, "resource-capacity",
                    "resource '" + resource.id + "' is over capacity around " + sessionLabel(*session) + " (" +
                        std::to_string(overlapping) + " > " + std::to_string(resource.capacity) + ")",
                    resource.id);
            }
        }
    }

    // Dependencies.
    for (const auto& dependency : input.dependencies) {
        if (!dependency.hard) {
            continue;
        }
        std::optional<core::Instant> prerequisiteEnd;
        std::optional<core::Instant> dependentStart;
        Duration prerequisiteScheduled;
        for (const auto& session : plan.sessions) {
            if (session.activityId == dependency.prerequisiteId) {
                prerequisiteScheduled += session.effort;
                if (!prerequisiteEnd || session.interval.end() > *prerequisiteEnd) {
                    prerequisiteEnd = session.interval.end();
                }
            }
            if (session.activityId == dependency.dependentId) {
                if (!dependentStart || session.interval.begin() < *dependentStart) {
                    dependentStart = session.interval.begin();
                }
            }
        }
        for (const auto& locked : input.lockedEntries) {
            if (locked.activityId == dependency.prerequisiteId) {
                prerequisiteScheduled += locked.interval.duration();
                if (!prerequisiteEnd || locked.interval.end() > *prerequisiteEnd) {
                    prerequisiteEnd = locked.interval.end();
                }
            }
        }
        const Activity* prerequisite = findActivity(input, dependency.prerequisiteId);
        const Duration prerequisiteRemaining =
            prerequisite ? prerequisite->remainingEffort - prerequisiteScheduled : Duration::zero();
        if (dependentStart && prerequisiteRemaining > Duration::zero()) {
            add(report, IssueSeverity::Warning, "dependency",
                "dependent '" + dependency.dependentId + "' is scheduled while prerequisite '" +
                    dependency.prerequisiteId + "' is incomplete",
                dependency.dependentId);
        }
        if (dependentStart && prerequisiteEnd && *dependentStart < *prerequisiteEnd + dependency.minimumLag.value()) {
            add(report, IssueSeverity::Error, "dependency",
                "dependent '" + dependency.dependentId + "' starts before prerequisite '" + dependency.prerequisiteId +
                    "' plus lag",
                dependency.dependentId);
        }
    }

    // Travel/setup/transition buffers between consecutive sessions of one activity.
    {
        std::map<std::string, std::vector<const PlanSession*>> byActivity;
        for (const auto& session : plan.sessions) {
            byActivity[session.activityId].push_back(&session);
        }
        for (auto& entry : byActivity) {
            auto& sessions = entry.second;
            std::sort(sessions.begin(), sessions.end(), [](const PlanSession* a, const PlanSession* b) {
                return a->interval.begin() < b->interval.begin();
            });
            const Activity* activity = findActivity(input, entry.first);
            if (!activity) {
                continue;
            }
            for (std::size_t i = 1; i < sessions.size(); ++i) {
                const PlanSession& previous = *sessions[i - 1];
                const PlanSession& next = *sessions[i];
                if (next.interval.begin() < previous.interval.end()) {
                    continue; // already reported as an overlap
                }
                const Duration required = activity->transitionBuffer + activity->setupBuffer + activity->travelBuffer;
                const Duration gap(next.interval.begin() - previous.interval.end());
                if (gap < required) {
                    add(report, IssueSeverity::Error, "travel-buffer",
                        "sessions '" + previous.id + "' and '" + next.id + "' are closer than the buffers require",
                        entry.first);
                }
            }
        }
    }

    // Effort bookkeeping: allocation must match what was scheduled.
    {
        std::map<std::string, Duration> scheduled;
        for (const auto& session : plan.sessions) {
            scheduled[session.activityId] += session.effort;
        }
        std::map<std::string, Duration> unallocated;
        for (const auto& entry : plan.unallocated) {
            if (entry.remaining <= Duration::zero()) {
                add(report, IssueSeverity::Error, "selected-action",
                    "activity '" + entry.activityId + "' is listed as unallocated with no remaining effort",
                    entry.activityId);
            }
            unallocated[entry.activityId] += entry.remaining;
        }
        for (const auto& activity : input.activities) {
            Duration total = lockedEffort[activity.id] + scheduled[activity.id] + unallocated[activity.id];
            if (total != activity.remainingEffort) {
                std::ostringstream message;
                message << "activity '" << activity.id << "' has " << activity.remainingEffort.minutes()
                        << " remaining minutes but " << total.minutes() << " are accounted for";
                add(report, IssueSeverity::Error, "effort-consistency", message.str(), activity.id);
            }
        }
    }

    // Declared constraints: hard ones must be enforceable, soft ones scorable.
    for (const auto& constraint : input.constraints) {
        if (constraint.strength == ConstraintStrength::Hard) {
            if (constraint.kind == ConstraintKind::Custom ||
                constraint.kind == ConstraintKind::ParticipantAvailability) {
                add(report, IssueSeverity::Error, "unsupported-hard-constraint",
                    "hard constraint '" + constraint.id + "' of kind '" + toString(constraint.kind) +
                        "' cannot be enforced",
                    constraint.id);
            }
        } else {
            switch (constraint.kind) {
            case ConstraintKind::Deadline:
            case ConstraintKind::ProtectedTime:
            case ConstraintKind::MaxSessionLength:
            case ConstraintKind::Custom: break;
            default:
                add(report, IssueSeverity::Info, "unscored-soft-constraint",
                    "soft constraint '" + constraint.id + "' of kind '" + toString(constraint.kind) +
                        "' has no defined score",
                    constraint.id);
                break;
            }
        }
    }

    if (!plan.unallocated.empty() && plan.status == core::SolverStatus::FeasibleHeuristic) {
        add(report, IssueSeverity::Warning, "status-inconsistent",
            "plan reports 'feasible heuristic' while activities remain unallocated", "");
    }

    return report;
}

} // namespace equilorien::scheduling
