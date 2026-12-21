#include "Application/PlanRevision.h"

#include "Application/Workspace.h"
#include "Scheduling/Validator.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace equilorien::application {

namespace {

core::Instant nowInstant()
{
    return core::Instant(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()));
}

std::int64_t minutesOf(const core::Interval& interval)
{
    const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(interval.end() - interval.begin()).count();
    return std::max<std::int64_t>(0, minutes);
}

bool sameInterval(const core::Interval& left, const core::Interval& right)
{
    return left.begin() == right.begin() && left.end() == right.end();
}

} // namespace

namespace {

struct RevisionBase {
    scheduling::SchedulingInput input;
    scheduling::Plan incumbent;
    // Already planned effort per responsibility. The repair input subtracts it
    // from the estimate, but a plan validation must compare sessions with the
    // whole estimate.
    std::map<std::string, core::Duration> plannedEffort;
};

core::Result<RevisionBase> buildRevisionBase(Workspace& workspace)
{
    const core::Instant now = nowInstant();
    auto planned = workspace.listPlannedSessions(now - std::chrono::hours(24 * 30), now + std::chrono::hours(24 * 30));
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
        plannedSession.effort =
            session.plannedMinutes > 0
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
            const core::Duration estimate = core::Duration::fromMinutes(*metrics.value().estimatedEffortMinutes);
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

    RevisionBase base;
    base.input = std::move(input);
    base.incumbent = std::move(incumbent);
    base.plannedEffort = std::move(plannedEffort);
    return base;
}

} // namespace

