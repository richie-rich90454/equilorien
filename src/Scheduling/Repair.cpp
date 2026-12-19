#include "Scheduling/Repair.h"

#include "Scheduling/Validator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::scheduling {

namespace {

using core::Duration;

Activity* findActivity(SchedulingInput& input, const std::string& id)
{
    for (auto& activity : input.activities) {
        if (activity.id == id) {
            return &activity;
        }
    }
    return nullptr;
}

double minutesBetween(core::Instant from, core::Instant to)
{
    return static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(to - from).count()) / 60.0;
}

bool sameInterval(const PlanSession& a, const PlanSession& b)
{
    return a.interval.begin() == b.interval.begin() && a.interval.end() == b.interval.end();
}

int statusRank(core::SolverStatus status)
{
    switch (status) {
    case core::SolverStatus::Infeasible: return 0;
    case core::SolverStatus::NoFeasibleWithinLimit: return 1;
    case core::SolverStatus::FeasibleHeuristic: return 2;
    case core::SolverStatus::FeasibleWithBound: return 3;
    case core::SolverStatus::ProvenOptimal: return 4;
    case core::SolverStatus::Cancelled: return 0;
    case core::SolverStatus::InvalidInput: return 0;
    case core::SolverStatus::Stale: return 0;
    }
    return 0;
}

Duration unallocatedEffort(const Plan& plan)
{
    Duration total;
    for (const auto& entry : plan.unallocated) {
        total += entry.remaining;
    }
    return total;
}

int countSwitches(const Plan& plan)
{
    std::map<std::string, std::vector<const PlanSession*>> byParticipant;
    for (const auto& session : plan.sessions) {
        for (const auto& participant : session.participantIds) {
            byParticipant[participant].push_back(&session);
        }
    }
    int total = 0;
    for (auto& entry : byParticipant) {
        auto& sessions = entry.second;
        std::sort(sessions.begin(), sessions.end(), [](const PlanSession* a, const PlanSession* b) {
            return a->interval.begin() < b->interval.begin();
        });
        for (std::size_t i = 1; i < sessions.size(); ++i) {
            if (sessions[i]->activityId != sessions[i - 1]->activityId) {
                ++total;
            }
        }
    }
    return total;
}

DisruptionMeasures measureDisruption(const Plan& incumbent,
                                     const Plan& candidate,
                                     const std::map<std::string, int>& previousMoveCounts)
{
    DisruptionMeasures measures;
    std::map<std::string, std::vector<const PlanSession*>> oldByActivity;
    std::map<std::string, std::vector<const PlanSession*>> newByActivity;
    for (const auto& session : incumbent.sessions) {
        oldByActivity[session.activityId].push_back(&session);
    }
    for (const auto& session : candidate.sessions) {
        newByActivity[session.activityId].push_back(&session);
    }

    std::set<std::string> activityIds;
    std::set<std::string> participants;
    std::set<std::string> repeated;
    for (const auto& entry : oldByActivity) {
        activityIds.insert(entry.first);
    }
    for (const auto& entry : newByActivity) {
        activityIds.insert(entry.first);
    }

    const auto collectParticipants = [&participants](const PlanSession& session) {
        participants.insert(session.participantIds.begin(), session.participantIds.end());
    };

    for (const auto& activityId : activityIds) {
        std::vector<const PlanSession*> oldSessions;
        std::vector<const PlanSession*> newSessions;
        const auto oldIt = oldByActivity.find(activityId);
        if (oldIt != oldByActivity.end()) {
            oldSessions = oldIt->second;
        }
        const auto newIt = newByActivity.find(activityId);
        if (newIt != newByActivity.end()) {
            newSessions = newIt->second;
        }
        const auto byBegin = [](const PlanSession* a, const PlanSession* b) {
            return a->interval.begin() < b->interval.begin();
        };
        std::sort(oldSessions.begin(), oldSessions.end(), byBegin);
        std::sort(newSessions.begin(), newSessions.end(), byBegin);

        bool moved = false;
        const std::size_t matched = std::min(oldSessions.size(), newSessions.size());
        for (std::size_t i = 0; i < matched; ++i) {
            const PlanSession& before = *oldSessions[i];
            const PlanSession& after = *newSessions[i];
            if (sameInterval(before, after)) {
                continue;
            }
            ++measures.movedEntries;
            moved = true;
            const double shift = std::max(std::fabs(minutesBetween(before.interval.begin(), after.interval.begin())),
                                          std::fabs(minutesBetween(before.interval.end(), after.interval.end())));
            measures.totalMinutesMoved += Duration::fromMinutes(shift);
            collectParticipants(before);
            collectParticipants(after);
        }
        for (std::size_t i = matched; i < oldSessions.size(); ++i) {
            ++measures.movedEntries;
            moved = true;
            measures.totalMinutesMoved += oldSessions[i]->effort;
            collectParticipants(*oldSessions[i]);
        }
        for (std::size_t i = matched; i < newSessions.size(); ++i) {
            ++measures.movedEntries;
            moved = true;
            measures.totalMinutesMoved += newSessions[i]->effort;
            collectParticipants(*newSessions[i]);
        }
        if (oldSessions.size() != newSessions.size()) {
            ++measures.brokenContinuity;
        }
        if (moved) {
            const auto previous = previousMoveCounts.find(activityId);
            if (previous != previousMoveCounts.end() && previous->second >= 1) {
                repeated.insert(activityId);
            }
        }
    }

    measures.affectedParticipants.assign(participants.begin(), participants.end());
    measures.repeatedlyMovedResponsibilities.assign(repeated.begin(), repeated.end());
    measures.addedSwitches = std::max(0, countSwitches(candidate) - countSwitches(incumbent));
    return measures;
}

