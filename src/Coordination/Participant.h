#pragma once

#include "Coordination/Availability.h"
#include "Coordination/Ids.h"
#include "Core/Time.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::coordination {

// Participants are people the organizer already knows. They never create an
// account; contact details stay under the participant's control.
enum class AvailabilityConfirmation { Confirmed, Unconfirmed, Stale };

struct ContactInformation {
    std::string email;
    std::string phone;
    std::string messenger;
    PrivacyRestriction visibility{PrivacyRestriction::Private};
};

// A recurring local preference such as "Tuesday evenings".
struct PreferredTimeWindow {
    int weekday{1}; // ISO 1..7
    LocalTime begin{};
    LocalTime end{};
    int weight{1};
};

struct LocationConstraint {
    enum class Kind { MustBeAt, PrefersAt, CannotBeAt };
    Kind kind{Kind::PrefersAt};
    std::string location;
};

// A recurring obligation ("club every Monday 16:00"). It is a declared fact,
// not an inference. Negotiable commitments are never moved without approval.
struct RecurringCommitment {
    std::string id;
    std::string description;
    WeeklyAvailabilityWindow window;
    LocalDate until{9999, 12, 31};
    bool negotiable{false};
    bool approvedToMove{false};
};

// A one-off obligation that could be moved if the participant approves.
struct NegotiableCommitment {
    std::string id;
    Interval interval;
    std::string description;
    bool approvedToMove{false};
};

struct Participant {
    ParticipantId id;
    std::string displayName;
    std::vector<std::string> roles;
    std::vector<std::string> skills;
    std::string timeZoneId{"UTC"};
    std::vector<PreferredTimeWindow> preferredTimes;
    std::vector<RecurringCommitment> commitments;
    std::vector<Interval> unavailablePeriods;
    std::vector<NegotiableCommitment> negotiableCommitments;
    int assignmentCapacity{1};
    // Negative means unlimited, 0 means no new obligation, positive is the cap.
    int maxConcurrentObligations{1};
    std::vector<LocationConstraint> locationConstraints;
    ContactInformation contact;
    AvailabilityConfirmation availabilityConfirmation{AvailabilityConfirmation::Confirmed};
    bool active{true};
};

[[nodiscard]] inline bool hasRole(const Participant& participant, const std::string& role)
{
    return std::find(participant.roles.begin(), participant.roles.end(), role) != participant.roles.end();
}

[[nodiscard]] inline bool hasSkill(const Participant& participant, const std::string& skill)
{
    return std::find(participant.skills.begin(), participant.skills.end(), skill) != participant.skills.end();
}

} // namespace equilorien::coordination
