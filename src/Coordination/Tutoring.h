#pragma once

#include "Coordination/Availability.h"
#include "Coordination/Ids.h"
#include "Coordination/World.h"
#include "Core/Result.h"
#include "Core/Time.h"

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::coordination {

struct TutorProfile {
    ParticipantId id;
    std::vector<std::string> subjects;
    int maxWeeklySessions{4};
};

struct StudentRequest {
    ParticipantId id;
    std::string subject;
    Duration preferredDuration{Duration::fromMinutes(60)};
    Duration minimumDuration{Duration::fromMinutes(30)};
    // Empty means the whole planning window.
    std::vector<Interval> preferredWindows;
};

struct TutoringRequest {
    Interval planningWindow;
    std::vector<TutorProfile> tutors;
    std::vector<StudentRequest> students;
    std::chrono::minutes granularity{30};
};

// Factual history only. Cancellations are counted, never interpreted as
// character.
struct TutoringHistory {
    std::map<std::pair<ParticipantId, ParticipantId>, int> cancellationsByPair;
    std::map<ParticipantId, ParticipantId> previousTutorByStudent;
    std::map<ParticipantId, int> sessionsAssignedByTutor;
};

struct TutoringAssignment {
    ParticipantId tutor;
    ParticipantId student;
    std::string subject;
    Interval interval;
    Duration duration;
    double score{0.0};
    std::vector<std::string> reasons;
    std::vector<TutoringAssignment> alternatives;
};

struct TutoringPlan {
    core::SolverStatus status{core::SolverStatus::NoFeasibleWithinLimit};
    std::vector<TutoringAssignment> assignments;
    std::vector<std::string> unassignedExplanations;
    // Result of the min-cost assignment model. matchingOptimal is true only
    // when the flow solver reached an exact optimum for that model; the model
    // itself is a relaxation of the real timetable, so the plan stays a
    // heuristic overall.
    bool matchingOptimal{false};
    long long matchingCost{0};
    std::string bound;
};

[[nodiscard]] TutoringPlan allocateTutoring(const TutoringRequest& request, const CoordinationWorld& world,
                                            const TutoringHistory& history, const TimeZoneConverter& converter);

struct TutoringReschedulePlan {
    core::SolverStatus status{core::SolverStatus::NoFeasibleWithinLimit};
    std::vector<TutoringAssignment> options;
    std::string explanation;
};

// After a cancellation: find the same pair again, possibly shorter, in a new
// window. Never silently drops the remaining minutes.
[[nodiscard]] TutoringReschedulePlan rescheduleTutoringSession(
    const TutoringAssignment& canceled, const CoordinationWorld& world, Interval window, const TutoringHistory& history,
    const TimeZoneConverter& converter, Duration minimumDuration = Duration::fromMinutes(30),
    std::chrono::minutes granularity = std::chrono::minutes{15});

} // namespace equilorien::coordination
