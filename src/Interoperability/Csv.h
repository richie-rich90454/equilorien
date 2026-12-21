#pragma once

#include "Core/Result.h"
#include "Core/Time.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::interoperability {

struct CsvFormat {
    char delimiter = ',';
    char quote = '"';
    std::string lineEnding = "\r\n";
};

struct CsvLimits {
    std::size_t maxBytes = 16u * 1024u * 1024u;
    std::size_t maxRows = 100000;
    std::size_t maxColumns = 256;
    std::size_t maxFieldBytes = 1024u * 1024u;
};

struct CsvParseOptions {
    CsvFormat format;
    CsvLimits limits;
    bool firstRowIsHeader = true;
};

struct CsvTable {
    bool hasHeader = false;
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
};

// RFC 4180 parsing with CRLF/LF/CR line endings, doubled-quote escapes and
// size limits. Quoted fields may contain the delimiter and newlines.
[[nodiscard]] core::Result<CsvTable> parseCsv(std::string_view text, const CsvParseOptions& options = {});

// Quotes and escapes every field, and protects spreadsheet formula injection
// when protectFormulas is set (cells starting with = + - @ are prefixed with ').
[[nodiscard]] std::string writeCsvRows(const std::vector<std::vector<std::string>>& rows,
                                      const CsvFormat& format = {}, bool protectFormulas = true);

// ---------------------------------------------------------------------------
// Event-oriented import/export
// ---------------------------------------------------------------------------

enum class CsvField { Ignore, Uid, Title, StartDate, StartTime, EndDate, EndTime, AllDay, TimeZone, Location, Notes };

// A field is read from `index` when it is >= 0, otherwise from the header name
// (case-insensitive).
struct CsvColumnMapping {
    CsvField field = CsvField::Ignore;
    int index = -1;
    std::string headerName;
};

enum class CsvDateStyle { Iso, DayFirstSlash, MonthFirstSlash, Compact };
enum class CsvTimeStyle { HourMinute, HourMinuteSecond, TwelveHour };
enum class CsvMissingPolicy { Empty, Omit, Literal };
enum class CsvDuplicatePolicy { Skip, Replace, Keep };

struct CsvEvent {
    std::string uid;
    std::string title;
    std::string location;
    std::string notes;
    std::string timeZone;
    std::optional<core::LocalDate> startDate;
    std::optional<core::LocalTime> startTime;
    std::optional<core::LocalDate> endDate;
    std::optional<core::LocalTime> endTime;
    bool allDay = true;

    friend bool operator==(const CsvEvent&, const CsvEvent&) = default;
};

struct CsvImportOptions {
    std::vector<CsvColumnMapping> mapping;
    CsvDateStyle dateStyle = CsvDateStyle::Iso;
    CsvTimeStyle timeStyle = CsvTimeStyle::HourMinute;
    std::string defaultTimeZone = "UTC";
    // When set, time zones are validated before a row is accepted.
    const core::TimeZoneConverter* timeZoneConverter = nullptr;
    // Values treated as "missing" (compared trimmed, case-insensitively).
    std::vector<std::string> missingTokens{"", "NA", "N/A", "null"};
    // Empty: substitute an empty value. Omit: treat the field as absent (same
    // as Empty for typed fields). Literal: keep the token as text, so "NA" in a
    // date column becomes a parse error instead of silently disappearing.
    CsvMissingPolicy missingPolicy = CsvMissingPolicy::Omit;
    CsvDuplicatePolicy duplicatePolicy = CsvDuplicatePolicy::Skip;
    // Already stored events, used for duplicate decisions and reversibility.
    std::vector<CsvEvent> existing;
};

struct CsvRowIssue {
    enum class Severity { Warning, Error };
    std::size_t rowNumber = 0; // 0 means document-level
    std::string field;
    std::string message;
    Severity severity = Severity::Error;
};

struct CsvPreviewRow {
    std::size_t rowNumber = 0;
    CsvEvent event;
    std::vector<CsvRowIssue> issues;
};

struct CsvPreview {
    std::vector<std::string> header;
    std::vector<CsvField> columns; // per source column
    std::vector<CsvPreviewRow> rows;
    std::size_t totalDataRows = 0;
    std::size_t invalidRows = 0;
};

// Mapping failures are returned as an Error; per-row problems are reported in
// the preview rows.
[[nodiscard]] core::Result<CsvPreview> previewCsv(const CsvTable& table, const CsvImportOptions& options,
                                                  std::size_t limit = 5);

