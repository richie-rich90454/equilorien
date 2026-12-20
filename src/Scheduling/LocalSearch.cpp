#include "Scheduling/LocalSearch.h"

#include "Scheduling/Validator.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace equilorien::scheduling {

const char* toString(LocalMoveKind kind)
{
    switch (kind) {
    case LocalMoveKind::Insert: return "insert";
    case LocalMoveKind::Remove: return "remove";
    case LocalMoveKind::Swap: return "swap";
    case LocalMoveKind::Shift: return "shift";
    case LocalMoveKind::Split: return "split";
    case LocalMoveKind::Merge: return "merge";
    case LocalMoveKind::Reallocate: return "reallocate";
    }
    return "shift";
}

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

bool sharesResource(const std::vector<std::string>& a, const std::vector<std::string>& b)
{
    return sharesParticipant(a, b);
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

bool withinHorizon(const SchedulingInput& input, const core::Interval& interval)
{
    return input.horizon.begin() <= interval.begin() && interval.end() <= input.horizon.end();
}

long long unallocatedSeconds(const Plan& plan)
{
    long long total = 0;
    for (const auto& entry : plan.unallocated) {
        total += entry.remaining.seconds();
    }
    return total;
}

struct Score {
    double cost{0.0};
    long long unallocated{0};
    int sessions{0};
};

Score scoreOf(const SchedulingInput& input, const Plan& plan)
{
    return Score{evaluatePlanCost(input, plan), unallocatedSeconds(plan),
                 static_cast<int>(plan.sessions.size())};
}

bool better(const Score& left, const Score& right)
{
    if (left.cost != right.cost) {
        return left.cost < right.cost;
    }
    if (left.unallocated != right.unallocated) {
        return left.unallocated < right.unallocated;
    }
    return left.sessions < right.sessions;
}

bool sameScore(const Score& left, const Score& right)
{
    return left.cost == right.cost && left.unallocated == right.unallocated
           && left.sessions == right.sessions;
}

bool isValidPlan(const SchedulingInput& input, const Plan& plan)
{
    return !validatePlan(input, plan).hasErrors();
}

std::string uniqueSessionId(const Plan& plan, const std::string& activityId)
{
    for (int suffix = 0;; ++suffix) {
        const std::string id = activityId + "#ls" + std::to_string(suffix);
        const bool used = std::any_of(plan.sessions.begin(), plan.sessions.end(),
                                     [&](const PlanSession& session) { return session.id == id; });
        if (!used) {
            return id;
        }
    }
}

// Candidate intervals inside free time that do not overlap another session
// using the same participants, resources or activity.
std::vector<core::Interval> slotCandidates(const SchedulingInput& input, const Plan& plan,
                                          const Activity& activity, Duration length,
                                          std::chrono::minutes granularity,
                                          const std::string& ignoreSessionId, std::size_t limit)
{
    std::vector<core::Interval> slots;
    if (length <= Duration::zero() || limit == 0) {
        return slots;
    }
    const auto step = std::chrono::seconds(granularity.count() * 60);
    if (step.count() <= 0) {
        return slots;
    }
    const TimeWindowSet free = freeWindows(input);
    for (const auto& window : free.intervals()) {
        for (Instant start = window.begin(); start + length.value() <= window.end();
             start += step) {
            const core::Interval candidate(start, start + length.value());
            if (!withinHorizon(input, candidate)) {
                continue;
            }
            bool clash = false;
            for (const auto& session : plan.sessions) {
                if (session.id == ignoreSessionId) {
                    continue;
                }
                const bool related = session.activityId == activity.id
                                     || sharesParticipant(session.participantIds, activity.participantIds)
                                     || sharesResource(session.resourceIds, activity.requiredResourceIds);
                if (related && session.interval.overlaps(candidate)) {
                    clash = true;
                    break;
                }
            }
            if (clash) {
                continue;
            }
            slots.push_back(candidate);
            if (slots.size() >= limit) {
                return slots;
            }
        }
    }
    return slots;
}

Duration sessionLength(const Activity& activity, Duration remaining)
{
    if (activity.maxSessionLength.isZero() || activity.maxSessionLength >= remaining) {
        return remaining;
    }
    Duration length = activity.maxSessionLength;
    const Duration leftover = remaining - length;
    if (leftover > Duration::zero() && leftover < activity.minSessionLength
        && remaining > activity.minSessionLength) {
        length = remaining - activity.minSessionLength;
    }
    return length > Duration::zero() ? length : remaining;
}

std::uint64_t mix(std::uint64_t value)
{
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

std::uint64_t moveKey(const LocalMove& move, std::uint64_t seed)
{
    std::uint64_t hash = seed ^ static_cast<std::uint64_t>(move.kind) * 0x100000001b3ULL;
    const auto absorb = [&hash](const std::string& text) {
        for (const unsigned char c : text) {
            hash = (hash ^ c) * 0x100000001b3ULL;
        }
        hash = mix(hash);
    };
    absorb(move.sessionId);
    absorb(move.otherSessionId);
    absorb(move.activityId);
    return hash;
}

struct Candidate {
    Plan plan;
    Score score;
    LocalMove move;
    std::uint64_t tieKey{0};
};

} // namespace

LocalSearchResult improveSchedule(const SchedulingInput& input, const Plan& initial,
                                  const LocalSearchOptions& options)
{
    LocalSearchResult result;
    result.seed = options.seed;

    Plan current = initial;
    Score currentScore = scoreOf(input, current);
    result.initialCost = currentScore.cost;
    result.finalCost = currentScore.cost;

    const int iterationLimit = std::max(1, options.maxIterations);
    const int evaluationLimit = options.budget.iterationLimit();
    int evaluations = 0;

    for (int iteration = 0; iteration < iterationLimit; ++iteration) {
        if (options.budget.cancelled()) {
            result.status = core::SolverStatus::Cancelled;
            result.terminationReason = "cancelled";
            break;
        }
        const core::Instant now(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()));
        if (options.budget.expiredAt(now)) {
            result.terminationReason = "deadline expired";
            break;
        }

        std::optional<Candidate> best;
        const auto consider = [&](Plan candidate, LocalMove move) {
            if (evaluations >= evaluationLimit) {
                return;
            }
            ++evaluations;
            if (!isValidPlan(input, candidate)) {
                return;
            }
            const Score score = scoreOf(input, candidate);
            if (!better(score, currentScore)) {
                return;
            }
            const std::uint64_t key = moveKey(move, options.seed);
            if (!best || better(score, best->score)
                || (sameScore(score, best->score) && key < best->tieKey)) {
                best = Candidate{std::move(candidate), score, std::move(move), key};
            }
        };

        for (std::size_t index = 0; index < current.sessions.size(); ++index) {
            const PlanSession session = current.sessions[index];
            const Activity* activity = findActivity(input, session.activityId);
            if (activity == nullptr) {
                continue;
            }

            if (options.allowShift) {
                for (const int direction : {-1, 1}) {
                    const auto delta = std::chrono::minutes(options.granularity) * direction;
                    const core::Interval shifted(session.interval.begin() + delta, session.interval.end() + delta);
                    if (!withinHorizon(input, shifted)) {
                        continue;
                    }
                    Plan candidate = current;
                    candidate.sessions[index].interval = shifted;
                    consider(std::move(candidate), LocalMove{LocalMoveKind::Shift, session.id, {}, session.activityId});
                }
            }

            if (options.allowReallocate) {
                int tried = 0;
                for (const auto& slot : slotCandidates(input, current, *activity, session.effort,
                                                      options.granularity, session.id, 16)) {
                    if (slot.begin() == session.interval.begin()) {
                        continue;
                    }
                    Plan candidate = current;
                    candidate.sessions[index].interval = slot;
                    consider(std::move(candidate),
                             LocalMove{LocalMoveKind::Reallocate, session.id, {}, session.activityId});
                    if (++tried >= 4) {
                        break;
                    }
                }
            }

            if (options.allowRemove) {
                Plan candidate = current;
                const PlanSession removed = candidate.sessions[index];
                candidate.sessions.erase(candidate.sessions.begin() + static_cast<std::ptrdiff_t>(index));
                bool merged = false;
                for (auto& entry : candidate.unallocated) {
                    if (entry.activityId == removed.activityId) {
                        entry.remaining += removed.effort;
                        entry.reason = "removed by local search";
                        merged = true;
                        break;
                    }
                }
                if (!merged) {
                    candidate.unallocated.push_back(
                        UnallocatedActivity{removed.activityId, removed.effort, "removed by local search"});
                }
                consider(std::move(candidate), LocalMove{LocalMoveKind::Remove, removed.id, {}, removed.activityId});
            }

            if (options.allowSplit && session.effort >= activity->minSessionLength + activity->minSessionLength) {
                const Duration first = Duration::fromSeconds((session.effort.seconds() / 120) * 60);
                const Duration second = session.effort - first;
                if (first >= activity->minSessionLength && second >= activity->minSessionLength) {
                    Plan base = current;
                    base.sessions[index].effort = first;
                    base.sessions[index].interval =
                        core::Interval(session.interval.begin(), session.interval.begin() + first.value());
                    for (const auto& slot : slotCandidates(input, current, *activity, second,
                                                          options.granularity, session.id, 8)) {
                        Plan candidate = base;
                        PlanSession extra = session;
                        extra.id = uniqueSessionId(candidate, session.activityId);
                        extra.interval = slot;
                        extra.effort = second;
                        candidate.sessions.push_back(std::move(extra));
                        consider(std::move(candidate),
                                 LocalMove{LocalMoveKind::Split, session.id, {}, session.activityId});
                    }
                }
            }

            for (std::size_t other = index + 1; other < current.sessions.size(); ++other) {
                const PlanSession second = current.sessions[other];
                if (options.allowSwap && second.interval.duration() == session.interval.duration()
                    && second.interval.begin() != session.interval.begin()) {
                    Plan candidate = current;
                    std::swap(candidate.sessions[index].interval, candidate.sessions[other].interval);
                    consider(std::move(candidate), LocalMove{LocalMoveKind::Swap, session.id, second.id, {}});
                }
                if (options.allowMerge && second.activityId == session.activityId) {
                    const PlanSession& earlier = session.interval.begin() <= second.interval.begin() ? session : second;
                    const PlanSession& later = session.interval.begin() <= second.interval.begin() ? second : session;
                    if (earlier.interval.end() == later.interval.begin()) {
                        const Duration combined = earlier.effort + later.effort;
                        if (activity->maxSessionLength.isZero() || combined <= activity->maxSessionLength) {
                            Plan candidate = current;
                            const std::size_t keep = earlier.id == session.id ? index : other;
                            const std::size_t drop = earlier.id == session.id ? other : index;
                            candidate.sessions[keep].interval =
                                core::Interval(earlier.interval.begin(), later.interval.end());
                            candidate.sessions[keep].effort = combined;
                            candidate.sessions.erase(candidate.sessions.begin()
                                                     + static_cast<std::ptrdiff_t>(drop));
                            consider(std::move(candidate),
                                     LocalMove{LocalMoveKind::Merge, earlier.id, later.id, session.activityId});
                        }
                    }
                }
            }
        }

        if (options.allowInsert) {
            for (std::size_t entryIndex = 0; entryIndex < current.unallocated.size(); ++entryIndex) {
                const UnallocatedActivity entry = current.unallocated[entryIndex];
                const Activity* activity = findActivity(input, entry.activityId);
                if (activity == nullptr || entry.remaining <= Duration::zero()) {
                    continue;
                }
                const Duration length = sessionLength(*activity, entry.remaining);
                int tried = 0;
                for (const auto& slot : slotCandidates(input, current, *activity, length,
                                                      options.granularity, {}, 8)) {
                    Plan candidate = current;
                    PlanSession session;
                    session.id = uniqueSessionId(candidate, entry.activityId);
                    session.activityId = entry.activityId;
                    session.interval = slot;
                    session.effort = length;
                    session.participantIds = activity->participantIds;
                    session.resourceIds = activity->requiredResourceIds;
                    candidate.sessions.push_back(std::move(session));
                    for (auto& unallocated : candidate.unallocated) {
                        if (unallocated.activityId == entry.activityId) {
                            unallocated.remaining -= length;
                            break;
                        }
                    }
                    candidate.unallocated.erase(
                        std::remove_if(candidate.unallocated.begin(), candidate.unallocated.end(),
                                       [](const UnallocatedActivity& value) {
                                           return value.remaining <= Duration::zero();
                                       }),
                        candidate.unallocated.end());
                    const std::string newSessionId = candidate.sessions.back().id;
                    consider(std::move(candidate),
                             LocalMove{LocalMoveKind::Insert, newSessionId, {}, entry.activityId});
                    if (++tried >= 4) {
                        break;
                    }
                }
            }
        }

        if (!best) {
            result.terminationReason = evaluations >= evaluationLimit ? "iteration budget" : "no improving move";
            break;
        }

        current = std::move(best->plan);
        currentScore = best->score;
        result.moves.push_back(best->move);
        ++result.acceptedMoves;
        options.budget.report(SolverProgress{"local-search", iteration + 1, iterationLimit,
                                             currentScore.cost, true});
    }

    result.evaluatedMoves = evaluations;
    result.finalCost = currentScore.cost;

    const PlanObjective evaluated = evaluatePlanObjective(input, current);
    current.objective = evaluated.result;
    current.unsatisfiedSoft = evaluated.violations;
    current.softCost = evaluated.result.value;
    if (result.status != core::SolverStatus::Cancelled) {
        current.status = core::SolverStatus::FeasibleHeuristic;
        result.status = core::SolverStatus::FeasibleHeuristic;
    }
    current.explanation = "Local search: " + std::to_string(result.acceptedMoves) + " accepted move(s), "
                          + result.terminationReason + "; not proven optimal.";
    result.plan = std::move(current);
    return result;
}

} // namespace equilorien::scheduling