core::Result<SchedulingInput> applyChanges(const SchedulingInput& base,
                                           const std::vector<ScheduleChange>& changes,
                                           std::set<std::string>& affected,
                                           std::set<std::string>& cancelled)
{
    using core::ErrorCode;
    using core::makeError;

    SchedulingInput updated = base;
    for (const auto& change : changes) {
        switch (change.kind) {
        case ChangeKind::Overrun: {
            Activity* activity = findActivity(updated, change.entityId);
            if (!activity) {
                return makeError(ErrorCode::NotFound, "unknown activity '" + change.entityId + "'", "repair");
            }
            activity->remainingEffort += change.delta;
            affected.insert(change.entityId);
            break;
        }
        case ChangeKind::EarlyCompletion: {
            Activity* activity = findActivity(updated, change.entityId);
            if (!activity) {
                return makeError(ErrorCode::NotFound, "unknown activity '" + change.entityId + "'", "repair");
            }
            const Duration next = activity->remainingEffort - change.delta;
            activity->remainingEffort = next.isNegative() ? Duration::zero() : next;
            affected.insert(change.entityId);
            break;
        }
        case ChangeKind::Cancellation: {
            Activity* activity = findActivity(updated, change.entityId);
            if (!activity) {
                return makeError(ErrorCode::NotFound, "unknown activity '" + change.entityId + "'", "repair");
            }
            activity->remainingEffort = Duration::zero();
            updated.lockedEntries.erase(
                std::remove_if(updated.lockedEntries.begin(), updated.lockedEntries.end(),
                               [&change](const LockedEntry& entry) { return entry.activityId == change.entityId; }),
                updated.lockedEntries.end());
            cancelled.insert(change.entityId);
            affected.insert(change.entityId);
            break;
        }
        case ChangeKind::MovedDeadline: {
            Activity* activity = findActivity(updated, change.entityId);
            if (!activity) {
                return makeError(ErrorCode::NotFound, "unknown activity '" + change.entityId + "'", "repair");
            }
            if (!change.newDeadline) {
                return makeError(ErrorCode::InvalidArgument,
                                 "a moved deadline change requires newDeadline",
                                 "repair");
            }
            activity->deadline = change.newDeadline;
            affected.insert(change.entityId);
            break;
        }
        case ChangeKind::NewCommitment: {
            if (!change.newInterval) {
                return makeError(ErrorCode::InvalidArgument,
                                 "a new commitment change requires newInterval",
                                 "repair");
            }
            FixedEvent event;
            event.id = change.entityId;
            event.title = change.note.empty() ? "changed commitment" : change.note;
            event.interval = *change.newInterval;
            event.participantIds = change.participantIds;
            event.externallyConfirmed = true;
            updated.fixedEvents.push_back(std::move(event));
            affected.insert(change.entityId);
            break;
        }
        }
    }
    return updated;
}

struct FrozenBuild {
    SchedulingInput local;
    std::vector<PlanSession> frozen;
    bool frozeAffected{false};
};

FrozenBuild freezeSessions(const SchedulingInput& updated,
                           const Plan& incumbent,
                           const FreezePolicy& policy,
                           const std::set<std::string>& affected,
                           const std::set<std::string>& cancelled,
                           bool restrictToUnaffected)
{
    FrozenBuild build;
    build.local = updated;
    if (!policy.freezeUntil) {
        return build;
    }
    for (const auto& session : incumbent.sessions) {
        if (cancelled.count(session.activityId) != 0) {
            continue;
        }
        if (session.interval.begin() >= *policy.freezeUntil) {
            continue;
        }
        const bool isAffected = affected.count(session.activityId) != 0;
        if (restrictToUnaffected && isAffected) {
            continue;
        }
        if (isAffected) {
            build.frozeAffected = true;
        }
        LockedEntry entry;
        entry.id = "frozen:" + session.id;
        entry.activityId = session.activityId;
        entry.interval = session.interval;
        entry.participantIds = session.participantIds;
        entry.resourceIds = session.resourceIds;
        entry.absoluteLock = false;
        build.local.lockedEntries.push_back(std::move(entry));
        build.frozen.push_back(session);
    }
    return build;
}

struct Attempt {
    bool scheduled{false};
    bool proposed{false};
    bool frozeAffected{false};
    Plan plan;
    ValidationReport report;
    DisruptionMeasures disruption;
    double incumbentCost{0.0};
    double repairedCost{0.0};
    std::string reason;
};

