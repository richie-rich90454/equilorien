#include "Scheduling/Scheduler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::scheduling {

namespace {

using core::Duration;

Instant later(Instant a, Instant b) { return a < b ? b : a; }

Instant earlier(Instant a, Instant b) { return a < b ? a : b; }

double minutesBetween(Instant from, Instant to)
{
    return static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(to - from).count()) / 60.0;
}

struct PlacementContext {
    explicit PlacementContext(const SchedulingInput& schedulingInput) : input(schedulingInput) {}

    const SchedulingInput& input;
    TimeWindowSet free;
    TimeWindowSet hardProtected;
    std::map<std::string, std::vector<Interval>> participantBusy;
    std::map<std::string, std::vector<Interval>> resourceBusy;
    std::map<std::string, TimeWindowSet> resourceAvailability;
    std::map<std::string, const Resource*> resources;
};

// Chooses the next session length: at most the maximum, and never leaves a
// remainder smaller than the minimum unless that remainder is the whole work.
// A preferred length (PLAN 22) shortens a session when it is within bounds.
Duration chooseSessionLength(const Activity& activity, Duration remaining)
{
    if (activity.contiguousOnly || activity.maxSessionLength.isZero() || activity.maxSessionLength >= remaining) {
        Duration length = remaining;
        const Duration preferred = activity.shape.preferredLength;
        if (preferred > Duration::zero() && preferred < length) {
            length = std::max(preferred, std::min(activity.minSessionLength, remaining));
        }
        return length;
    }
    Duration length = activity.maxSessionLength;
    const Duration preferred = activity.shape.preferredLength;
    if (preferred > Duration::zero() && preferred < length) {
        length = std::max(preferred, std::min(activity.minSessionLength, remaining));
    }
    const Duration leftover = remaining - length;
    if (leftover > Duration::zero() && leftover < activity.minSessionLength && remaining > activity.minSessionLength) {
        length = remaining - activity.minSessionLength;
    }
    return length > Duration::zero() ? length : remaining;
}

std::optional<Interval> findSlot(PlacementContext& context, const Activity& activity, Duration length,
                                 Instant notBefore, Instant notAfter)
{
    if (length <= Duration::zero()) {
        return Interval(notBefore, notBefore);
    }
    const Duration before = activity.setupBuffer + activity.travelBuffer;
    const Duration after = activity.transitionBuffer;

    for (const auto& window : context.free.intervals()) {
        Instant start = later(window.begin(), notBefore);
        while (true) {
            if (start + length.value() > window.end() || start + length.value() > notAfter) {
                break;
            }
            const Interval candidate(start, start + length.value());
            const Interval reserved(start - before.value(), start + length.value() + after.value());

            std::optional<Interval> blocker;
            for (const auto& participant : activity.participantIds) {
                const auto it = context.participantBusy.find(participant);
                if (it == context.participantBusy.end()) {
                    continue;
                }
                for (const auto& busy : it->second) {
                    if (busy.overlaps(reserved)) {
                        blocker = busy;
                        break;
                    }
                }
                if (blocker) {
                    break;
                }
            }
            if (!blocker) {
                for (const auto& protectedWindow : context.hardProtected.intervals()) {
                    if (protectedWindow.overlaps(reserved)) {
                        blocker = protectedWindow;
                        break;
                    }
                }
            }
            if (blocker) {
                const Instant next = blocker->end() + before.value();
                if (next <= start) {
                    break;
                }
                start = next;
                continue;
            }

            bool retry = false;
            Instant retryAt = start;
            for (const auto& resourceId : activity.requiredResourceIds) {
                const auto resourceIt = context.resources.find(resourceId);
                if (resourceIt == context.resources.end()) {
                    continue;
                }
                const Resource& resource = *resourceIt->second;

                const auto availabilityIt = context.resourceAvailability.find(resourceId);
                if (availabilityIt != context.resourceAvailability.end() &&
                    !availabilityIt->second.contains(candidate)) {
                    const auto fit = availabilityIt->second.earliestFit(length, start);
                    if (!fit) {
                        retry = true;
                        retryAt = window.end();
                        break;
                    }
                    if (*fit > start) {
                        retry = true;
                        retryAt = *fit;
                    }
                }

                int overlapping = 0;
                Instant blockerEnd = start;
                const auto busyIt = context.resourceBusy.find(resourceId);
                if (busyIt != context.resourceBusy.end()) {
                    for (const auto& busy : busyIt->second) {
                        if (busy.overlaps(candidate)) {
                            ++overlapping;
                            blockerEnd = later(blockerEnd, busy.end());
                        }
                    }
                }
                if (overlapping >= resource.capacity) {
                    retry = true;
                    retryAt = later(retryAt, blockerEnd);
                }
            }
            if (retry) {
                if (retryAt <= start) {
                    break;
                }
                start = retryAt;
                continue;
            }
            return candidate;
        }
    }
    return std::nullopt;
}

