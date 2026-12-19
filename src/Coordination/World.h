#pragma once

#include "Coordination/Availability.h"
#include "Coordination/Participant.h"
#include "Coordination/Rooms.h"

#include <string>
#include <vector>

namespace equilorien::coordination {

// An already noticed overlap between a participant's commitments and a
// proposed interval. The meeting optimizer reports these; it never moves them.
struct CommitmentHit {
    std::string commitmentId;
    Interval interval;
    std::string description;
    bool negotiable{false};
    bool approvedToMove{false};
};

// The in-memory coordination state. It deliberately has no accounts, no
// passwords and no network: participants are records in a local document.
struct CoordinationWorld {
    std::vector<Participant> participants;
    std::vector<AvailabilitySubmission> submissions;
    std::vector<Room> rooms;
    std::vector<ResourceBooking> bookings;
    Instant now{};

    [[nodiscard]] const Participant* findParticipant(const ParticipantId& id) const;
    [[nodiscard]] std::vector<const AvailabilitySubmission*> submissionsFor(const ParticipantId& id) const;

    // Effective availability: submissions, explicit unavailable periods and
    // recurring or one-off commitments combined. Unknown stays Unknown.
    [[nodiscard]] AvailabilityState availabilityOf(const ParticipantId& id, Interval interval,
                                                   const TimeZoneConverter& converter) const;
};

// Expands recurring and one-off commitments overlapping the interval.
[[nodiscard]] std::vector<CommitmentHit> commitmentsOverlapping(const Participant& participant, Interval interval,
                                                               const TimeZoneConverter& converter);

} // namespace equilorien::coordination