core::Result<PlanRevisionPreview> previewPlanRevision(Workspace& workspace, const PlanRevisionRequest& request)
{
    auto built = buildRevisionBase(workspace);
    if (!built) {
        return built.error();
    }
    scheduling::SchedulingInput& input = built.value().input;
    scheduling::Plan& incumbent = built.value().incumbent;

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
    preview.request = request;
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
        return core::Status{core::makeError(core::ErrorCode::StaleResult,
                                            "the workspace changed since the revised plan was previewed")};
    }
    if (!preview.proposed) {
        return core::Status{core::makeError(core::ErrorCode::InvalidArgument, "there is no revised plan to apply")};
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
            record.plannedMinutes = proposed.effort.isZero() ? minutesOf(proposed.interval)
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
            record.plannedMinutes = proposed.effort.isZero() ? minutesOf(proposed.interval)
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

std::vector<PlanRevisionChangeSummary> summarizePlanRevision(const PlanRevisionPreview& preview)
{
    std::vector<PlanRevisionChangeSummary> summaries;
    summaries.reserve(preview.changes.size());
    for (std::size_t index = 0; index < preview.changes.size(); ++index) {
        const PlanRevisionChange& change = preview.changes[index];
        PlanRevisionChangeSummary summary;
        summary.index = index;
        summary.moved = change.kind == PlanRevisionChange::Kind::Moved;
        summary.activityId = change.session.activityId;
        summary.begin = change.session.interval.begin();
        summary.end = change.session.interval.end();
        summary.effort = change.session.effort;
        summaries.push_back(std::move(summary));
    }
    return summaries;
}

core::Status applyPlanRevisionSubset(Workspace& workspace, const PlanRevisionPreview& preview,
                                     const std::vector<std::size_t>& selectedChanges,
                                     scheduling::ValidationReport* report)
{
    if (workspace.revision() != preview.baseline) {
        return core::Status{core::makeError(core::ErrorCode::StaleResult,
                                            "the workspace changed since the revised plan was previewed")};
    }
    if (!preview.proposed) {
        return core::Status{core::makeError(core::ErrorCode::InvalidArgument, "there is no revised plan")};
    }
    if (selectedChanges.empty()) {
        return core::Status{core::makeError(core::ErrorCode::InvalidArgument, "select at least one change")};
    }
    std::set<std::size_t> selected;
    for (const std::size_t index : selectedChanges) {
        if (index >= preview.changes.size()) {
            return core::Status{
                core::makeError(core::ErrorCode::InvalidArgument, "the selected change does not exist")};
        }
        selected.insert(index);
    }

    auto built = buildRevisionBase(workspace);
    if (!built) {
        return core::Status{built.error()};
    }

    // A session of the incumbent that the full preview did not keep is the one
    // a moved change replaces. Indices are used because session ids are only
    // unique within the plan, not across the repair's proposed sessions.
    std::vector<std::size_t> displaced;
    for (std::size_t index = 0; index < built.value().incumbent.sessions.size(); ++index) {
        const scheduling::PlanSession& session = built.value().incumbent.sessions[index];
        const bool kept = std::any_of(
            preview.sessions.begin(), preview.sessions.end(), [&session](const scheduling::PlanSession& proposed) {
                return proposed.activityId == session.activityId && sameInterval(proposed.interval, session.interval);
            });
        if (!kept) {
            displaced.push_back(index);
        }
    }

    struct Write {
        std::size_t index{0};
        std::optional<scheduling::PlanSession> replaced;
    };
    std::vector<Write> writes;
    scheduling::Plan candidate;
    candidate.sourceRevision = built.value().input.sourceRevision;
    candidate.sessions = built.value().incumbent.sessions;
    for (const std::size_t index : selected) {
        const PlanRevisionChange& change = preview.changes[index];
        if (change.kind == PlanRevisionChange::Kind::Added) {
            candidate.sessions.push_back(change.session);
            writes.push_back(Write{index, std::nullopt});
            continue;
        }
        const auto match = std::find_if(displaced.begin(), displaced.end(), [&](const std::size_t oldIndex) {
            return built.value().incumbent.sessions[oldIndex].activityId == change.session.activityId;
        });
        if (match == displaced.end()) {
            return core::Status{core::makeError(core::ErrorCode::Validation,
                                                "the change no longer matches a planned session",
                                                change.session.activityId)};
        }
        const std::size_t incumbentIndex = *match;
        displaced.erase(match);
        const scheduling::PlanSession replaced = built.value().incumbent.sessions[incumbentIndex];
        candidate.sessions[incumbentIndex] = change.session;
        writes.push_back(Write{index, replaced});
    }

    scheduling::SchedulingInput validationInput = built.value().input;
    for (auto& activity : validationInput.activities) {
        const auto planned = built.value().plannedEffort.find(activity.id);
        if (planned != built.value().plannedEffort.end()) {
            activity.remainingEffort += planned->second;
        }
        // The overrun is extra work on the same activity, so the validated
        // estimate must include it.
        if (preview.request.change.kind == scheduling::ChangeKind::Overrun &&
            activity.id == preview.request.change.entityId) {
            activity.remainingEffort += preview.request.change.delta;
        }
    }
    // Work the subset deliberately leaves for later is reported as
    // unallocated; it is never silently counted as scheduled.
    std::map<std::string, core::Duration> scheduledEffort;
    for (const auto& session : candidate.sessions) {
        scheduledEffort[session.activityId] += session.effort;
    }
    for (const auto& activity : validationInput.activities) {
        const core::Duration left = activity.remainingEffort - scheduledEffort[activity.id];
        if (left > core::Duration::zero()) {
            candidate.unallocated.push_back(
                scheduling::UnallocatedActivity{activity.id, left, "not part of the selected changes"});
        }
    }
    if (preview.request.change.kind == scheduling::ChangeKind::NewCommitment &&
        preview.request.change.newInterval.has_value()) {
        scheduling::FixedEvent event;
        event.id = preview.request.change.entityId.empty() ? std::string("revised-plan-change")
                                                           : preview.request.change.entityId;
        event.title = "requested commitment";
        event.interval = *preview.request.change.newInterval;
        validationInput.fixedEvents.push_back(std::move(event));
    }
    const scheduling::ValidationReport validation = scheduling::validatePlan(validationInput, candidate);
    if (report != nullptr) {
        *report = validation;
    }
    if (validation.hasErrors()) {
        return core::Status{core::makeError(core::ErrorCode::Validation,
                                            "the selected subset is not a feasible plan; nothing was written",
                                            "revised plan")};
    }

    // Only the selected changes are written; the other sessions keep their
    // intervals and ids.
    for (const Write& write : writes) {
        const PlanRevisionChange& change = preview.changes[write.index];
        if (!write.replaced) {
            persistence::PlannedSessionRecord record;
            record.responsibilityId = change.session.activityId;
            record.startsAt = change.session.interval.begin();
            record.endsAt = change.session.interval.end();
            record.plannedMinutes = change.session.effort.isZero()
                                        ? minutesOf(change.session.interval)
                                        : static_cast<std::int64_t>(change.session.effort.minutes());
            const auto added = workspace.addPlannedSession(record);
            if (!added) {
                return added.error();
            }
            continue;
        }
        const auto stored = workspace.plannedSession(write.replaced->id);
        if (!stored) {
            return stored.error();
        }
        if (!stored.value()) {
            return core::Status{core::makeError(
                core::ErrorCode::NotFound, "the planned session in this change no longer exists", write.replaced->id)};
        }
        persistence::PlannedSessionRecord record = *stored.value();
        record.startsAt = change.session.interval.begin();
        record.endsAt = change.session.interval.end();
        record.plannedMinutes = change.session.effort.isZero()
                                    ? minutesOf(change.session.interval)
                                    : static_cast<std::int64_t>(change.session.effort.minutes());
        const auto updated = workspace.updatePlannedSession(record);
        if (!updated) {
            return updated;
        }
    }
    return {};
}

} // namespace equilorien::application
