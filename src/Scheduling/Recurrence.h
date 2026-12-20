#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::scheduling {

enum class RecurrenceFrequency {
    Daily,
    Weekly,
    Monthly,
    Yearly
};

// A local-time recurrence: occurrences are anchored to wall-clock time in the
// rule's zone, so a 16:00 commitment stays 16:00 across DST transitions.
struct RecurrenceRule {
    RecurrenceFrequency frequency{RecurrenceFrequency::Weekly};
    int interval{1};           // every N days/weeks/months/years
    std::vector<int> weekdays; // ISO 1=Mon..7=Sun; empty = start weekday
    core::LocalTime timeOfDay{};
    std::string timeZoneId;
    int countLimit{0};                                    // 0 = unlimited (RFC 5545 COUNT, applied before EXDATE)
    std::optional<core::LocalDate> until;                 // inclusive end date
    std::vector<core::LocalDate> exceptions;              // EXDATE
    std::map<core::LocalDate, core::LocalDate> overrides; // nominal date -> moved date
    int monthlyDay{0};                                    // 0 = start day, clamped to month end
};

struct RecurrenceOccurrence {
    core::LocalDate nominalDate; // date the rule generated (before overrides)
    core::Interval interval;     // resolved instants
    bool moved{false};           // an override was applied
};

struct ExpansionLimits {
    std::optional<core::Interval> horizon;
    std::size_t maxOccurrences{1000};
};

// Expands a recurrence of `length` starting at seriesStart. A horizon or a
// count limit is required; exceeding maxOccurrences returns an explicit
// ResourceExhausted error instead of expanding without bound.
[[nodiscard]] core::Result<std::vector<RecurrenceOccurrence>>
expandRecurrence(const RecurrenceRule& rule, core::LocalDate seriesStart, core::Duration length,
                 const core::TimeZoneConverter& converter, const ExpansionLimits& limits);

} // namespace equilorien::scheduling
