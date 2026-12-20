#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Scheduling/Recurrence.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::application {

class Workspace;

// A recurrence series stored beside a calendar event: the rule that generates
// its occurrences plus the event it belongs to. Exceptions and modified
// occurrences live in the rule, never in duplicated calendar rows.
struct RecurrenceSeries {
    std::string eventId;
    core::LocalDate seriesStart;
    core::Duration length{core::Duration::fromMinutes(60)};
    scheduling::RecurrenceRule rule;

    // Stable machine-readable form kept in the workspace preferences.
    [[nodiscard]] std::string encode() const;
    [[nodiscard]] static std::optional<RecurrenceSeries> decode(const std::string& text);
};

// Occurrences inside the limits, with exceptions removed and overrides moved.
[[nodiscard]] core::Result<std::vector<scheduling::RecurrenceOccurrence>>
expandSeries(const RecurrenceSeries& series, const core::TimeZoneConverter& converter,
             const scheduling::ExpansionLimits& limits);

// Occurrence edits. They change the rule only; the stored calendar row is not
// rewritten, so nothing pretends an externally visible occurrence changed.
[[nodiscard]] core::Status excludeOccurrence(RecurrenceSeries& series, core::LocalDate nominal);
[[nodiscard]] core::Status moveOccurrence(RecurrenceSeries& series, core::LocalDate nominal,
                                         core::LocalDate movedTo);
[[nodiscard]] core::Status restoreOccurrence(RecurrenceSeries& series, core::LocalDate nominal);

// Stored in the workspace preferences under calendar/series/<eventId>.
[[nodiscard]] core::Status saveRecurrenceSeries(Workspace& workspace, const RecurrenceSeries& series);
[[nodiscard]] core::Result<std::optional<RecurrenceSeries>> loadRecurrenceSeries(Workspace& workspace,
                                                                               const std::string& eventId);
[[nodiscard]] core::Status removeRecurrenceSeries(Workspace& workspace, const std::string& eventId);

} // namespace equilorien::application
