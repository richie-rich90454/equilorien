#pragma once

#include "Coordination/Availability.h"
#include "Coordination/Fairness.h"
#include "Coordination/Ids.h"
#include "Coordination/World.h"
#include "Core/Result.h"
#include "Core/Types.h"

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::coordination {

enum class SchedulingMode {
    FullAttendance,
    Quorum,
    LeastDisruptive,
    Fair,
    Urgent,
    AlternativeGroups,
    NegotiationAware
};
[[nodiscard]] const char* toString(SchedulingMode mode);

struct RequiredParticipant {
    ParticipantId id;
    // Roles this participant is expected to fill, e.g. {"chair"}.
    std::vector<std::string> roles;
};

struct MeetingRequest {
    std::string title;
    Interval searchWindow;
    std::vector<RequiredParticipant> required;
    std::vector<ParticipantId> optional;
    // 0 means "all required participants" (except for alternative groups and
    // negotiation-aware mode, where a partial group must still be possible).
    int minimumQuorum{0};
    std::vector<std::string> requiredRoles;
    std::vector<Duration> possibleDurations;
    SchedulingMode mode{SchedulingMode::FullAttendance};
    std::optional<std::string> location;
    std::vector<RoomId> candidateRooms;
    int minimumRoomCapacity{0};
    std::vector<std::string> requiredRoomFeatures;
    Duration travelBuffer{};
    std::chrono::minutes granularity{15};
    // Accumulated burden used by the fair objective, in declared units.
    std::map<ParticipantId, double> historicalBurden;
    // Which fairness policy the Fair mode optimises.
    FairnessObjective fairnessObjective{FairnessObjective::MinMax};
    // Optional per-participant cap on accumulated burden. A candidate that
    // pushes an attending participant over the cap is rejected.
    BurdenLimits maximumBurden;
    int maxAlternatives{3};
};

// A commitment that would have to move for the meeting to work. It is a
// suggestion only: requiresApproval is always true and nothing is moved.
struct NegotiationSuggestion {
    ParticipantId participant;
    std::string commitmentId;
    Interval commitmentInterval;
    std::string description;
    bool requiresApproval{true};
};

struct MeetingCandidate {
    Interval interval;
    Duration duration;
    std::vector<ParticipantId> attending;
    std::vector<ParticipantId> absent;
    std::vector<NegotiationSuggestion> negotiationSuggestions;
    std::optional<RoomId> room;
    double score{0.0};
    bool needsNegotiation{false};
    std::vector<std::string> reasons;
};

struct MeetingPlan {
    core::SolverStatus status{core::SolverStatus::NoFeasibleWithinLimit};
    std::vector<MeetingCandidate> alternatives;
    std::string explanation;
};

// Searches a deterministic time grid. A result is a heuristic: never reported
// as proven optimal, and "none found" never claims that none exists.
[[nodiscard]] MeetingPlan optimizeMeeting(const MeetingRequest& request, const CoordinationWorld& world,
                                         const TimeZoneConverter& converter);

} // namespace equilorien::coordination