Attempt evaluate(const RepairRequest& request,
                 const SchedulingInput& updated,
                 const ValidationReport& incumbentReport,
                 const std::set<std::string>& affected,
                 const std::set<std::string>& cancelled,
                 const FreezePolicy& policy,
                 bool restrictToUnaffected)
{
    Attempt attempt;
    const FrozenBuild build = freezeSessions(updated, request.incumbent, policy, affected, cancelled,
                                             restrictToUnaffected);
    attempt.frozeAffected = build.frozeAffected;

    auto local = buildSchedule(build.local);
    if (!local) {
        attempt.reason = local.error().describe();
        return attempt;
    }
    attempt.scheduled = true;

    Plan candidate;
    candidate.sessions = build.frozen;
    candidate.sessions.insert(candidate.sessions.end(), local.value().sessions.begin(), local.value().sessions.end());
    std::sort(candidate.sessions.begin(), candidate.sessions.end(), [](const PlanSession& a, const PlanSession& b) {
        if (a.interval.begin() != b.interval.begin()) {
            return a.interval.begin() < b.interval.begin();
        }
        return a.id < b.id;
    });
    std::map<std::string, int> counters;
    for (auto& session : candidate.sessions) {
        session.id = session.activityId + "#" + std::to_string(counters[session.activityId]++);
    }
    candidate.unallocated = local.value().unallocated;
    candidate.status = local.value().status;
    candidate.softCost = evaluatePlanCost(updated, candidate);

    attempt.plan = std::move(candidate);
    attempt.report = validatePlan(updated, attempt.plan);
    attempt.disruption = measureDisruption(request.incumbent, attempt.plan, request.previousMoveCounts);
    attempt.incumbentCost = evaluatePlanCost(updated, request.incumbent);
    attempt.repairedCost = attempt.plan.softCost;

    if (attempt.report.hasErrors()) {
        attempt.reason = "repaired candidate has validation errors";
        return attempt;
    }
    if (incumbentReport.hasErrors()) {
        attempt.proposed = true;
        attempt.reason = "incumbent no longer valid after change";
        return attempt;
    }
    if (statusRank(attempt.plan.status) > statusRank(request.incumbent.status)) {
        attempt.proposed = true;
        attempt.reason = "solver status improved";
        return attempt;
    }
    if (attempt.plan.unallocated.empty() && !request.incumbent.unallocated.empty()) {
        attempt.proposed = true;
        attempt.reason = "all activities allocated";
        return attempt;
    }
    const Duration candidateUnallocated = unallocatedEffort(attempt.plan);
    const Duration incumbentUnallocated = unallocatedEffort(request.incumbent);
    if (candidateUnallocated < incumbentUnallocated) {
        attempt.proposed = true;
        attempt.reason = "less work left unallocated";
        return attempt;
    }

    const double stability = policy.softStability
        ? attempt.disruption.totalMinutesMoved.minutes() * request.stabilityPenaltyPerMinute
        : 0.0;
    if (attempt.repairedCost + stability + request.materialityThreshold <= attempt.incumbentCost) {
        attempt.proposed = true;
        attempt.reason = "material cost improvement";
        return attempt;
    }

    attempt.reason = "no material benefit over the incumbent";
    return attempt;
}

RepairResult toResult(const Attempt& attempt, const Plan& incumbent, const SchedulingInput& updated)
{
    RepairResult result;
    result.proposed = attempt.proposed;
    result.plan = attempt.proposed ? attempt.plan : incumbent;
    result.input = updated;
    result.disruption = attempt.disruption;
    result.incumbentCost = attempt.incumbentCost;
    result.repairedCost = attempt.repairedCost;
    result.reason = attempt.reason;
    return result;
}

} // namespace

core::Result<RepairResult> repairPlan(const RepairRequest& request)
{
    std::set<std::string> affected;
    std::set<std::string> cancelled;
    auto updatedResult = applyChanges(request.input, request.changes, affected, cancelled);
    if (!updatedResult) {
        return updatedResult.error();
    }
    SchedulingInput updated = updatedResult.take();

    for (const auto& change : request.changes) {
        if (change.kind != ChangeKind::NewCommitment || !change.newInterval) {
            continue;
        }
        for (const auto& session : request.incumbent.sessions) {
            if (session.interval.overlaps(*change.newInterval)) {
                affected.insert(session.activityId);
            }
        }
    }

    const ValidationReport incumbentReport = validatePlan(updated, request.incumbent);

    const Attempt local = evaluate(request, updated, incumbentReport, affected, cancelled, request.freeze, false);
    if (!local.scheduled) {
        return core::makeError(core::ErrorCode::InvalidArgument, local.reason, "repair");
    }
    if (local.proposed) {
        return toResult(local, request.incumbent, updated);
    }
    if (local.frozeAffected) {
        const Attempt expanded = evaluate(request, updated, incumbentReport, affected, cancelled, request.freeze, true);
        if (expanded.scheduled && expanded.proposed) {
            return toResult(expanded, request.incumbent, updated);
        }
        if (expanded.scheduled && expanded.repairedCost < local.repairedCost) {
            return toResult(expanded, request.incumbent, updated);
        }
    }
    return toResult(local, request.incumbent, updated);
}

} // namespace equilorien::scheduling
