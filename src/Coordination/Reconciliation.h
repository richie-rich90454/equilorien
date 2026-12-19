#pragma once

#include "Coordination/Ids.h"
#include "Coordination/World.h"
#include "Core/Time.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::coordination {

enum class CoordinationEventKind { Meeting, Tutoring };
[[nodiscard]] const char* toString(CoordinationEventKind kind);

// A concrete interval handed back to the personal scheduler. The two models
// stay connected through this struct and the port below, never by sharing
// mutable state.
struct FreedIntervalOffer {
    Interval interval;
    std::string sourceEventId;
    std::string reason;
    std::vector<ParticipantId> releasedFor;
};

// Small interface the personal scheduler implements. Coordination only offers
// intervals; it never edits the personal calendar itself.
class PersonalSchedulerPort {
public:
    virtual ~PersonalSchedulerPort() = default;
    virtual void offerFreedIntervals(const std::vector<FreedIntervalOffer>& offers) = 0;
    virtual void proposeReschedule(const std::string& sourceEventId, const Interval& interval) = 0;
};

struct CancellationPolicy {
    Duration minimumUsefulDuration{Duration::fromMinutes(30)};
    bool shorterSessionPermitted{true};
    bool allowSubstitute{true};
    bool preferRescheduleOverShorter{false};
};

struct CanceledCoordinationEvent {
    std::string eventId;
    CoordinationEventKind kind{CoordinationEventKind::Meeting};
    Interval interval;
    std::vector<ParticipantId> requiredParticipants;
    // Empty means the whole event was canceled.
    std::vector<ParticipantId> canceledParticipants;
    int minimumParticipants{1};
    std::string subject;
    std::vector<std::string> substituteSkills;
    std::optional<RoomId> room;
};

struct CancellationInput {
    CanceledCoordinationEvent event;
    CancellationPolicy policy;
    std::vector<ParticipantId> substituteCandidates;
    Interval rescheduleWindow;
    std::chrono::minutes granularity{15};
};

enum class CancellationDecision {
    Proceed,
    ProceedWithSubstitute,
    ProceedShorter,
    Reschedule,
    CannotProceed
};
[[nodiscard]] const char* toString(CancellationDecision decision);

struct CancellationReconciliation {
    CancellationDecision decision{CancellationDecision::CannotProceed};
    std::string sourceEventId;
    std::optional<Interval> proposedInterval;
    std::optional<ParticipantId> substitute;
    Duration proposedDuration{};
    std::vector<FreedIntervalOffer> freedOffers;
    std::vector<std::string> reasons;
};

// Decides whether the event can still happen, needs a substitute, can be
// shortened, should move, or cannot happen, and returns freed intervals.
[[nodiscard]] CancellationReconciliation reconcileCancellation(const CancellationInput& input,
                                                              const CoordinationWorld& world,
                                                              const TimeZoneConverter& converter);

void publishToPersonalScheduler(const CancellationReconciliation& reconciliation, PersonalSchedulerPort& port);

} // namespace equilorien::coordination