// A proof that the activity cannot fit even in an otherwise empty schedule.
bool provenInfeasible(const TimeWindowSet& free, const Activity& activity, Duration remaining, Instant earliest,
                      Instant horizonEnd)
{
    if (remaining <= Duration::zero()) {
        return false;
    }
    const Instant limit = earlier(activity.deadline.value_or(horizonEnd), horizonEnd);
    if (limit <= earliest) {
        return true;
    }
    const TimeWindowSet window = free.clippedTo(Interval(earliest, limit));
    if (activity.contiguousOnly) {
        Duration longest;
        for (const auto& interval : window.intervals()) {
            longest = interval.duration() > longest ? interval.duration() : longest;
        }
        return longest < remaining;
    }
    return window.totalDuration() < remaining;
}

} // namespace

core::Result<std::vector<std::string>> topologicalOrder(const std::vector<Activity>& activities,
                                                        const std::vector<ActivityDependency>& dependencies)
{
    const std::size_t count = activities.size();
    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < count; ++i) {
        if (!index.emplace(activities[i].id, i).second) {
            return core::makeError(core::ErrorCode::InvalidArgument, "duplicate activity id '" + activities[i].id + "'",
                                   "scheduling");
        }
    }

    std::vector<std::size_t> indegree(count, 0);
    std::vector<std::vector<std::size_t>> adjacency(count);
    for (const auto& dependency : dependencies) {
        const auto from = index.find(dependency.prerequisiteId);
        const auto to = index.find(dependency.dependentId);
        if (from == index.end() || to == index.end()) {
            const std::string& missing = from == index.end() ? dependency.prerequisiteId : dependency.dependentId;
            return core::makeError(core::ErrorCode::NotFound,
                                   "dependency references unknown activity '" + missing + "'", "scheduling");
        }
        adjacency[from->second].push_back(to->second);
        ++indegree[to->second];
    }

    std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
    for (std::size_t i = 0; i < count; ++i) {
        if (indegree[i] == 0) {
            ready.push(i);
        }
    }

    std::vector<std::string> order;
    order.reserve(count);
    while (!ready.empty()) {
        const std::size_t current = ready.top();
        ready.pop();
        order.push_back(activities[current].id);
        for (const std::size_t next : adjacency[current]) {
            if (--indegree[next] == 0) {
                ready.push(next);
            }
        }
    }
    if (order.size() != count) {
        return core::makeError(core::ErrorCode::Conflict, "dependency cycle detected among activities", "scheduling");
    }
    return order;
}

TimeWindowSet freeWindows(const SchedulingInput& input)
{
    TimeWindowSet availability({input.horizon});
    if (!input.availabilityWindows.empty()) {
        availability = TimeWindowSet(input.availabilityWindows).clippedTo(input.horizon);
    }

    std::vector<Interval> busy;
    busy.reserve(input.fixedEvents.size() + input.lockedEntries.size() + input.protectedWindows.size());
    for (const auto& event : input.fixedEvents) {
        busy.push_back(event.interval);
    }
    for (const auto& locked : input.lockedEntries) {
        busy.push_back(locked.interval);
    }
    for (const auto& protectedWindow : input.protectedWindows) {
        if (protectedWindow.hard) {
            busy.push_back(protectedWindow.interval);
        }
    }
    return computeFreeWindows(availability, busy, input.minimumWindowLength);
}

