#pragma once

#include "Coordination/Availability.h"
#include "Core/Result.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::coordination {

// ---------------------------------------------------------------------------
// Manual and table ingestion
// ---------------------------------------------------------------------------

struct TableRow {
    std::vector<std::string> cells;
};

struct TableImportOptions {
    int dateColumn{0};
    int beginColumn{1};
    int endColumn{2};
    int stateColumn{3};
    int noteColumn{4};
    bool hasHeader{false};
    std::string timeZoneId{"UTC"};
};

struct TableImportResult {
    std::vector<AvailabilityEntry> entries;
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
};

// Rows are structured cells, not free prose. A missing end time means the rest
// of the day. Invalid rows are reported, never silently dropped.
[[nodiscard]] TableImportResult importTableRows(const std::vector<TableRow>& rows, const TableImportOptions& options,
                                               const TimeZoneConverter& converter);

// ---------------------------------------------------------------------------
// Pasted-message parser (deterministic, no language model)
// ---------------------------------------------------------------------------

// Every field is editable by the user before the result is accepted.
struct ExtractedInterval {
    LocalDate date;
    AvailabilityState state{AvailabilityState::Unknown};
    std::optional<LocalTime> begin;
    std::optional<LocalTime> end; // nullopt means end of day
    std::string reason;
    std::string sourceText;
    double confidence{1.0};
    std::vector<std::string> ambiguityFlags;
    bool accepted{true};
};

struct PastedParseResult {
    std::vector<ExtractedInterval> intervals;
    std::vector<std::string> warnings;
};

// Understands simple, explicit messages such as
//   "Monday: unavailable because of club / Tuesday: generally available after 17:30 / Wednesday: 16:30-17:30"
// Anything it has to guess is marked with an ambiguity flag and a lower
// confidence; it never silently assumes a time window.
[[nodiscard]] PastedParseResult parsePastedAvailability(std::string_view text, LocalDate weekStart);

// Converts accepted extracted intervals into absolute entries.
[[nodiscard]] std::vector<AvailabilityEntry> toAvailabilityEntries(const std::vector<ExtractedInterval>& extracted,
                                                                  const TimeZoneConverter& converter,
                                                                  const std::string& timeZoneId);

// ---------------------------------------------------------------------------
// External busy-interval import
// ---------------------------------------------------------------------------

struct NormalizedBusyInterval {
    Interval interval;
    std::string summary;
    std::string uid;
};

// Implement this around an existing ICS parser. The coordination module does
// not parse ICS itself: it consumes already normalized busy intervals.
class BusyIntervalSource {
public:
    virtual ~BusyIntervalSource() = default;

    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::vector<NormalizedBusyInterval> busyIntervals(Interval window) const = 0;
};

// Convenience implementation for tests and for callers that already hold
// normalized data.
class StaticBusyIntervalSource final : public BusyIntervalSource {
public:
    StaticBusyIntervalSource(std::string name, std::vector<NormalizedBusyInterval> intervals)
        : name_(std::move(name)), intervals_(std::move(intervals))
    {
    }

    [[nodiscard]] std::string name() const override { return name_; }
    [[nodiscard]] std::vector<NormalizedBusyInterval> busyIntervals(Interval window) const override;

private:
    std::string name_;
    std::vector<NormalizedBusyInterval> intervals_;
};

// Turns externally supplied busy intervals into an Unavailable submission.
[[nodiscard]] AvailabilitySubmission ingestBusyIntervals(const ParticipantId& participant, std::string submissionId,
                                                         const BusyIntervalSource& source, Interval window,
                                                         std::string timeZoneId, Instant lastConfirmed);

} // namespace equilorien::coordination
