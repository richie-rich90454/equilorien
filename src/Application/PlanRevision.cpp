#include "Application/PlanRevision.h"

#include "Application/Workspace.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::application {

namespace {

core::Instant nowInstant()
{
    return core::Instant(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()));
}

std::int64_t minutesOf(const core::Interval& interval)
{
    const auto minutes =
        std::chrono::duration_cast<std::chrono::minutes>(interval.end() - interval.begin()).count();
    return std::max<std::int64_t>(0, minutes);
}

bool sameInterval(const core::Interval& left, const core::Interval& right)
{
    return left.begin() == right.begin() && left.end() == right.end();
}

} // namespace

core::Result<PlanRevisionPreview> previewPlanRevision(Workspace& workspace, const PlanRevisionRequest& request)
{
    const core::Instant now = nowInstant();
    auto planned = workspace.listPlannedSessions(now - std::chrono::hours(24 * 30),
                                                 now + std::chrono::hours(24 * 30));
    if (!planned) {
        return planned.error();
    }

    core::Instant horizonBegin = now;
    core::Instant horizonEnd = now + std::chrono::hours(24 * 7);
    for (const auto& session : planned.value()) {
        horizonBegin = std::min(horizonBegin, session.startsAt);
        horizonEnd = std::max(horizonEnd, session.endsAt + std::chrono::hours(2));
    }
    if (!(horizonBegin < horizonEnd)) {
        horizonEnd = horizonBegin + std::chrono::hours(24);
    }
    const core::Interval horizon{horizonBegin, horizonEnd};

    scheduling::SchedulingInput input;
    input.horizon = horizon;
    input.availabilityWindows = {horizon};
    input.sourceRevision = workspace.revision().value();
    input.minimumWindowLength = core::Duration::fromMinutes(15);

    if (const auto events = workspace.listEvents(horizon.begin(), horizon.end(), 10000); events) {
        for (const auto& event : events.value()) {
            scheduling::FixedEvent fixed;
            fixed.id = event.id;
            fixed.title = event.title;
            fixed.interval = core::Interval{event.startsAt, event.endsAt};
            input.fixedEvents.push_back(std::move(fixed));
        }
    }

    scheduling::Plan incumbent;
    incumbent.sourceRevision = input.sourceRevision;
    std::map<std::string, core::Duration> plannedEffort;
    for (const auto& session : planned.value()) {
        scheduling::PlanSession plannedSession;
        plannedSession.id = session.id;
        plannedSession.activityId = session.responsibilityId;
        plannedSession.interval = core::Interval{session.startsAt, session.endsAt};
        plannedSession.effort = session.plannedMinutes > 0
            ? core::Duration::fromMinutes(static_cast<double>(session.plannedMinutes))
            : core::Duration::fromMinutes(static_cast<double>(minutesOf(plannedSession.interval)));
        incumbent.sessions.push_back(plannedSession);
        plannedEffort[session.responsibilityId] += plannedSession.effort;
        if (session.status == "locked") {
            scheduling::LockedEntry locked;
            locked.id = session.id;
            locked.activityId = session.responsibilityId;
            locked.interval = plannedSession.interval;
            locked.absoluteLock = true;
            input.lockedEntries.push_back(std::move(locked));
        }
    }

    if (const auto responsibilities = workspace.listResponsibilities(10000); responsibilities) {
        for (const auto& responsibility : responsibilities.value()) {
            if (!responsibility.isOpen()) {
                continue;
            }
            const auto metrics = workspace.recordedMetrics(responsibility.id.value());
            if (!metrics || !metrics.value().estimatedEffortMinutes) {
                continue;
            }
            const core::Duration estimate =
                core::Duration::fromMinutes(*metrics.value().estimatedEffortMinutes);
            const core::Duration remaining = estimate - plannedEffort[responsibility.id.value()];
            if (remaining.isNegative() || remaining.isZero()) {
                continue;
            }
            scheduling::Activity activity;
            activity.id = responsibility.id.value();
            activity.responsibilityId = responsibility.id.value();
            activity.title = responsibility.title;
            activity.remainingEffort = remaining;
            activity.minSessionLength = core::Duration::fromMinutes(15);
            if (responsibility.deadline) {
                activity.deadline = responsibility.deadline;
            }
            input.activities.push_back(std::move(activity));
        }
    }

    scheduling::RepairRequest repair;
    repair.input = input;
    repair.incumbent = incumbent;
    repair.changes = {request.change};
    repair.freeze = scheduling::FreezePolicy{request.freezeUntil, true};
    repair.materialityThreshold = request.materialityThreshold;

    auto repaired = scheduling::repairPlan(repair);
    if (!repaired) {
        return repaired.error();
    }

    PlanRevisionPreview preview;
    preview.baseline = workspace.revision();
    preview.proposed = repaired.value().proposed;
    preview.reason = repaired.value().reason;
    preview.sessions = repaired.value().plan.sessions;
    preview.incumbentSessions = incumbent.sessions;
    preview.disruption = repaired.value().disruption;
    preview.incumbentCost = repaired.value().incumbentCost;
    preview.repairedCost = repaired.value().repairedCost;
    for (const auto& session : preview.sessions) {
        const bool kept = std::any_of(
            incumbent.sessions.begin(), incumbent.sessions.end(), [&session](const scheduling::PlanSession& old) {
                return old.activityId == session.activityId && sameInterval(old.interval, session.interval);
            });
        if (!kept) {
            preview.changes.push_back(PlanRevisionChange{PlanRevisionChange::Kind::Moved, session});
        }
    }
    return preview;
}

