#include "Coordination/Meeting.h"

#include "Coordination/Fairness.h"
#include "Coordination/Rooms.h"
#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>

namespace equilorien::coordination {

const char* toString(SchedulingMode mode)
{
    switch (mode) {
    case SchedulingMode::FullAttendance: return "full attendance";
    case SchedulingMode::Quorum: return "quorum";
    case SchedulingMode::LeastDisruptive: return "least disruptive";
    case SchedulingMode::Fair: return "fair";
    case SchedulingMode::Urgent: return "urgent";
    case SchedulingMode::AlternativeGroups: return "alternative groups";
    case SchedulingMode::NegotiationAware: return "negotiation aware";
    }
    return "full attendance";
}

namespace {

double preferenceScore(AvailabilityState state)
{
    switch (state) {
    case AvailabilityState::Preferred: return 3.0;
    case AvailabilityState::Available: return 2.0;
    case AvailabilityState::Inconvenient: return 0.5;
    case AvailabilityState::Negotiable: return 1.5;
    default: return 0.0;
    }
}

bool containsId(const std::vector<ParticipantId>& ids, const ParticipantId& id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool locationAllows(const Participant& participant, const std::optional<std::string>& location)
{
    if (!location) {
        return true;
    }
    for (const auto& constraint : participant.locationConstraints) {
        if (constraint.kind == LocationConstraint::Kind::MustBeAt && constraint.location != *location) {
            return false;
        }
        if (constraint.kind == LocationConstraint::Kind::CannotBeAt && constraint.location == *location) {
            return false;
        }
    }
    return true;
}

// A participant may not take on more concurrent obligations than declared.
// Negotiable commitments are not counted as hard: they would have to be
// approved before they could move, which the negotiation path reports instead.
bool withinConcurrency(const Participant& participant, const Interval& interval,
                       const TimeZoneConverter& converter)
{
    if (participant.maxConcurrentObligations < 0) {
        return true; // negative means unlimited
    }
    int hardObligations = 0;
    for (const auto& hit : commitmentsOverlapping(participant, interval, converter)) {
        if (!hit.negotiable && !hit.approvedToMove) {
            ++hardObligations;
        }
    }
    return hardObligations + 1 <= participant.maxConcurrentObligations;
}

struct Evaluation {
    bool feasible{false};
    std::vector<ParticipantId> attending;
    std::vector<ParticipantId> absent;
    std::vector<NegotiationSuggestion> negotiations;
    std::map<ParticipantId, AvailabilityState> states;
    double preferenceSum{0.0};
    double burdenSum{0.0};
    double maximumBurden{0.0};
    double burdenVariance{0.0};
    std::map<ParticipantId, double> accumulatedBurden;
    bool capExceeded{false};
    int attendingRequired{0};
    int attendingOptional{0};
    bool needsNegotiation{false};
    std::optional<RoomId> room;
    std::vector<std::string> reasons;
};

bool roleCovered(const std::string& role, const std::vector<ParticipantId>& people, const CoordinationWorld& world)
{
    for (const auto& id : people) {
        const Participant* participant = world.findParticipant(id);
        if (participant != nullptr && hasRole(*participant, role)) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> allRequiredRoles(const MeetingRequest& request)
{
    std::set<std::string> roles(request.requiredRoles.begin(), request.requiredRoles.end());
    for (const auto& participant : request.required) {
        roles.insert(participant.roles.begin(), participant.roles.end());
    }
    return {roles.begin(), roles.end()};
}

int quorumFor(const MeetingRequest& request)
{
    const int requiredCount = static_cast<int>(request.required.size());
    if (request.mode == SchedulingMode::AlternativeGroups && request.minimumQuorum <= 0) {
        return 1;
    }
    if (request.minimumQuorum > 0) {
        return std::min(request.minimumQuorum, requiredCount);
    }
    return requiredCount;
}

Evaluation evaluateSlot(const MeetingRequest& request, const CoordinationWorld& world,
                        const TimeZoneConverter& converter, const Interval& interval)
{
    Evaluation result;
    const auto travel = std::chrono::seconds(request.travelBuffer.seconds());
    const Interval checked(interval.begin() - travel, interval.end() + travel);
    const int quorum = quorumFor(request);

    auto recordAttending = [&](const ParticipantId& id, AvailabilityState state) {
        result.attending.push_back(id);
        result.states[id] = state;
        result.preferenceSum += preferenceScore(state);
        const double sessionBurden = declaredStateBurden(state);
        const double accumulated = burdenFor(request.historicalBurden, id) + sessionBurden;
        result.accumulatedBurden[id] = accumulated;
        result.burdenSum += accumulated;
        result.maximumBurden = std::max(result.maximumBurden, accumulated);
        const auto limit = request.maximumBurden.find(id);
        if (limit != request.maximumBurden.end() && accumulated > limit->second) {
            result.capExceeded = true;
            result.reasons.push_back(id.value() + " would reach burden " + std::to_string(accumulated)
                                     + " above the cap " + std::to_string(limit->second));
        }
    };

    for (const auto& required : request.required) {
        const Participant* participant = world.findParticipant(required.id);
        if (participant == nullptr) {
            result.absent.push_back(required.id);
            result.reasons.push_back("unknown participant " + required.id.value());
            continue;
        }
        const AvailabilityState state = world.availabilityOf(required.id, checked, converter);
        const bool concurrent = withinConcurrency(*participant, checked, converter);
        if (isSchedulingUsable(state) && locationAllows(*participant, request.location) && concurrent) {
            recordAttending(required.id, state);
            ++result.attendingRequired;
        } else {
            result.absent.push_back(required.id);
            if (!concurrent) {
                result.reasons.push_back(participant->displayName
                                          + " would exceed their maximum concurrent obligations");
            } else {
                result.reasons.push_back(participant->displayName + " is " + toString(state) + " ["
                                          + participant->timeZoneId + "]");
            }
            if (state == AvailabilityState::Negotiable) {
                for (const auto& hit : commitmentsOverlapping(*participant, interval, converter)) {
                    if (hit.approvedToMove) {
                        continue;
                    }
                    result.negotiations.push_back(
                        NegotiationSuggestion{required.id, hit.commitmentId, hit.interval, hit.description, true});
                }
            }
        }
    }

    for (const auto& id : request.optional) {
        if (containsId(result.attending, id) || containsId(result.absent, id)) {
            continue;
        }
        const Participant* participant = world.findParticipant(id);
        if (participant == nullptr) {
            result.absent.push_back(id);
            continue;
        }
        const AvailabilityState state = world.availabilityOf(id, checked, converter);
        if (isSchedulingUsable(state) && locationAllows(*participant, request.location)
            && withinConcurrency(*participant, checked, converter)) {
            recordAttending(id, state);
            ++result.attendingOptional;
        } else {
            result.absent.push_back(id);
        }
    }

    {
        std::set<ParticipantId> everyone;
        for (const auto& required : request.required) {
            everyone.insert(required.id);
        }
        for (const auto& id : request.optional) {
            everyone.insert(id);
        }
        double total = 0.0;
        for (const auto& id : everyone) {
            const auto it = result.accumulatedBurden.find(id);
            total += it != result.accumulatedBurden.end() ? it->second : burdenFor(request.historicalBurden, id);
        }
        const double count = static_cast<double>(everyone.size());
        const double mean = count > 0.0 ? total / count : 0.0;
        double variance = 0.0;
        for (const auto& id : everyone) {
            const auto it = result.accumulatedBurden.find(id);
            const double burden = it != result.accumulatedBurden.end() ? it->second
                                                                       : burdenFor(request.historicalBurden, id);
            variance += (burden - mean) * (burden - mean);
        }
        result.burdenVariance = count > 0.0 ? variance / count : 0.0;
    }

    const int requiredCount = static_cast<int>(request.required.size());
    const int negotiationCount = static_cast<int>(result.negotiations.size());
    const bool rolesPossibleWithNegotiation = request.mode == SchedulingMode::NegotiationAware;

    switch (request.mode) {
    case SchedulingMode::FullAttendance:
    case SchedulingMode::LeastDisruptive:
    case SchedulingMode::Fair:
    case SchedulingMode::Urgent:
        result.feasible = result.attendingRequired == requiredCount;
        break;
    case SchedulingMode::Quorum:
        result.feasible = result.attendingRequired >= quorum;
        break;
    case SchedulingMode::AlternativeGroups:
        result.feasible = result.attendingRequired >= quorum && result.attendingRequired >= 1;
        break;
    case SchedulingMode::NegotiationAware:
        result.feasible = result.attendingRequired >= quorum
                          || (result.attendingRequired + negotiationCount >= quorum && negotiationCount > 0);
        result.needsNegotiation = result.attendingRequired < requiredCount && negotiationCount > 0;
        break;
    }

    if (result.capExceeded) {
        result.feasible = false;
    }

    if (result.feasible) {
        std::vector<ParticipantId> roleHolders = result.attending;
        if (rolesPossibleWithNegotiation) {
            for (const auto& suggestion : result.negotiations) {
                roleHolders.push_back(suggestion.participant);
            }
        }
        std::vector<std::string> covered;
        for (const auto& role : allRequiredRoles(request)) {
            if (roleCovered(role, roleHolders, world)) {
                covered.push_back(role);
            } else {
                result.feasible = false;
                result.reasons.push_back("required role '" + role + "' is not covered");
            }
        }
        if (result.feasible && !covered.empty()) {
            std::string text = "roles covered:";
            for (const auto& role : covered) {
                text += " " + role;
            }
            result.reasons.push_back(std::move(text));
        }
    }

    if (result.feasible && !request.candidateRooms.empty()) {
        std::vector<Room> rooms;
        for (const auto& id : request.candidateRooms) {
            const auto it = std::find_if(world.rooms.begin(), world.rooms.end(),
                                        [&](const Room& room) { return room.id == id; });
            if (it != world.rooms.end()) {
                rooms.push_back(*it);
            }
        }
        RoomRequest roomRequest;
        roomRequest.interval = interval;
        roomRequest.attendees = std::max(request.minimumRoomCapacity, static_cast<int>(result.attending.size()));
        roomRequest.location = request.location;
        roomRequest.requiredFeatures = request.requiredRoomFeatures;
        const auto assignment = assignRoom(roomRequest, rooms, world.bookings);
        if (assignment) {
            result.room = assignment.value().room;
            result.reasons.push_back("room " + assignment.value().room.value() + " assigned for "
                                     + std::to_string(static_cast<int>(interval.duration().minutes())) + " minutes");
        } else {
            result.feasible = false;
            result.reasons.push_back("no eligible room: " + assignment.error().describe());
        }
    }

    if (result.feasible) {
        if (result.attendingRequired == requiredCount && requiredCount > 0) {
            result.reasons.push_back("all " + std::to_string(requiredCount) + " required participants available");
        } else {
            result.reasons.push_back("quorum " + std::to_string(result.attendingRequired) + "/"
                                     + std::to_string(requiredCount) + " met");
        }
        if (result.preferenceSum >= 3.0 * static_cast<double>(result.attending.size())
            && !result.attending.empty()) {
            result.reasons.push_back("every attending participant prefers this time");
        }
        for (const auto& suggestion : result.negotiations) {
            result.reasons.push_back("moving " + suggestion.description + " of "
                                     + suggestion.participant.value() + " requires explicit approval");
        }
    }

    return result;
}

double scoreFor(const MeetingRequest& request, const Evaluation& evaluation, const Interval& interval,
                const Interval& window)
{
    const double offsetSeconds =
        std::chrono::duration<double>(interval.begin() - window.begin()).count();
    switch (request.mode) {
    case SchedulingMode::FullAttendance:
    case SchedulingMode::Quorum:
    case SchedulingMode::AlternativeGroups:
        return evaluation.attendingRequired * 100.0 + evaluation.attendingOptional * 10.0
               + evaluation.preferenceSum * 5.0 - offsetSeconds * 0.0001;
    case SchedulingMode::LeastDisruptive:
        return -evaluation.burdenSum * 10.0 + evaluation.preferenceSum * 0.1;
    case SchedulingMode::Fair:
        switch (request.fairnessObjective) {
        case FairnessObjective::MinMax:
            return -evaluation.maximumBurden * 10.0 + evaluation.preferenceSum * 0.1;
        case FairnessObjective::MinSum:
            return -evaluation.burdenSum * 10.0 + evaluation.preferenceSum * 0.1;
        case FairnessObjective::MinInequality:
            return -evaluation.burdenVariance * 10.0 + evaluation.preferenceSum * 0.1;
        }
        return -evaluation.maximumBurden * 10.0 + evaluation.preferenceSum * 0.1;
    case SchedulingMode::Urgent:
        return -offsetSeconds + evaluation.attendingRequired * 100.0 + evaluation.preferenceSum * 5.0;
    case SchedulingMode::NegotiationAware:
        return (evaluation.needsNegotiation ? 0.0 : 1000.0) + evaluation.attendingRequired * 100.0
               + evaluation.preferenceSum * 5.0 - offsetSeconds * 0.0001;
    }
    return 0.0;
}

bool sameAttendingSet(const std::vector<ParticipantId>& left, const std::vector<ParticipantId>& right)
{
    if (left.size() != right.size()) {
        return false;
    }
    std::vector<ParticipantId> a = left;
    std::vector<ParticipantId> b = right;
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

std::string bestReasons(const MeetingCandidate& candidate)
{
    std::string text;
    for (std::size_t i = 0; i < candidate.reasons.size(); ++i) {
        if (i != 0) {
            text += "; ";
        }
        text += candidate.reasons[i];
    }
    return text;
}

} // namespace

MeetingPlan optimizeMeeting(const MeetingRequest& request, const CoordinationWorld& world,
                            const TimeZoneConverter& converter)
{
    MeetingPlan plan;
    if (!isValidInterval(request.searchWindow)) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.explanation = "The search window must have a positive length.";
        return plan;
    }
    if (request.required.empty()) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.explanation = "At least one required participant is needed.";
        return plan;
    }

    std::vector<Duration> durations = request.possibleDurations;
    if (durations.empty()) {
        durations.push_back(Duration::fromMinutes(60));
    }
    durations.erase(std::remove_if(durations.begin(), durations.end(),
                                   [](const Duration& duration) { return duration.isZero() || duration.isNegative(); }),
                    durations.end());
    std::sort(durations.begin(), durations.end(), [](const Duration& left, const Duration& right) {
        return left.seconds() > right.seconds();
    });
    if (durations.empty()) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.explanation = "At least one positive meeting duration is needed.";
        return plan;
    }

    for (const auto& role : allRequiredRoles(request)) {
        bool held = false;
        for (const auto& required : request.required) {
            const Participant* participant = world.findParticipant(required.id);
            held = held || (participant != nullptr && hasRole(*participant, role));
        }
        for (const auto& id : request.optional) {
            const Participant* participant = world.findParticipant(id);
            held = held || (participant != nullptr && hasRole(*participant, role));
        }
        if (!held) {
            plan.status = core::SolverStatus::Infeasible;
            plan.explanation = "Required role '" + role + "' is not held by any requested participant.";
            return plan;
        }
    }

    const auto starts = gridStarts(request.searchWindow, durations.back(), request.granularity);
    if (starts.empty()) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.explanation = "The search window is shorter than the shortest duration or the grid step is invalid.";
        return plan;
    }