core::Result<Plan> buildScheduleImpl(const SchedulingInput& input, const SolverBudget* budget,
                                     std::optional<std::uint64_t> currentRevision)
{
    if (currentRevision && *currentRevision != input.sourceRevision) {
        Plan stale;
        stale.context = input.context;
        stale.sourceRevision = input.sourceRevision;
        stale.status = core::SolverStatus::Stale;
        stale.explanation = "The result was computed for source revision " + std::to_string(input.sourceRevision) +
                            " but revision " + std::to_string(*currentRevision) + " is current.";
        return stale;
    }
    if (budget != nullptr && budget->cancelled()) {
        Plan cancelled;
        cancelled.context = input.context;
        cancelled.sourceRevision = input.sourceRevision;
        cancelled.status = core::SolverStatus::Cancelled;
        cancelled.explanation = "The planning run was cancelled before it started.";
        return cancelled;
    }
    if (input.horizon.isUnbounded() || input.horizon.isEmpty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "scheduling horizon must be a bounded interval",
                               "scheduling");
    }

    for (const auto& constraint : input.constraints) {
        if (constraint.strength != ConstraintStrength::Hard || constraint.behavior != UnsatisfiedBehavior::Reject) {
            continue;
        }
        if (constraint.kind == ConstraintKind::Custom || constraint.kind == ConstraintKind::ParticipantAvailability) {
            return core::makeError(core::ErrorCode::Unsupported,
                                   std::string("hard constraint '") + constraint.id + "' of kind '" +
                                       toString(constraint.kind) + "' cannot be enforced by the constructive scheduler",
                                   "scheduling");
        }
    }

    auto order = topologicalOrder(input.activities, input.dependencies);
    if (!order) {
        return order.error();
    }

    PlacementContext context(input);
    context.free = freeWindows(input);
    for (const auto& protectedWindow : input.protectedWindows) {
        if (protectedWindow.hard) {
            context.hardProtected.add(protectedWindow.interval);
        }
    }
    for (const auto& resource : input.resources) {
        if (!context.resources.emplace(resource.id, &resource).second) {
            return core::makeError(core::ErrorCode::InvalidArgument, "duplicate resource id '" + resource.id + "'",
                                   "scheduling");
        }
        if (!resource.availability.empty()) {
            context.resourceAvailability.emplace(resource.id, TimeWindowSet(resource.availability));
        }
    }

    std::map<std::string, const Activity*> activities;
    for (const auto& activity : input.activities) {
        activities.emplace(activity.id, &activity);
        for (const auto& resourceId : activity.requiredResourceIds) {
            if (context.resources.find(resourceId) == context.resources.end()) {
                return core::makeError(core::ErrorCode::NotFound,
                                       "activity '" + activity.id + "' requires unknown resource '" + resourceId + "'",
                                       "scheduling");
            }
        }
    }

    for (const auto& event : input.fixedEvents) {
        for (const auto& participant : event.participantIds) {
            context.participantBusy[participant].push_back(event.interval);
        }
    }
    for (const auto& locked : input.lockedEntries) {
        for (const auto& participant : locked.participantIds) {
            context.participantBusy[participant].push_back(locked.interval);
        }
        for (const auto& resourceId : locked.resourceIds) {
            context.resourceBusy[resourceId].push_back(locked.interval);
        }
    }

    std::map<std::string, Duration> lockedEffort;
    std::map<std::string, Instant> activityEnd;
    std::map<std::string, Instant> activityStart;
    // Sessions already placed per activity and UTC day (PLAN 22).
    std::map<std::string, std::map<std::int64_t, int>> sessionsPerDay;
    for (const auto& locked : input.lockedEntries) {
        if (locked.activityId.empty()) {
            continue;
        }
        lockedEffort[locked.activityId] += locked.interval.duration();
        activityEnd[locked.activityId] = later(activityEnd[locked.activityId], locked.interval.end());
        const auto startIt = activityStart.find(locked.activityId);
        if (startIt == activityStart.end()) {
            activityStart[locked.activityId] = locked.interval.begin();
        } else {
            startIt->second = earlier(startIt->second, locked.interval.begin());
        }
    }

    Plan plan;
    plan.context = input.context;
    plan.sourceRevision = input.sourceRevision;
    std::set<std::string> incomplete;
    std::map<std::string, Duration> remainingAfter;

    bool cancelledByToken = false;
    bool outOfTime = false;
    std::size_t position = 0;
    const std::vector<std::string>& activityOrder = order.value();
    if (budget != nullptr) {
        budget->report(SolverProgress{"construct", 0, static_cast<int>(activityOrder.size()), 0.0, false});
    }
    for (; position < activityOrder.size(); ++position) {
        if (budget != nullptr) {
            if (budget->cancelled()) {
                cancelledByToken = true;
                break;
            }
            const core::Instant now(
                std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()));
            if (budget->expiredAt(now)) {
                outOfTime = true;
                break;
            }
        }
        const std::string& activityId = activityOrder[position];
        const Activity& activity = *activities.at(activityId);

        Duration remaining = activity.remainingEffort;
        const auto lockedIt = lockedEffort.find(activityId);
        if (lockedIt != lockedEffort.end()) {
            remaining = remaining - lockedIt->second;
        }
        if (remaining.isNegative()) {
            remaining = Duration::zero();
        }

        bool blockedByPrerequisite = false;
        Instant earliestBound = activity.earliestStart.value_or(input.horizon.begin());
        std::string blockingPrerequisite;
        for (const auto& dependency : input.dependencies) {
            if (dependency.dependentId != activityId) {
                continue;
            }
            const auto endIt = activityEnd.find(dependency.prerequisiteId);
            const bool scheduled =
                endIt != activityEnd.end() || remainingAfter[dependency.prerequisiteId] <= Duration::zero();
            if (dependency.hard && incomplete.count(dependency.prerequisiteId) != 0) {
                blockedByPrerequisite = true;
                blockingPrerequisite = dependency.prerequisiteId;
                break;
            }
            if (!dependency.hard || !scheduled) {
                continue;
            }
            Instant bound = input.horizon.begin();
            if (dependency.kind == DependencyKind::FinishToStart) {
                bound = endIt != activityEnd.end() ? endIt->second : input.horizon.begin();
            } else {
                const auto startIt = activityStart.find(dependency.prerequisiteId);
                bound = startIt != activityStart.end() ? startIt->second : input.horizon.begin();
            }
            earliestBound = later(earliestBound, bound + dependency.minimumLag.value());
        }

        if (blockedByPrerequisite) {
            incomplete.insert(activityId);
            remainingAfter[activityId] = remaining;
            plan.unallocated.push_back(UnallocatedActivity{
                activityId, remaining, "hard prerequisite '" + blockingPrerequisite + "' incomplete"});
            continue;
        }

        const Instant notAfter = earlier(activity.deadline.value_or(input.horizon.end()), input.horizon.end());
        std::size_t sessionIndex = 0;
        while (remaining > Duration::zero()) {
            Duration length = chooseSessionLength(activity, remaining);
            auto slot = findSlot(context, activity, length, earliestBound, notAfter);
            if (!slot && !activity.contiguousOnly) {
                const Duration fallback = std::min(remaining, activity.minSessionLength);
                if (fallback > Duration::zero() && fallback < length) {
                    length = fallback;
                    slot = findSlot(context, activity, length, earliestBound, notAfter);
                }
            }
            if (!slot) {
                break;
            }

            PlanSession session;
            session.id = activity.id + "#" + std::to_string(sessionIndex++);
            session.activityId = activity.id;
            session.interval = *slot;
            session.resourceIds = activity.requiredResourceIds;
            session.participantIds = activity.participantIds;
            session.effort = slot->duration();
            plan.sessions.push_back(session);

            const Duration before = activity.setupBuffer + activity.travelBuffer;
            const Interval reserved(slot->begin() - before.value(), slot->end() + activity.transitionBuffer.value());
            for (const auto& participant : activity.participantIds) {
                context.participantBusy[participant].push_back(reserved);
            }
            for (const auto& resourceId : activity.requiredResourceIds) {
                context.resourceBusy[resourceId].push_back(*slot);
            }

            activityEnd[activity.id] = later(activityEnd[activity.id], slot->end());
            const auto startIt = activityStart.find(activity.id);
            if (startIt == activityStart.end()) {
                activityStart[activity.id] = slot->begin();
            } else {
                startIt->second = earlier(startIt->second, slot->begin());
            }

            remaining -= session.effort;
            // Spacing between sessions of the same activity (PLAN 22).
            earliestBound = later(earliestBound, slot->end() + activity.shape.minimumGap.value());
            if (activity.shape.maximumSessionsPerDay > 0) {
                const std::int64_t day = core::floorDiv(slot->begin().time_since_epoch().count(), 86400);
                const int placed = ++sessionsPerDay[activity.id][day];
                if (placed >= activity.shape.maximumSessionsPerDay) {
                    earliestBound = later(earliestBound, Instant(std::chrono::seconds((day + 1) * 86400)));
                }
            }
            if (activity.contiguousOnly) {
                break;
            }
        }

        remainingAfter[activity.id] = remaining;
        if (remaining > Duration::zero()) {
            incomplete.insert(activityId);
            std::string reason = "no feasible window";
            if (activity.deadline && *activity.deadline <= earliestBound) {
                reason = "deadline before earliest start";
            }
            plan.unallocated.push_back(UnallocatedActivity{activityId, remaining, reason});
        }
    }

    if (cancelledByToken || outOfTime) {
        for (; position < activityOrder.size(); ++position) {
            const Activity& activity = *activities.at(activityOrder[position]);
            Duration remaining = activity.remainingEffort;
            const auto lockedIt = lockedEffort.find(activity.id);
            if (lockedIt != lockedEffort.end()) {
                remaining = remaining - lockedIt->second;
            }
            if (remaining.isNegative()) {
                remaining = Duration::zero();
            }
            remainingAfter[activity.id] = remaining;
            if (remaining > Duration::zero()) {
                plan.unallocated.push_back(UnallocatedActivity{
                    activity.id, remaining, cancelledByToken ? "solver cancelled" : "solver budget expired"});
            }
        }
    }

    bool anyProven = false;
    bool anyUnallocated = false;
    for (const auto& unallocated : plan.unallocated) {
        anyUnallocated = true;
        const Activity& activity = *activities.at(unallocated.activityId);
        Instant earliest = activity.earliestStart.value_or(input.horizon.begin());
        if (provenInfeasible(context.free, activity, unallocated.remaining, earliest, input.horizon.end())) {
            anyProven = true;
        }
    }

    if (cancelledByToken) {
        plan.status = core::SolverStatus::Cancelled;
        plan.explanation = "Cancelled during construction. The best partial candidate is retained.";
    } else if (outOfTime) {
        plan.status =
            plan.sessions.empty() ? core::SolverStatus::NoFeasibleWithinLimit : core::SolverStatus::FeasibleWithBound;
        plan.explanation = "The solver deadline expired. The best partial candidate is retained and is "
                           "not proven optimal.";
    } else if (!anyUnallocated) {
        plan.status = core::SolverStatus::FeasibleHeuristic;
    } else {
        plan.status = anyProven ? core::SolverStatus::Infeasible : core::SolverStatus::NoFeasibleWithinLimit;
    }

    const PlanObjective evaluated = evaluatePlanObjective(input, plan);
    plan.objective = evaluated.result;
    plan.unsatisfiedSoft = evaluated.violations;
    plan.softCost = evaluated.result.value;
    plan.assumptions.push_back("Availability is taken only from the provided windows; unknown is not free.");
    plan.assumptions.push_back("Fixed events, locked entries and hard protected windows are excluded from free time.");
    if (!input.constraints.empty()) {
        plan.assumptions.push_back("Soft constraints contribute only when their penalty is defined.");
    }
    const bool hasSessionShape = std::any_of(input.activities.begin(), input.activities.end(),
                                             [](const Activity& activity) { return !activity.shape.isDefault(); });
    if (hasSessionShape) {
        plan.assumptions.push_back(
            "Preparation timing costs are the declared session-shape values, not laws of learning.");
    }
    if (budget != nullptr) {
        budget->report(SolverProgress{"construct", static_cast<int>(position), static_cast<int>(activityOrder.size()),
                                      plan.softCost, true});
    }
    return plan;
}