enum class CsvPlanAction { Create, Update, Delete, Skip };

struct CsvPlannedRow {
    std::size_t rowNumber = 0;
    CsvPlanAction action = CsvPlanAction::Skip;
    CsvEvent event;
    std::optional<CsvEvent> previous; // pre-existing state for Update/Delete
    std::string reason;
};

struct CsvImportPlan {
    std::string importId;
    bool allOrNothing = true;
    std::vector<CsvPlannedRow> rows;
};

struct CsvPlanOutcome {
    CsvImportPlan plan;
    std::vector<CsvRowIssue> issues;

    [[nodiscard]] bool valid() const;
};

// Builds an all-or-nothing plan: if any row has an error, plan.rows stays empty.
// The import id identifies the batch so the plan can be reverted later.
[[nodiscard]] CsvPlanOutcome planCsvImport(const CsvTable& table, const CsvImportOptions& options);

// Inverse plan: Created rows become Delete, Updated rows are restored from
// `previous`, Deleted rows become Create. A fresh import id identifies the undo.
[[nodiscard]] CsvImportPlan revertCsvPlan(const CsvImportPlan& plan, std::string newImportId = {});

struct CsvExportOptions {
    CsvFormat format;
    bool protectFormulas = true;
    bool includeHeader = true;
};

[[nodiscard]] std::string exportCsv(const std::vector<CsvEvent>& events, const CsvExportOptions& options = {});

// ---------------------------------------------------------------------------
// Configurable record import/export (responsibilities, participants,
// availability, grade records)
// ---------------------------------------------------------------------------

enum class CsvRecordKind { Responsibility, Participant, Availability, GradeRecord, Assessment, CalendarEntry, Resource, HistoricalSession };

[[nodiscard]] const char* toString(CsvRecordKind kind) noexcept;

struct CsvFieldSpec {
    enum class Type { Text, Date, Time, Instant, Number, Integer, Boolean, Enum };

    std::string name;
    bool required = false;
    Type type = Type::Text;
    std::vector<std::string> allowedValues; // for Enum
};

// Canonical field names and their types for a record kind.
[[nodiscard]] std::vector<CsvFieldSpec> csvFieldsFor(CsvRecordKind kind);

struct CsvFieldMapping {
    std::string targetField;
    int sourceColumn = -1; // when >= 0 it wins
    std::string sourceHeader;
};

using CsvRecordFields = std::vector<std::pair<std::string, std::string>>;

struct CsvRecordImportOptions {
    CsvRecordKind kind = CsvRecordKind::Responsibility;
    std::vector<CsvFieldMapping> mapping;
    CsvDateStyle dateStyle = CsvDateStyle::Iso;
    CsvTimeStyle timeStyle = CsvTimeStyle::HourMinute;
    std::string defaultTimeZone = "UTC";
    std::vector<std::string> missingTokens{"", "NA", "N/A", "null"};
    CsvMissingPolicy missingPolicy = CsvMissingPolicy::Omit;
    CsvDuplicatePolicy duplicatePolicy = CsvDuplicatePolicy::Skip;
    // Already stored records; a row matching one of them is marked duplicate.
    std::vector<CsvRecordFields> existing;
};

struct CsvRecordRow {
    std::size_t rowNumber = 0;
    CsvRecordFields fields; // canonical order, normalised values
    std::vector<CsvRowIssue> issues;
    bool duplicate = false;
};

struct CsvRecordPreview {
    std::vector<std::string> header;
    std::vector<std::string> targetFields;
    std::vector<CsvRecordRow> rows;
    std::size_t totalDataRows = 0;
    std::size_t invalidRows = 0;
    std::size_t duplicateRows = 0;
};

// Map + validate + normalise. Mapping failures are an Error; per-row problems
// (bad date, missing required value, ...) are row issues. Duplicates are
// detected across the whole table, not only within the preview limit.
[[nodiscard]] core::Result<CsvRecordPreview> previewRecords(const CsvTable& table,
                                                            const CsvRecordImportOptions& options,
                                                            std::size_t limit = 5);

// Canonical header plus one row per record, in canonical field order.
[[nodiscard]] std::string exportRecords(CsvRecordKind kind, const std::vector<CsvRecordFields>& records,
                                       const CsvExportOptions& options = {});

} // namespace equilorien::interoperability