    std::vector<MeetingCandidate> candidates;
    for (const Instant& start : starts) {
        for (const Duration& duration : durations) {
            const Interval interval(start, start + std::chrono::seconds(duration.seconds()));
            if (!covers(request.searchWindow, interval)) {
                continue;
            }
            Evaluation evaluation = evaluateSlot(request, world, converter, interval);
            if (!evaluation.feasible) {
                continue;
            }
            MeetingCandidate candidate;
            candidate.interval = interval;
            candidate.duration = duration;
            candidate.attending = evaluation.attending;
            candidate.absent = evaluation.absent;
            candidate.negotiationSuggestions = evaluation.negotiations;
            candidate.room = evaluation.room;
            candidate.needsNegotiation = evaluation.needsNegotiation;
            candidate.reasons = evaluation.reasons;
            candidate.score = scoreFor(request, evaluation, interval, request.searchWindow);
            candidates.push_back(std::move(candidate));
            break; // the longest feasible duration at this start
        }
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const MeetingCandidate& left, const MeetingCandidate& right) {
                  if (left.score != right.score) {
                      return left.score > right.score;
                  }
                  if (left.interval.begin() != right.interval.begin()) {
                      return left.interval.begin() < right.interval.begin();
                  }
                  return left.duration.seconds() > right.duration.seconds();
              });