core::Result<Plan> buildSchedule(const SchedulingInput& input)
{
    return buildScheduleImpl(input, nullptr, std::nullopt);
}

core::Result<Plan> buildSchedule(const SchedulingInput& input, const SolverBudget& budget,
                                 std::optional<std::uint64_t> currentRevision)
{
    return buildScheduleImpl(input, &budget, currentRevision);
}

double evaluatePlanCost(const SchedulingInput& input, const Plan& plan)
{
    return evaluatePlanObjective(input, plan).result.value;
}

PlanObjective evaluatePlanObjective(const SchedulingInput& input, const Plan& plan)
{
    PlanObjective outcome;
    outcome.result.name = "soft-cost";
    double cost = 0.0;

    const auto activityById = [&input](const std::string& id) -> const Activity* {
        for (const auto& activity : input.activities) {
            if (activity.id == id) {
                return &activity;
            }
        }
        return nullptr;
    };
    const auto protectedById = [&input](const std::string& id) -> const ProtectedWindow* {
        for (const auto& window : input.protectedWindows) {
            if (window.id == id) {
                return &window;
            }
        }
        return nullptr;
    };
    const auto lastEnd = [&input, &plan](const std::string& activityId) -> std::optional<Instant> {
        std::optional<Instant> end;
        for (const auto& session : plan.sessions) {
            if (session.activityId == activityId && (!end || session.interval.end() > *end)) {
                end = session.interval.end();
            }
        }
        for (const auto& locked : input.lockedEntries) {
            if (locked.activityId == activityId && (!end || locked.interval.end() > *end)) {
                end = locked.interval.end();
            }
        }
        return end;
    };

    for (const auto& constraint : input.constraints) {
        if (constraint.strength != ConstraintStrength::Soft) {
            continue;
        }
        const double penalty = constraint.penalty > 0.0 ? constraint.penalty : 1.0;
        switch (constraint.kind) {
        case ConstraintKind::Deadline: {
            for (const auto& entity : constraint.affectedEntityIds) {
                const Activity* activity = activityById(entity);
                if (!activity || !activity->deadline) {
                    continue;
                }
                const auto end = lastEnd(entity);
                if (end && *end > *activity->deadline) {
                    const double minutes = minutesBetween(*activity->deadline, *end);
                    cost += minutes * penalty;
                    outcome.violations.push_back(SoftConstraintViolation{constraint.id, entity, minutes * penalty,
                                                                         "activity '" + entity + "' ends " +
                                                                             std::to_string(static_cast<int>(minutes)) +
                                                                             " minutes after its soft deadline"});
                }
            }
            break;
        }
        case ConstraintKind::ProtectedTime: {
            for (const auto& entity : constraint.affectedEntityIds) {
                const ProtectedWindow* window = protectedById(entity);
                if (!window) {
                    continue;
                }
                for (const auto& session : plan.sessions) {
                    if (const auto overlap = session.interval.intersection(window->interval)) {
                        const double minutes = static_cast<double>(overlap->duration().seconds()) / 60.0;
                        cost += minutes * penalty;
                        outcome.violations.push_back(SoftConstraintViolation{
                            constraint.id, session.id, minutes * penalty,
                            "session '" + session.id + "' overlaps soft protected window '" + window->id + "'"});
                    }
                }
            }
            break;
        }
        case ConstraintKind::MaxSessionLength: {
            double maxMinutes = 0.0;
            const auto parameter = constraint.parameters.find("maxMinutes");
            if (parameter != constraint.parameters.end()) {
                try {
                    maxMinutes = std::stod(parameter->second);
                } catch (...) {
                    maxMinutes = 0.0;
                }
            }
            for (const auto& entity : constraint.affectedEntityIds) {
                const Activity* activity = activityById(entity);
                if (!activity) {
                    continue;
                }
                if (maxMinutes <= 0.0) {
                    maxMinutes = activity->maxSessionLength.minutes();
                }
                if (maxMinutes <= 0.0) {
                    continue;
                }
                for (const auto& session : plan.sessions) {
                    if (session.activityId != entity) {
                        continue;
                    }
                    const double excess = session.effort.minutes() - maxMinutes;
                    if (excess > 0.0) {
                        cost += excess * penalty;
                        outcome.violations.push_back(
                            SoftConstraintViolation{constraint.id, session.id, excess * penalty,
                                                    "session '" + session.id + "' exceeds the soft maximum by " +
                                                        std::to_string(static_cast<int>(excess)) + " minutes"});
                    }
                }
            }
            break;
        }
        case ConstraintKind::Custom: {
            const auto start = constraint.parameters.find("windowStartEpochSeconds");
            const auto end = constraint.parameters.find("windowEndEpochSeconds");
            if (start == constraint.parameters.end() || end == constraint.parameters.end()) {
                break;
            }
            try {
                const Interval window(Instant(std::chrono::seconds(std::stoll(start->second))),
                                      Instant(std::chrono::seconds(std::stoll(end->second))));
                for (const auto& session : plan.sessions) {
                    if (const auto overlap = session.interval.intersection(window)) {
                        const double minutes = static_cast<double>(overlap->duration().seconds()) / 60.0;
                        cost += minutes * penalty;
                        outcome.violations.push_back(
                            SoftConstraintViolation{constraint.id, session.id, minutes * penalty,
                                                    "session '" + session.id + "' overlaps the custom soft window"});
                    }
                }
            } catch (...) {
                break;
            }
            break;
        }
        default: break;
        }
    }
    // Preparation timing (PLAN 22): per-session switching cost and retention at
    // the deadline. Both are minutes-equivalent and only apply to activities
    // that declared a non-default shape.
    for (const auto& activity : input.activities) {
        const SessionShape& shape = activity.shape;
        if (shape.isDefault()) {
            continue;
        }
        int sessionCount = 0;
        for (const auto& session : plan.sessions) {
            if (session.activityId == activity.id) {
                ++sessionCount;
            }
        }
        for (const auto& locked : input.lockedEntries) {
            if (locked.activityId == activity.id) {
                ++sessionCount;
            }
        }
        if (sessionCount > 1 && shape.switchingPenaltyMinutes > 0.0) {
            const double penalty = static_cast<double>(sessionCount - 1) * shape.switchingPenaltyMinutes;
            cost += penalty;
            outcome.violations.push_back(
                SoftConstraintViolation{"session-shape", activity.id, penalty,
                                        "activity '" + activity.id + "' is split into " + std::to_string(sessionCount) +
                                            " sessions; each extra session pays the declared switching cost"});
        }
        if (shape.retentionHalfLifeHours > 0.0 && activity.deadline) {
            const auto end = lastEnd(activity.id);
            if (end) {
                const double gapHours = std::max(0.0, minutesBetween(*end, *activity.deadline) / 60.0);
                const double retention = std::pow(0.5, gapHours / shape.retentionHalfLifeHours);
                const double penalty = (1.0 - retention) * shape.retentionPenaltyMinutes;
                if (penalty > 0.0) {
                    cost += penalty;
                    outcome.violations.push_back(SoftConstraintViolation{
                        "session-shape", activity.id, penalty,
                        "the last session of '" + activity.id + "' ends " + std::to_string(static_cast<int>(gapHours)) +
                            " h before its deadline; retention " + std::to_string(retention)});
                }
            }
        }
    }

    outcome.result.value = cost;
    return outcome;
}

} // namespace equilorien::scheduling
