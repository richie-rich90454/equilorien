#pragma once

#include "Coordination/Ids.h"
#include "Core/Time.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::coordination {

using core::Instant;
using core::Interval;
using core::LocalDate;
using core::LocalTime;
using core::TimeZoneConverter;

// The seven availability states. Their meanings are deliberately distinct:
//   Available    - free and willing.
//   Preferred    - free and this time is liked.
//   Inconvenient - free, but the participant would rather not.
//   Negotiable   - blocked by something that could move, but only with explicit approval.
//   Unavailable  - blocked.
//   Unknown      - nothing is known; never treated as free.
//   Unconfirmed  - declared but not confirmed recently; never treated as free.
enum class AvailabilityState {
    Available,
    Preferred,
    Inconvenient,
    Negotiable,
    Unavailable,
    Unknown,
    Unconfirmed
};

[[nodiscard]] const char* toString(AvailabilityState state);
[[nodiscard]] std::optional<AvailabilityState> parseAvailabilityState(std::string_view text);
[[nodiscard]] const char* stateMeaning(AvailabilityState state);

// True only for states that may be used for scheduling without negotiation.
[[nodiscard]] bool isSchedulingUsable(AvailabilityState state);
// True when a commitment would have to be moved before the time could be used.
[[nodiscard]] bool requiresApprovalToMove(AvailabilityState state);
// Most restrictive state wins when several submissions cover the same time.
[[nodiscard]] AvailabilityState combineAvailability(AvailabilityState left, AvailabilityState right);
// Burden implied by a declared state. It is derived only from what the
// participant declared, never from inferred behaviour.
[[nodiscard]] double declaredStateBurden(AvailabilityState state);

enum class AvailabilitySource {
    ManualEntry,
    TableImport,
    PastedMessage,
    ExternalIcs,
    OfflineForm,
    Api
};
[[nodiscard]] const char* toString(AvailabilitySource source);
[[nodiscard]] std::optional<AvailabilitySource> parseAvailabilitySource(std::string_view text);

enum class PrivacyRestriction { Private, OrganizerOnly, SharedWithGroup, Public };
[[nodiscard]] const char* toString(PrivacyRestriction restriction);
[[nodiscard]] std::optional<PrivacyRestriction> parsePrivacyRestriction(std::string_view text);

// One declared window. Intervals are absolute; local wall-clock values are
// converted at ingestion with the participant's time zone.
struct AvailabilityEntry {
    Interval interval;
    AvailabilityState state{AvailabilityState::Unknown};
    std::string note;
    bool fromRecurrence{false};
};

// A per-date override for recurring windows.
struct AvailabilityException {
    LocalDate date;
    bool removesRecurringWindow{false};
    AvailabilityState state{AvailabilityState::Unavailable};
    std::string note;
};

// A weekly local-time window, e.g. every Tuesday 16:00-18:00.
struct WeeklyAvailabilityWindow {
    int weekday{1}; // ISO: 1 = Monday ... 7 = Sunday
    LocalTime begin{};
    LocalTime end{};
};

// One participant's declaration. Participants never need an account; the
// package holds the display name the organizer already knows.
struct AvailabilitySubmission {
    std::string id;
    ParticipantId participant;
    LocalDate rangeBegin{};
    LocalDate rangeEnd{};
    AvailabilitySource source{AvailabilitySource::ManualEntry};
    Instant lastConfirmed{};
    std::vector<WeeklyAvailabilityWindow> recurrence;
    std::vector<AvailabilityException> exceptions;
    PrivacyRestriction privacy{PrivacyRestriction::Private};
    bool shareable{false};
    bool confirmed{false};
    std::string timeZoneId{"UTC"};
    std::vector<AvailabilityEntry> entries;
};

// Entries plus expanded recurrence minus removed exceptions plus overrides.
// Expansion is capped to two years from rangeBegin to keep a default date from
// turning into an unbounded loop.
[[nodiscard]] std::vector<AvailabilityEntry> effectiveEntries(const AvailabilitySubmission& submission,
                                                              const TimeZoneConverter& converter);

// Effective state covering the whole interval. Partial overlap is not enough:
// an interval that is only half covered is Unknown for the uncovered part.
[[nodiscard]] AvailabilityState stateAt(const std::vector<AvailabilitySubmission>& submissions, Interval interval,
                                        const TimeZoneConverter& converter);

} // namespace equilorien::coordination
