#pragma once

#include "Core/Result.h"
#include "Core/Time.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace equilorien::interoperability {

// A single iCalendar content line. Text is kept raw except where the import
// explicitly unescapes it, so unknown properties survive a round trip.
struct IcsProperty {
    std::string name; // upper-case
    std::vector<std::pair<std::string, std::vector<std::string>>> parameters;
    std::string value;

    [[nodiscard]] const std::vector<std::string>* parameter(std::string_view parameterName) const;
    [[nodiscard]] bool hasParameter(std::string_view parameterName) const;
};

// A DATE or DATE-TIME value together with how it was resolved.
struct IcsDateTime {
    bool dateOnly = false;
    bool utc = false;
    bool floating = false; // wall-clock time without a zone
    std::string timeZoneId;
    core::LocalDate date;
    core::LocalTime time;
    // Empty for all-day values and for wall-clock values that could not be
    // resolved to a zone. Never silently assumed to be UTC.
    std::optional<core::Instant> instant;

    friend bool operator==(const IcsDateTime&, const IcsDateTime&) = default;
};

struct IcsRecurrenceDate {
    IcsProperty property; // preserved verbatim
    std::vector<IcsDateTime> dates;
};

struct IcsRecurrenceRule {
    IcsProperty property; // preserved verbatim
    std::string frequency;
    std::vector<std::pair<std::string, std::string>> parts;
    std::vector<std::string> unsupportedParts;
};

struct IcsEvent {
    std::string uid;
    std::string summary;
    std::string description;
    std::string location;
    std::string status;
    std::string dtstamp; // raw UTC value
    std::string lastModified; // raw UTC value
    long long sequence = 0;
    IcsDateTime start;
    std::optional<IcsDateTime> end;
    std::optional<core::Duration> duration;
    std::vector<IcsRecurrenceRule> recurrenceRules;
    std::vector<IcsRecurrenceDate> exceptionDates;
    std::vector<IcsRecurrenceDate> additionalDates;
    std::optional<IcsRecurrenceDate> recurrenceId;
    std::vector<IcsProperty> unknownProperties;
    // Recurrence parts (and other constructs) that were preserved but not
    // interpreted. Never empty merely because something was dropped silently.
    std::vector<std::string> unsupportedParts;
    std::vector<std::string> timeZoneIds;
    std::string source;

    [[nodiscard]] bool isAllDay() const noexcept { return start.dateOnly; }
};

struct IcsDiagnostic {
    enum class Severity { Warning, Error };
    Severity severity = Severity::Error;
    std::string context;
    std::string message;
};

struct IcsImportOptions {
    // Needed to resolve TZID values. Without it, TZID events are reported as
    // errors and keep an unresolved local time.
    const core::TimeZoneConverter* timeZoneConverter = nullptr;
    // Zone for DATE-TIME values without TZID and without Z. When empty those
    // values stay floating and only a warning is emitted.
    std::string floatingTimeZone;
    std::size_t maxBytes = 4u * 1024u * 1024u;
    std::size_t maxEvents = 10000;
    std::size_t maxPropertiesPerEvent = 5000;
    bool keepUnknownProperties = true;
    std::string sourceName;
};

struct IcsImportResult {
    std::vector<IcsEvent> events;
    std::vector<IcsDiagnostic> diagnostics;
    std::vector<std::string> timeZoneIds;
    std::size_t skippedEvents = 0;

    [[nodiscard]] bool hasErrors() const;
    [[nodiscard]] std::size_t errorCount() const;
};

// Imports VCALENDAR/VEVENT data. Malformed events are reported through
// diagnostics and skipped; structurally hostile input (too large, too deep,
// too many events) fails the whole import with ResourceExhausted.
[[nodiscard]] core::Result<IcsImportResult> importIcs(std::string_view text, const IcsImportOptions& options = {});

struct IcsExportOptions {
    std::string prodId = "-//Equilorien//Interoperability//EN";
    std::string calendarName;
    bool includeUnknownProperties = true;
    bool includeRecurrence = true;
    std::optional<core::Instant> dtstamp;
};

[[nodiscard]] std::string exportIcs(const std::vector<IcsEvent>& events, const IcsExportOptions& options = {});

// ---------------------------------------------------------------------------
// Reconciliation (repeated imports must not duplicate events)
// ---------------------------------------------------------------------------

enum class IcsReconcileAction { Create, Update, Skip };

struct IcsExistingRecord {
    std::string uid;
    long long sequence = 0;
    std::string lastModified;
    std::string dtstamp;
    std::string source;
    // RECURRENCE-ID value; empty for the master event. UID plus this value is
    // the identity of a single occurrence override.
    std::string recurrenceId;
};

struct IcsReconciledEvent {
    IcsEvent event;
    IcsReconcileAction action = IcsReconcileAction::Create;
    std::string reason;
};

// Matches by UID, then decides using SEQUENCE, LAST-MODIFIED and DTSTAMP.
// Duplicates inside the same batch are compared against the earlier entry.
[[nodiscard]] std::vector<IcsReconciledEvent> reconcileIcs(const std::vector<IcsEvent>& incoming,
                                                           const std::vector<IcsExistingRecord>& existing);

// ---------------------------------------------------------------------------
// Low-level helpers, exposed for direct testing and reuse
// ---------------------------------------------------------------------------

[[nodiscard]] std::vector<std::string> unfoldIcsLines(std::string_view text);
[[nodiscard]] std::string escapeIcsText(std::string_view text);
[[nodiscard]] std::string unescapeIcsText(std::string_view text);
// Folds one logical line at 75 octets without splitting a UTF-8 sequence.
[[nodiscard]] std::string foldIcsLine(std::string_view line);
[[nodiscard]] std::string formatIcsUtc(core::Instant instant);

} // namespace equilorien::interoperability