    const int limit = std::max(1, request.maxAlternatives);
    for (const auto& candidate : candidates) {
        bool duplicate = false;
        for (const auto& chosen : plan.alternatives) {
            if (request.mode == SchedulingMode::AlternativeGroups
                || request.mode == SchedulingMode::NegotiationAware) {
                duplicate = sameAttendingSet(candidate.attending, chosen.attending)
                            && candidate.needsNegotiation == chosen.needsNegotiation;
            } else {
                duplicate = candidate.interval.overlaps(chosen.interval);
            }
            if (duplicate) {
                break;
            }
        }
        if (!duplicate) {
            plan.alternatives.push_back(candidate);
        }
        if (static_cast<int>(plan.alternatives.size()) >= limit) {
            break;
        }
    }

    if (!plan.alternatives.empty()) {
        plan.status = core::SolverStatus::FeasibleHeuristic;
        plan.explanation = "Best " + std::string(toString(request.mode)) + " option: " + bestReasons(plan.alternatives.front());
        return plan;
    }

    plan.status = core::SolverStatus::NoFeasibleWithinLimit;
    std::ostringstream explanation;
    explanation << "No feasible meeting on the " << request.granularity.count()
                << "-minute grid in the requested window.";

    bool commonUsable = false;
    const Duration shortest = durations.back();
    for (const Instant& start : starts) {
        const Interval probe(start, start + std::chrono::seconds(shortest.seconds()));
        bool everyone = true;
        for (const auto& required : request.required) {
            if (!isSchedulingUsable(world.availabilityOf(required.id, probe, converter))) {
                everyone = false;
                break;
            }
        }
        if (everyone) {
            commonUsable = true;
            break;
        }
    }
    if (!commonUsable) {
        explanation << " No common usable slot exists; availability windows may not overlap. Time zones involved:";
        std::set<std::string> zones;
        for (const auto& required : request.required) {
            if (const Participant* participant = world.findParticipant(required.id)) {
                zones.insert(participant->displayName + " (" + participant->timeZoneId + ")");
            }
        }
        for (const auto& zone : zones) {
            explanation << " " << zone << ";";
        }
    }
    plan.explanation = explanation.str();
    return plan;
}

} // namespace equilorien::coordination