core::Status applyPlanRevision(Workspace& workspace, const PlanRevisionPreview& preview)
{
    if (workspace.revision() != preview.baseline) {
        return core::Status{core::makeError(
            core::ErrorCode::StaleResult, "the workspace changed since the revised plan was previewed")};
    }
    if (!preview.proposed) {
        return core::Status{
            core::makeError(core::ErrorCode::InvalidArgument, "there is no revised plan to apply")};
    }
    if (preview.sessions.empty()) {
        return core::Status{core::makeError(core::ErrorCode::InvalidArgument, "the revised plan is empty")};
    }

    std::vector<persistence::PlannedSessionRecord> existing;
    for (const auto& session : preview.incumbentSessions) {
        const auto record = workspace.plannedSession(session.id);
        if (!record) {
            return record.error();
        }
        if (record.value()) {
            existing.push_back(*record.value());
        }
    }

    std::vector<bool> used(existing.size(), false);
    for (const auto& proposed : preview.sessions) {
        int match = -1;
        for (std::size_t index = 0; index < existing.size(); ++index) {
            if (used[index]) {
                continue;
            }
            const auto& record = existing[index];
            if (record.responsibilityId != proposed.activityId) {
                continue;
            }
            if (sameInterval(core::Interval{record.startsAt, record.endsAt}, proposed.interval)) {
                match = static_cast<int>(index);
                break;
            }
            if (match < 0) {
                match = static_cast<int>(index);
            }
        }
        if (match >= 0) {
            used[static_cast<std::size_t>(match)] = true;
            persistence::PlannedSessionRecord record = existing[static_cast<std::size_t>(match)];
            if (sameInterval(core::Interval{record.startsAt, record.endsAt}, proposed.interval)) {
                continue;
            }
            record.startsAt = proposed.interval.begin();
            record.endsAt = proposed.interval.end();
            record.plannedMinutes =
                proposed.effort.isZero() ? minutesOf(proposed.interval)
                                         : static_cast<std::int64_t>(proposed.effort.minutes());
            const auto updated = workspace.updatePlannedSession(record);
            if (!updated) {
                return updated;
            }
        } else {
            persistence::PlannedSessionRecord record;
            record.responsibilityId = proposed.activityId;
            record.startsAt = proposed.interval.begin();
            record.endsAt = proposed.interval.end();
            record.plannedMinutes =
                proposed.effort.isZero() ? minutesOf(proposed.interval)
                                         : static_cast<std::int64_t>(proposed.effort.minutes());
            const auto added = workspace.addPlannedSession(record);
            if (!added) {
                return added.error();
            }
        }
    }

    for (std::size_t index = 0; index < existing.size(); ++index) {
        if (used[index]) {
            continue;
        }
        persistence::PlannedSessionRecord record = existing[index];
        record.status = "superseded";
        const auto updated = workspace.updatePlannedSession(record);
        if (!updated) {
            return updated;
        }
    }
    return {};
}

} // namespace equilorien::application
