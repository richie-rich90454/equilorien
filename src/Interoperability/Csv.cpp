#include "Interoperability/Csv.h"

#include "Core/Uuid.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace equilorien::interoperability {

namespace {

using core::Error;
using core::ErrorCode;
using core::Result;

std::string trim(std::string_view text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string lower(std::string_view text)
{
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool iequals(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

Error resourceError(std::string message)
{
    return Error{ErrorCode::ResourceExhausted, std::move(message), {}};
}

std::optional<int> parseInteger(std::string_view text)
{
    if (text.empty() || text.size() > 9) {
        return std::nullopt;
    }
    int value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

std::optional<core::LocalDate> makeDate(int year, int month, int day)
{
    if (year < 0 || year > 9999 || month < 1 || month > 12 || day < 1 || day > 31) {
        return std::nullopt;
    }
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d", year, month, day);
    return core::LocalDate::parseIso(buffer);
}

std::optional<core::LocalDate> parseDate(const std::string& raw, CsvDateStyle style)
{
    const std::string text = trim(raw);
    if (text.empty()) {
        return std::nullopt;
    }
    switch (style) {
    case CsvDateStyle::Iso:
        return core::LocalDate::parseIso(text);
    case CsvDateStyle::Compact: {
        if (text.size() != 8) {
            return std::nullopt;
        }
        for (const char c : text) {
            if (c < '0' || c > '9') {
                return std::nullopt;
            }
        }
        return makeDate((text[0] - '0') * 1000 + (text[1] - '0') * 100 + (text[2] - '0') * 10 + (text[3] - '0'),
                        (text[4] - '0') * 10 + (text[5] - '0'),
                        (text[6] - '0') * 10 + (text[7] - '0'));
    }
    case CsvDateStyle::DayFirstSlash:
    case CsvDateStyle::MonthFirstSlash: {
        const std::size_t first = text.find('/');
        const std::size_t second = first == std::string::npos ? std::string::npos : text.find('/', first + 1);
        if (first == std::string::npos || second == std::string::npos || text.find('/', second + 1) != std::string::npos) {
            return std::nullopt;
        }
        const auto a = parseInteger(std::string_view(text).substr(0, first));
        const auto b = parseInteger(std::string_view(text).substr(first + 1, second - first - 1));
        const std::string_view yearText = std::string_view(text).substr(second + 1);
        const auto year = parseInteger(yearText);
        if (!a || !b || !year || yearText.size() != 4) {
            return std::nullopt;
        }
        if (style == CsvDateStyle::DayFirstSlash) {
            return makeDate(*year, *b, *a);
        }
        return makeDate(*year, *a, *b);
    }
    }
    return std::nullopt;
}

std::optional<std::pair<int, int>> parseClock(std::string_view text)
{
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }
    const auto hour = parseInteger(text.substr(0, colon));
    const auto minute = parseInteger(text.substr(colon + 1));
    if (!hour || !minute || text.size() - colon - 1 != 2 || hour > 23 || minute > 59) {
        return std::nullopt;
    }
    return std::pair<int, int>{*hour, *minute};
}

std::optional<core::LocalTime> parseTime(const std::string& raw, CsvTimeStyle style)
{
    const std::string text = trim(raw);
    if (text.empty()) {
        return std::nullopt;
    }
    if (style == CsvTimeStyle::TwelveHour) {
        const std::size_t space = text.find(' ');
        if (space == std::string::npos) {
            return std::nullopt;
        }
        const std::string meridiem = lower(trim(std::string_view(text).substr(space + 1)));
        if (meridiem != "am" && meridiem != "pm") {
            return std::nullopt;
        }
        const auto clock = parseClock(std::string_view(text).substr(0, space));
        if (!clock || clock->first < 1 || clock->first > 12) {
            return std::nullopt;
        }
        int hour = clock->first % 12;
        if (meridiem == "pm") {
            hour += 12;
        }
        return core::LocalTime{hour, clock->second, 0};
    }

    const std::size_t first = text.find(':');
    const std::size_t second = first == std::string::npos ? std::string::npos : text.find(':', first + 1);
    if (first == std::string::npos) {
        return std::nullopt;
    }
    const bool hasSeconds = second != std::string::npos;
    if ((style == CsvTimeStyle::HourMinute && hasSeconds) || (style == CsvTimeStyle::HourMinuteSecond && !hasSeconds)) {
        return std::nullopt;
    }
    const auto hour = parseInteger(std::string_view(text).substr(0, first));
    const std::size_t minuteEnd = hasSeconds ? second : text.size();
    const auto minute = parseInteger(std::string_view(text).substr(first + 1, minuteEnd - first - 1));
    std::optional<int> secondValue = 0;
    if (hasSeconds) {
        secondValue = parseInteger(std::string_view(text).substr(second + 1));
    }
    if (!hour || !minute || !secondValue || *hour > 23 || *minute > 59 || *secondValue > 59) {
        return std::nullopt;
    }
    return core::LocalTime{*hour, *minute, *secondValue};
}

std::optional<bool> parseBoolean(const std::string& raw)
{
    const std::string text = lower(trim(raw));
    if (text == "true" || text == "1" || text == "yes" || text == "y") {
        return true;
    }
    if (text == "false" || text == "0" || text == "no" || text == "n") {
        return false;
    }
    return std::nullopt;
}

const char* fieldName(CsvField field)
{
    switch (field) {
    case CsvField::Ignore: return "ignore";
    case CsvField::Uid: return "uid";
    case CsvField::Title: return "title";
    case CsvField::StartDate: return "startDate";
    case CsvField::StartTime: return "startTime";
    case CsvField::EndDate: return "endDate";
    case CsvField::EndTime: return "endTime";
    case CsvField::AllDay: return "allDay";
    case CsvField::TimeZone: return "timeZone";
    case CsvField::Location: return "location";
    case CsvField::Notes: return "notes";
    }
    return "unknown";
}

struct ResolvedColumn {
    CsvField field;
    std::size_t index;
};

Result<std::vector<ResolvedColumn>> resolveMapping(const std::vector<std::string>& header,
                                                   const std::vector<CsvColumnMapping>& mappings)
{
    if (mappings.empty()) {
        return Error{ErrorCode::InvalidArgument, "no column mapping was provided", {}};
    }
    std::vector<ResolvedColumn> resolved;
    std::set<CsvField> fields;
    std::set<std::size_t> indexes;

    for (const CsvColumnMapping& mapping : mappings) {
        if (mapping.field == CsvField::Ignore) {
            continue;
        }
        std::size_t index = 0;
        if (mapping.index >= 0) {
            index = static_cast<std::size_t>(mapping.index);
            if (!header.empty() && index >= header.size()) {
                return Error{ErrorCode::InvalidArgument,
                             "column index " + std::to_string(index) + " for field " + fieldName(mapping.field)
                                 + " is out of range",
                             {}};
            }
        } else {
            if (mapping.headerName.empty()) {
                return Error{ErrorCode::InvalidArgument,
                             "mapping for field " + std::string(fieldName(mapping.field))
                                 + " needs a column index or header name",
                             {}};
            }
            if (header.empty()) {
                return Error{ErrorCode::InvalidArgument,
                             "cannot resolve column '" + mapping.headerName + "' without a header row", {}};
            }
            const auto iterator = std::find_if(header.begin(), header.end(), [&](const std::string& name) {
                return iequals(name, mapping.headerName);
            });
            if (iterator == header.end()) {
                return Error{ErrorCode::NotFound, "column '" + mapping.headerName + "' was not found in the header",
                             {}};
            }
            index = static_cast<std::size_t>(std::distance(header.begin(), iterator));
        }
        if (!fields.insert(mapping.field).second) {
            return Error{ErrorCode::InvalidArgument,
                         "field " + std::string(fieldName(mapping.field)) + " is mapped more than once", {}};
        }
        if (!indexes.insert(index).second) {
            return Error{ErrorCode::InvalidArgument, "column " + std::to_string(index) + " is mapped more than once",
                         {}};
        }
        resolved.push_back(ResolvedColumn{mapping.field, index});
    }
    if (resolved.empty()) {
        return Error{ErrorCode::InvalidArgument, "no column mapping was provided", {}};
    }
    return resolved;
}

bool isMissingToken(const std::string& cell, const CsvImportOptions& options)
{
    const std::string trimmed = trim(cell);
    for (const std::string& token : options.missingTokens) {
        if (iequals(trimmed, token)) {
            return true;
        }
    }
    return false;
}

struct ParsedRow {
    CsvEvent event;
    std::vector<CsvRowIssue> issues;
};

void addIssue(ParsedRow& parsed, std::size_t rowNumber, CsvField field, std::string message,
              CsvRowIssue::Severity severity = CsvRowIssue::Severity::Error)
{
    parsed.issues.push_back(CsvRowIssue{rowNumber, fieldName(field), std::move(message), severity});
}

bool hasError(const std::vector<CsvRowIssue>& issues)
{
    return std::any_of(issues.begin(), issues.end(), [](const CsvRowIssue& issue) {
        return issue.severity == CsvRowIssue::Severity::Error;
    });
}

std::string readText(const std::string& cell, const CsvImportOptions& options)
{
    if (!isMissingToken(cell, options)) {
        return cell;
    }
    if (options.missingPolicy == CsvMissingPolicy::Literal) {
        return cell;
    }
    return {};
}

template <typename T, typename Parse>
std::optional<T> readTyped(const std::string& cell, std::size_t rowNumber, CsvField field, const char* label,
                           const CsvImportOptions& options, ParsedRow& parsed, Parse parse)
{
    const bool missing = isMissingToken(cell, options);
    if (missing && options.missingPolicy != CsvMissingPolicy::Literal) {
        return std::nullopt;
    }
    if (trim(cell).empty()) {
        return std::nullopt;
    }
    std::optional<T> value = parse(cell);
    if (!value) {
        addIssue(parsed, rowNumber, field, "invalid " + std::string(label) + " '" + cell + "'");
    }
    return value;
}

std::string synthesizeUid(const CsvEvent& event)
{
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::string_view text) {
        for (const unsigned char c : text) {
            hash ^= c;
            hash *= 1099511628211ULL;
        }
        hash ^= 0xFF;
        hash *= 1099511628211ULL;
    };
    mix(event.title);
    mix(event.startDate ? event.startDate->toIsoString() : std::string());
    if (event.startTime) {
        mix(std::to_string(event.startTime->hour) + ":" + std::to_string(event.startTime->minute));
    }
    mix(event.location);
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(hash));
    return std::string("equilorien-csv-") + buffer;
}

std::string uniqueUid(const std::string& base, const std::set<std::string>& used)
{
    if (used.find(base) == used.end()) {
        return base;
    }
    for (int suffix = 2; suffix < 100000; ++suffix) {
        const std::string candidate = base + "#" + std::to_string(suffix);
        if (used.find(candidate) == used.end()) {
            return candidate;
        }
    }
    return base + "#overflow";
}

ParsedRow parseRow(const std::vector<std::string>& row, std::size_t rowNumber,
                   const std::vector<ResolvedColumn>& columns, const CsvImportOptions& options)
{
    ParsedRow parsed;

    std::size_t maxIndex = 0;
    for (const ResolvedColumn& column : columns) {
        maxIndex = std::max(maxIndex, column.index);
    }
    if (row.size() <= maxIndex) {
        addIssue(parsed, rowNumber, CsvField::Ignore,
                 "row has " + std::to_string(row.size()) + " columns but column " + std::to_string(maxIndex + 1)
                     + " is required");
        return parsed;
    }

    const auto findColumn = [&columns](CsvField field) -> const ResolvedColumn* {
        for (const ResolvedColumn& column : columns) {
            if (column.field == field) {
                return &column;
            }
        }
        return nullptr;
    };
    const auto cell = [&](CsvField field) -> std::optional<std::string> {
        const ResolvedColumn* column = findColumn(field);
        if (column == nullptr) {
            return std::nullopt;
        }
        return row[column->index];
    };

    CsvEvent& event = parsed.event;

    if (const auto value = cell(CsvField::Uid)) {
        event.uid = readText(*value, options);
    }
    if (const auto value = cell(CsvField::Title)) {
        event.title = readText(*value, options);
    }
    if (const auto value = cell(CsvField::Location)) {
        event.location = readText(*value, options);
    }
    if (const auto value = cell(CsvField::Notes)) {
        event.notes = readText(*value, options);
    }

    if (const auto value = cell(CsvField::StartDate)) {
        event.startDate = readTyped<core::LocalDate>(*value, rowNumber, CsvField::StartDate, "start date", options,
                                                    parsed, [&](const std::string& text) { return parseDate(text, options.dateStyle); });
    }
    if (const auto value = cell(CsvField::EndDate)) {
        event.endDate = readTyped<core::LocalDate>(*value, rowNumber, CsvField::EndDate, "end date", options, parsed,
                                                  [&](const std::string& text) { return parseDate(text, options.dateStyle); });
    }
    if (const auto value = cell(CsvField::StartTime)) {
        event.startTime = readTyped<core::LocalTime>(*value, rowNumber, CsvField::StartTime, "start time", options,
                                                    parsed, [&](const std::string& text) { return parseTime(text, options.timeStyle); });
    }
    if (const auto value = cell(CsvField::EndTime)) {
        event.endTime = readTyped<core::LocalTime>(*value, rowNumber, CsvField::EndTime, "end time", options, parsed,
                                                  [&](const std::string& text) { return parseTime(text, options.timeStyle); });
    }

    std::optional<bool> allDayValue;
    if (const auto value = cell(CsvField::AllDay)) {
        if (isMissingToken(*value, options) && options.missingPolicy != CsvMissingPolicy::Literal) {
            allDayValue = std::nullopt;
        } else if (!trim(*value).empty()) {
            allDayValue = parseBoolean(*value);
            if (!allDayValue) {
                addIssue(parsed, rowNumber, CsvField::AllDay, "invalid all-day flag '" + *value + "'");
            }
        }
    }

    std::string zone;
    if (const auto value = cell(CsvField::TimeZone)) {
        zone = readText(*value, options);
    }
    if (zone.empty()) {
        zone = options.defaultTimeZone;
    }
    event.timeZone = zone;

    event.allDay = allDayValue.value_or(!event.startTime.has_value());
    if (event.allDay && event.startTime) {
        addIssue(parsed, rowNumber, CsvField::AllDay, "all-day event must not have a start time");
    }
    if (!event.allDay && !event.startTime) {
        addIssue(parsed, rowNumber, CsvField::StartTime, "timed event requires a start time");
    }
    if (!event.startDate) {
        addIssue(parsed, rowNumber, CsvField::StartDate, "start date is required");
    }
    if (event.title.empty()) {
        addIssue(parsed, rowNumber, CsvField::Title, "title is required");
    }
    if (event.endDate && !event.startDate) {
        addIssue(parsed, rowNumber, CsvField::EndDate, "end date requires a start date");
    }
    if (event.startDate && event.endDate) {
        const auto start = std::pair{*event.startDate, event.startTime.value_or(core::LocalTime{})};
        const auto end = std::pair{*event.endDate, event.endTime.value_or(core::LocalTime{})};
        if (end < start) {
            addIssue(parsed, rowNumber, CsvField::EndDate, "end is before start");
        }
    }
    if (options.timeZoneConverter != nullptr && !zone.empty() && !options.timeZoneConverter->isValidZone(zone)) {
        addIssue(parsed, rowNumber, CsvField::TimeZone, "unknown time zone '" + zone + "'");
    }

    if (event.uid.empty()) {
        event.uid = synthesizeUid(event);
    }
    return parsed;
}

std::string encodeField(const std::string& value, const CsvFormat& format, bool protectFormulas)
{
    std::string field = value;
    if (protectFormulas && !field.empty()
        && (field[0] == '=' || field[0] == '+' || field[0] == '-' || field[0] == '@' || field[0] == '\t'
            || field[0] == '\r')) {
        field.insert(field.begin(), '\'');
    }
    const bool needsQuotes = field.find(format.delimiter) != std::string::npos
        || field.find(format.quote) != std::string::npos || field.find('\r') != std::string::npos
        || field.find('\n') != std::string::npos || (!field.empty() && (field.front() == ' ' || field.back() == ' '));
    if (!needsQuotes) {
        return field;
    }
    std::string out;
    out.push_back(format.quote);
    for (const char c : field) {
        if (c == format.quote) {
            out.push_back(format.quote);
        }
        out.push_back(c);
    }
    out.push_back(format.quote);
    return out;
}

} // namespace

Result<CsvTable> parseCsv(std::string_view text, const CsvParseOptions& options)
{
    const CsvFormat& format = options.format;
    if (format.delimiter == format.quote || format.delimiter == '\r' || format.delimiter == '\n'
        || format.quote == '\r' || format.quote == '\n') {
        return Error{ErrorCode::InvalidArgument, "invalid CSV delimiter or quote character", {}};
    }
    if (text.size() > options.limits.maxBytes) {
        return resourceError("CSV input exceeds the maximum size");
    }

    std::vector<std::vector<std::string>> records;
    std::vector<std::string> row;
    std::string field;
    bool quoted = false;
    bool afterQuote = false;
    std::size_t position = 0;

    const auto pushRecord = [&]() {
        row.push_back(std::move(field));
        field.clear();
        afterQuote = false;
        records.push_back(std::move(row));
        row.clear();
    };

    while (position < text.size()) {
        const char c = text[position];
        if (quoted) {
            if (c == format.quote) {
                if (position + 1 < text.size() && text[position + 1] == format.quote) {
                    field.push_back(format.quote);
                    position += 2;
                } else {
                    quoted = false;
                    afterQuote = true;
                    ++position;
                }
            } else {
                field.push_back(c);
                ++position;
            }
        } else if (afterQuote) {
            if (c == format.delimiter) {
                row.push_back(std::move(field));
                field.clear();
                afterQuote = false;
                ++position;
            } else if (c == '\r' || c == '\n') {
                pushRecord();
                position += (c == '\r' && position + 1 < text.size() && text[position + 1] == '\n') ? 2 : 1;
            } else {
                return Error{ErrorCode::Parse, "unexpected character after a closing quote", {}};
            }
        } else {
            if (c == format.quote) {
                if (!field.empty()) {
                    return Error{ErrorCode::Parse, "quote inside an unquoted field", {}};
                }
                quoted = true;
                ++position;
            } else if (c == format.delimiter) {
                row.push_back(std::move(field));
                field.clear();
                ++position;
            } else if (c == '\r' || c == '\n') {
                pushRecord();
                position += (c == '\r' && position + 1 < text.size() && text[position + 1] == '\n') ? 2 : 1;
            } else {
                field.push_back(c);
                ++position;
            }
        }

        if (field.size() > options.limits.maxFieldBytes) {
            return resourceError("CSV field exceeds the maximum size");
        }
        if (!records.empty() && records.back().size() > options.limits.maxColumns) {
            return resourceError("CSV row has too many columns");
        }
        if (records.size() > options.limits.maxRows + 1) {
            return resourceError("CSV input has too many rows");
        }
    }

    if (quoted) {
        return Error{ErrorCode::Parse, "unterminated quoted field", {}};
    }
    if (!field.empty() || !row.empty() || afterQuote) {
        pushRecord();
    }
    if (!records.empty() && records.back().size() > options.limits.maxColumns) {
        return resourceError("CSV row has too many columns");
    }

    CsvTable table;
    std::size_t start = 0;
    if (options.firstRowIsHeader && !records.empty()) {
        table.hasHeader = true;
        table.header = std::move(records.front());
        start = 1;
    }
    for (std::size_t i = start; i < records.size(); ++i) {
        table.rows.push_back(std::move(records[i]));
    }
    return table;
}

std::string writeCsvRows(const std::vector<std::vector<std::string>>& rows, const CsvFormat& format,
                         bool protectFormulas)
{
    std::string out;
    for (const std::vector<std::string>& row : rows) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (i > 0) {
                out.push_back(format.delimiter);
            }
            out += encodeField(row[i], format, protectFormulas);
        }
        out += format.lineEnding;
    }
    return out;
}

bool CsvPlanOutcome::valid() const
{
    return !hasError(issues);
}

Result<CsvPreview> previewCsv(const CsvTable& table, const CsvImportOptions& options, std::size_t limit)
{
    Result<std::vector<ResolvedColumn>> resolved = resolveMapping(table.header, options.mapping);
    if (!resolved) {
        return resolved.error();
    }
    const std::vector<ResolvedColumn>& columns = resolved.value();

    CsvPreview preview;
    preview.header = table.header;
    std::size_t columnCount = table.header.size();
    for (const ResolvedColumn& column : columns) {
        columnCount = std::max(columnCount, column.index + 1);
    }
    preview.columns.assign(columnCount, CsvField::Ignore);
    for (const ResolvedColumn& column : columns) {
        preview.columns[column.index] = column.field;
    }

    preview.totalDataRows = table.rows.size();
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        const std::size_t rowNumber = (table.hasHeader ? 2 : 1) + i;
        ParsedRow parsed = parseRow(table.rows[i], rowNumber, columns, options);
        const bool invalid = hasError(parsed.issues);
        if (invalid) {
            ++preview.invalidRows;
        }
        if (preview.rows.size() < limit) {
            preview.rows.push_back(CsvPreviewRow{rowNumber, std::move(parsed.event), std::move(parsed.issues)});
        }
    }
    return preview;
}

CsvPlanOutcome planCsvImport(const CsvTable& table, const CsvImportOptions& options)
{
    CsvPlanOutcome outcome;
    Result<std::vector<ResolvedColumn>> resolved = resolveMapping(table.header, options.mapping);
    if (!resolved) {
        outcome.issues.push_back(CsvRowIssue{0, "mapping", resolved.error().describe(), CsvRowIssue::Severity::Error});
        return outcome;
    }
    const std::vector<ResolvedColumn>& columns = resolved.value();

    struct Entry {
        std::size_t rowNumber;
        CsvEvent event;
    };
    std::vector<Entry> entries;
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        const std::size_t rowNumber = (table.hasHeader ? 2 : 1) + i;
        ParsedRow parsed = parseRow(table.rows[i], rowNumber, columns, options);
        for (CsvRowIssue& issue : parsed.issues) {
            outcome.issues.push_back(std::move(issue));
        }
        if (!hasError(parsed.issues)) {
            entries.push_back(Entry{rowNumber, std::move(parsed.event)});
        }
    }
    if (!outcome.valid()) {
        return outcome; // all-or-nothing: nothing is planned when one row fails
    }

    outcome.plan.importId = core::generateUuidV4();

    std::map<std::string, CsvEvent> existing;
    std::set<std::string> used;
    for (const CsvEvent& event : options.existing) {
        existing[event.uid] = event;
        used.insert(event.uid);
    }
    std::map<std::string, std::size_t> planned;

    for (Entry& entry : entries) {
        CsvPlannedRow row;
        row.rowNumber = entry.rowNumber;
        row.event = std::move(entry.event);
        const std::string key = row.event.uid;

        const auto plannedIterator = planned.find(key);
        const auto existingIterator = existing.find(key);
        if (plannedIterator != planned.end()) {
            CsvPlannedRow& earlier = outcome.plan.rows[plannedIterator->second];
            switch (options.duplicatePolicy) {
            case CsvDuplicatePolicy::Skip:
                row.action = CsvPlanAction::Skip;
                row.reason = "duplicate of row " + std::to_string(earlier.rowNumber);
                break;
            case CsvDuplicatePolicy::Replace:
                row.previous = earlier.previous;
                row.action = earlier.previous ? CsvPlanAction::Update : CsvPlanAction::Create;
                row.reason = "replaces row " + std::to_string(earlier.rowNumber);
                earlier.action = CsvPlanAction::Skip;
                earlier.reason = "superseded by row " + std::to_string(row.rowNumber);
                break;
            case CsvDuplicatePolicy::Keep:
                row.event.uid = uniqueUid(key, used);
                row.action = CsvPlanAction::Create;
                row.reason = "kept duplicate with UID " + row.event.uid;
                break;
            }
        } else if (existingIterator != existing.end()) {
            switch (options.duplicatePolicy) {
            case CsvDuplicatePolicy::Skip:
                row.action = CsvPlanAction::Skip;
                row.reason = "UID already exists";
                break;
            case CsvDuplicatePolicy::Replace:
                row.action = CsvPlanAction::Update;
                row.previous = existingIterator->second;
                row.reason = "replaces existing UID";
                break;
            case CsvDuplicatePolicy::Keep:
                row.event.uid = uniqueUid(key, used);
                row.action = CsvPlanAction::Create;
                row.reason = "kept duplicate with UID " + row.event.uid;
                break;
            }
        } else {
            row.action = CsvPlanAction::Create;
            row.reason = "new UID";
        }

        used.insert(row.event.uid);
        if (row.action == CsvPlanAction::Create || row.action == CsvPlanAction::Update) {
            planned[key] = outcome.plan.rows.size();
        }
        outcome.plan.rows.push_back(std::move(row));
    }
    return outcome;
}

CsvImportPlan revertCsvPlan(const CsvImportPlan& plan, std::string newImportId)
{
    CsvImportPlan inverse;
    inverse.importId = newImportId.empty() ? core::generateUuidV4() : std::move(newImportId);
    inverse.allOrNothing = plan.allOrNothing;
    inverse.rows.reserve(plan.rows.size());

    for (const CsvPlannedRow& row : plan.rows) {
        CsvPlannedRow inverseRow;
        inverseRow.rowNumber = row.rowNumber;
        switch (row.action) {
        case CsvPlanAction::Create:
            inverseRow.action = CsvPlanAction::Delete;
            inverseRow.event = row.event;
            inverseRow.reason = "undo create";
            break;
        case CsvPlanAction::Update:
            if (row.previous) {
                inverseRow.action = CsvPlanAction::Update;
                inverseRow.event = *row.previous;
                inverseRow.previous = row.event;
                inverseRow.reason = "undo update";
            } else {
                inverseRow.action = CsvPlanAction::Skip;
                inverseRow.reason = "update has no previous state";
            }
            break;
        case CsvPlanAction::Delete:
            inverseRow.action = CsvPlanAction::Create;
            inverseRow.event = row.event;
            inverseRow.reason = "undo delete";
            break;
        case CsvPlanAction::Skip:
            inverseRow.action = CsvPlanAction::Skip;
            inverseRow.reason = "nothing to undo";
            break;
        }
        inverse.rows.push_back(std::move(inverseRow));
    }
    return inverse;
}

std::string exportCsv(const std::vector<CsvEvent>& events, const CsvExportOptions& options)
{
    std::vector<std::vector<std::string>> rows;
    if (options.includeHeader) {
        rows.push_back({"uid", "title", "startDate", "startTime", "endDate", "endTime", "allDay", "timeZone",
                        "location", "notes"});
    }
    const auto formatTime = [](const std::optional<core::LocalTime>& time) {
        if (!time) {
            return std::string();
        }
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", time->hour, time->minute, time->second);
        return std::string(buffer);
    };
    for (const CsvEvent& event : events) {
        rows.push_back({event.uid,
                        event.title,
                        event.startDate ? event.startDate->toIsoString() : std::string(),
                        formatTime(event.startTime),
                        event.endDate ? event.endDate->toIsoString() : std::string(),
                        formatTime(event.endTime),
                        event.allDay ? "true" : "false",
                        event.timeZone,
                        event.location,
                        event.notes});
    }
    return writeCsvRows(rows, options.format, options.protectFormulas);
}

// ---------------------------------------------------------------------------
// Configurable record import/export
// ---------------------------------------------------------------------------

const char* toString(CsvRecordKind kind) noexcept
{
    switch (kind) {
    case CsvRecordKind::Responsibility: return "responsibility";
    case CsvRecordKind::Participant: return "participant";
    case CsvRecordKind::Availability: return "availability";
    case CsvRecordKind::GradeRecord: return "grade-record";
    case CsvRecordKind::Assessment: return "assessment";
    case CsvRecordKind::CalendarEntry: return "calendar-entry";
    case CsvRecordKind::Resource: return "resource";
    case CsvRecordKind::HistoricalSession: return "historical-session";
    }
    return "unknown";
}

std::vector<CsvFieldSpec> csvFieldsFor(CsvRecordKind kind)
{
    using Type = CsvFieldSpec::Type;
    switch (kind) {
    case CsvRecordKind::Responsibility:
        return {
            {"id", false, Type::Text, {}},
            {"title", true, Type::Text, {}},
            {"status", false, Type::Enum, {"inbox", "active", "scheduled", "in_progress", "blocked", "completed", "archived"}},
            {"deadline", false, Type::Instant, {}},
            {"description", false, Type::Text, {}},
            {"notes", false, Type::Text, {}},
        };
    case CsvRecordKind::Participant:
        return {
            {"id", false, Type::Text, {}},
            {"name", true, Type::Text, {}},
            {"email", false, Type::Text, {}},
            {"timeZone", false, Type::Text, {}},
        };
    case CsvRecordKind::Availability:
        return {
            {"id", false, Type::Text, {}},
            {"participantId", true, Type::Text, {}},
            {"startsAt", true, Type::Instant, {}},
            {"endsAt", true, Type::Instant, {}},
            {"status", false, Type::Enum, {"available", "tentative", "unavailable"}},
            {"source", false, Type::Text, {}},
            {"privacy", false, Type::Text, {}},
        };
    case CsvRecordKind::GradeRecord:
        return {
            {"id", false, Type::Text, {}},
            {"courseId", true, Type::Text, {}},
            {"assessmentId", false, Type::Text, {}},
            {"pointsEarned", true, Type::Number, {}},
            {"pointsPossible", true, Type::Number, {}},
            {"percentage", false, Type::Number, {}},
            {"letterGrade", false, Type::Text, {}},
            {"recordedAt", false, Type::Instant, {}},
            {"exempt", false, Type::Boolean, {}},
            {"extraCredit", false, Type::Boolean, {}},
        };
    case CsvRecordKind::Assessment:
        return {
            {"id", false, Type::Text, {}},
            {"courseId", true, Type::Text, {}},
            {"title", true, Type::Text, {}},
            {"kind", false, Type::Text, {}},
            {"classification", false, Type::Text, {}},
            {"category", false, Type::Text, {}},
            {"dueAt", false, Type::Instant, {}},
            {"maxPoints", false, Type::Number, {}},
            {"weight", false, Type::Number, {}},
            {"preparedness", false, Type::Number, {}},
            {"expectedPercentage", false, Type::Number, {}},
            {"targetPercentage", false, Type::Number, {}},
            {"ceilingPercentage", false, Type::Number, {}},
            {"preparationMinutes", false, Type::Integer, {}},
            {"extraCredit", false, Type::Boolean, {}},
            {"recordedScore", false, Type::Number, {}},
        };
    case CsvRecordKind::CalendarEntry:
        return {
            {"id", false, Type::Text, {}},
            {"calendarId", false, Type::Text, {}},
            {"title", true, Type::Text, {}},
            {"startsAt", true, Type::Instant, {}},
            {"endsAt", true, Type::Instant, {}},
            {"allDay", false, Type::Boolean, {}},
            {"location", false, Type::Text, {}},
            {"status", false, Type::Text, {}},
        };
    case CsvRecordKind::Resource:
        return {
            {"id", false, Type::Text, {}},
            {"name", true, Type::Text, {}},
            {"capacity", false, Type::Integer, {}},
            {"location", false, Type::Text, {}},
            {"features", false, Type::Text, {}},
            {"setupMinutes", false, Type::Integer, {}},
        };
    case CsvRecordKind::HistoricalSession:
        return {
            {"id", false, Type::Text, {}},
            {"responsibilityId", true, Type::Text, {}},
            {"startedAt", true, Type::Instant, {}},
            {"endedAt", false, Type::Instant, {}},
            {"minutes", false, Type::Integer, {}},
            {"progressFraction", false, Type::Number, {}},
            {"outcome", false, Type::Text, {}},
        };
    }
    return {};
}

namespace {

const CsvFieldSpec* findSpec(const std::vector<CsvFieldSpec>& specs, const std::string& name)
{
    for (const CsvFieldSpec& spec : specs) {
        if (iequals(spec.name, name)) {
            return &spec;
        }
    }
    return nullptr;
}

std::optional<std::int64_t> parseSignedInteger(std::string_view text)
{
    if (text.empty()) {
        return std::nullopt;
    }
    bool negative = false;
    if (text.front() == '-' || text.front() == '+') {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    if (text.empty() || text.size() > 18) {
        return std::nullopt;
    }
    std::int64_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + (c - '0');
    }
    return negative ? -value : value;
}

std::optional<double> parseNumber(std::string_view text)
{
    if (text.empty()) {
        return std::nullopt;
    }
    const std::string copy(text);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == nullptr || *end != '\0') {
        return std::nullopt;
    }
    return value;
}

// Validates a date-time and returns a canonical "YYYY-MM-DDTHH:MM:SS[Z]" text.
std::optional<std::string> parseInstantText(const std::string& raw, CsvDateStyle dateStyle,
                                           CsvTimeStyle timeStyle)
{
    const std::string text = trim(raw);
    const std::size_t separator = text.find_first_of("T ");
    if (separator == std::string::npos) {
        return std::nullopt;
    }
    std::string datePart = text.substr(0, separator);
    std::string timePart = text.substr(separator + 1);
    bool utc = false;
    if (!timePart.empty() && (timePart.back() == 'Z' || timePart.back() == 'z')) {
        utc = true;
        timePart.pop_back();
    } else if (!timePart.empty() && (timePart.find('+') != std::string::npos
                                    || timePart.find_last_of('-') != std::string::npos)) {
        // Explicit offsets are preserved verbatim: no silent reinterpretation.
        return std::nullopt;
    }
    const auto date = parseDate(datePart, dateStyle);
    auto time = parseTime(timePart, timeStyle);
    if (!time) {
        // An ISO date-time usually carries seconds even when the configured
        // time style is hour-minute.
        time = parseTime(timePart, CsvTimeStyle::HourMinuteSecond);
    }
    if (!time) {
        time = parseTime(timePart, CsvTimeStyle::HourMinute);
    }
    if (!date || !time) {
        return std::nullopt;
    }
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%sT%02d:%02d:%02d%s", date->toIsoString().c_str(), time->hour,
                  time->minute, time->second, utc ? "Z" : "");
    return std::string(buffer);
}

bool isMissingToken(const std::string& raw, const std::vector<std::string>& tokens)
{
    const std::string text = trim(raw);
    for (const std::string& token : tokens) {
        if (iequals(text, token)) {
            return true;
        }
    }
    return false;
}

// Returns the normalised value, or an error message.
Result<std::string> normaliseField(const CsvFieldSpec& spec, const std::string& raw,
                                  const CsvRecordImportOptions& options)
{
    const std::string text = trim(raw);
    switch (spec.type) {
    case CsvFieldSpec::Type::Text:
        return text;
    case CsvFieldSpec::Type::Date: {
        const auto date = parseDate(text, options.dateStyle);
        if (!date) {
            return Error{ErrorCode::Validation, "not a valid date", spec.name};
        }
        return date->toIsoString();
    }
    case CsvFieldSpec::Type::Time: {
        const auto time = parseTime(text, options.timeStyle);
        if (!time) {
            return Error{ErrorCode::Validation, "not a valid time", spec.name};
        }
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", time->hour, time->minute, time->second);
        return std::string(buffer);
    }
    case CsvFieldSpec::Type::Instant: {
        const auto instant = parseInstantText(text, options.dateStyle, options.timeStyle);
        if (!instant) {
            return Error{ErrorCode::Validation,
                         "not a valid date-time (expected YYYY-MM-DDTHH:MM[:SS][Z])", spec.name};
        }
        return *instant;
    }
    case CsvFieldSpec::Type::Number: {
        const auto number = parseNumber(text);
        if (!number) {
            return Error{ErrorCode::Validation, "not a valid number", spec.name};
        }
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.17g", *number);
        return std::string(buffer);
    }
    case CsvFieldSpec::Type::Integer: {
        const auto integer = parseSignedInteger(text);
        if (!integer) {
            return Error{ErrorCode::Validation, "not a valid integer", spec.name};
        }
        return std::to_string(*integer);
    }
    case CsvFieldSpec::Type::Boolean: {
        const auto value = parseBoolean(text);
        if (!value) {
            return Error{ErrorCode::Validation, "not a valid boolean", spec.name};
        }
        return std::string(*value ? "true" : "false");
    }
    case CsvFieldSpec::Type::Enum: {
        for (const std::string& allowed : spec.allowedValues) {
            if (iequals(text, allowed)) {
                return allowed;
            }
        }
        std::string joined;
        for (const std::string& allowed : spec.allowedValues) {
            joined += (joined.empty() ? "" : ", ") + allowed;
        }
        return Error{ErrorCode::Validation, "expected one of: " + joined, spec.name};
    }
    }
    return Error{ErrorCode::Internal, "unknown field type", spec.name};
}

struct RecordColumn {
    const CsvFieldSpec* spec;
    std::size_t index;
};

Result<std::vector<RecordColumn>> resolveRecordMapping(const std::vector<std::string>& header,
                                                       const CsvRecordImportOptions& options,
                                                       const std::vector<CsvFieldSpec>& specs)
{
    std::vector<RecordColumn> columns;
    std::set<std::string> seen;

    const auto add = [&](const CsvFieldSpec& spec, std::size_t index) -> std::optional<Error> {
        if (!seen.insert(lower(spec.name)).second) {
            return Error{ErrorCode::InvalidArgument, "field mapped twice: " + spec.name, {}};
        }
        columns.push_back(RecordColumn{&spec, index});
        return std::nullopt;
    };

    if (options.mapping.empty()) {
        // Auto-map by header name.
        for (const CsvFieldSpec& spec : specs) {
            for (std::size_t i = 0; i < header.size(); ++i) {
                if (iequals(header[i], spec.name)) {
                    if (auto error = add(spec, i)) {
                        return *error;
                    }
                    break;
                }
            }
        }
    } else {
        for (const CsvFieldMapping& mapping : options.mapping) {
            const CsvFieldSpec* spec = findSpec(specs, mapping.targetField);
            if (spec == nullptr) {
                return Error{ErrorCode::InvalidArgument,
                             "unknown target field '" + mapping.targetField + "' for "
                                 + toString(options.kind),
                             {}};
            }
            std::size_t index = 0;
            if (mapping.sourceColumn >= 0) {
                index = static_cast<std::size_t>(mapping.sourceColumn);
            } else if (!mapping.sourceHeader.empty()) {
                bool found = false;
                for (std::size_t i = 0; i < header.size(); ++i) {
                    if (iequals(header[i], mapping.sourceHeader)) {
                        index = i;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    return Error{ErrorCode::InvalidArgument,
                                 "source column '" + mapping.sourceHeader + "' not found", {}};
                }
            } else {
                return Error{ErrorCode::InvalidArgument,
                             "mapping for field '" + spec->name + "' needs a column index or header", {}};
            }
            if (!header.empty() && index >= header.size()) {
                return Error{ErrorCode::InvalidArgument,
                             "column index " + std::to_string(index) + " is out of range", {}};
            }
            if (auto error = add(*spec, index)) {
                return *error;
            }
        }
    }

    // Every required field must be mapped somewhere.
    for (const CsvFieldSpec& spec : specs) {
        if (spec.required && seen.find(lower(spec.name)) == seen.end()) {
            return Error{ErrorCode::InvalidArgument, "required field is not mapped: " + spec.name, {}};
        }
    }
    if (columns.empty()) {
        return Error{ErrorCode::InvalidArgument, "no column mapping was provided", {}};
    }
    return columns;
}

std::string duplicateKey(CsvRecordKind kind, const CsvRecordFields& fields)
{
    const auto value = [&fields](const std::string& name) -> std::string {
        for (const auto& field : fields) {
            if (field.first == name) {
                return field.second;
            }
        }
        return {};
    };
    switch (kind) {
    case CsvRecordKind::Responsibility: return "title:" + value("title");
    case CsvRecordKind::Participant: {
        const std::string email = value("email");
        return "participant:" + (email.empty() ? value("name") : email);
    }
    case CsvRecordKind::Availability:
        return "availability:" + value("participantId") + ":" + value("startsAt") + ":" + value("endsAt");
    case CsvRecordKind::GradeRecord:
        return "grade:" + value("courseId") + ":" + value("assessmentId") + ":" + value("recordedAt");
    case CsvRecordKind::Assessment:
        return "assessment:" + value("courseId") + ":" + value("title") + ":" + value("dueAt");
    case CsvRecordKind::CalendarEntry:
        return "event:" + value("title") + ":" + value("startsAt") + ":" + value("endsAt");
    case CsvRecordKind::Resource:
        return "resource:" + value("name");
    case CsvRecordKind::HistoricalSession:
        return "session:" + value("responsibilityId") + ":" + value("startedAt");
    }
    return {};
}

} // namespace

Result<CsvRecordPreview> previewRecords(const CsvTable& table, const CsvRecordImportOptions& options,
                                        std::size_t limit)
{
    const std::vector<CsvFieldSpec> specs = csvFieldsFor(options.kind);
    Result<std::vector<RecordColumn>> resolved = resolveRecordMapping(table.header, options, specs);
    if (!resolved) {
        return resolved.error();
    }

    CsvRecordPreview preview;
    preview.header = table.header;
    for (const CsvFieldSpec& spec : specs) {
        preview.targetFields.push_back(spec.name);
    }

    std::set<std::string> keys;
    for (const CsvRecordFields& stored : options.existing) {
        const std::string key = duplicateKey(options.kind, stored);
        if (!key.empty()) {
            keys.insert(key);
        }
    }
    preview.totalDataRows = table.rows.size();
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        const std::size_t rowNumber = (table.hasHeader ? 2 : 1) + i;
        const std::vector<std::string>& row = table.rows[i];

        CsvRecordRow record;
        record.rowNumber = rowNumber;
        std::map<std::string, std::string> values;
        for (const RecordColumn& column : resolved.value()) {
            const std::string raw = column.index < row.size() ? row[column.index] : std::string{};
            if (isMissingToken(raw, options.missingTokens)
                && options.missingPolicy != CsvMissingPolicy::Literal) {
                continue;
            }
            if (options.missingPolicy == CsvMissingPolicy::Literal
                && isMissingToken(raw, options.missingTokens)) {
                record.issues.push_back(CsvRowIssue{rowNumber, column.spec->name,
                                                    "value '" + trim(raw) + "' is a declared missing token",
                                                    CsvRowIssue::Severity::Error});
                continue;
            }
            Result<std::string> normalised = normaliseField(*column.spec, raw, options);
            if (!normalised) {
                record.issues.push_back(CsvRowIssue{rowNumber, column.spec->name,
                                                    normalised.error().message,
                                                    CsvRowIssue::Severity::Error});
                continue;
            }
            values[column.spec->name] = normalised.value();
        }

        for (const CsvFieldSpec& spec : specs) {
            if (spec.required && values.find(spec.name) == values.end()) {
                record.issues.push_back(CsvRowIssue{rowNumber, spec.name, "required value is missing",
                                                    CsvRowIssue::Severity::Error});
            }
        }

        // Cross-field checks.
        if (options.kind == CsvRecordKind::Availability || options.kind == CsvRecordKind::CalendarEntry) {
            const auto starts = values.find("startsAt");
            const auto ends = values.find("endsAt");
            if (starts != values.end() && ends != values.end() && ends->second <= starts->second) {
                record.issues.push_back(CsvRowIssue{rowNumber, "endsAt", "end must be after start",
                                                    CsvRowIssue::Severity::Error});
            }
        }
        if (options.kind == CsvRecordKind::HistoricalSession) {
            const auto starts = values.find("startedAt");
            const auto ends = values.find("endedAt");
            if (starts != values.end() && ends != values.end() && ends->second < starts->second) {
                record.issues.push_back(CsvRowIssue{rowNumber, "endedAt", "end must not precede start",
                                                    CsvRowIssue::Severity::Error});
            }
        }
        if (options.kind == CsvRecordKind::GradeRecord) {
            const auto possible = values.find("pointsPossible");
            if (possible != values.end()) {
                const auto number = parseNumber(possible->second);
                if (number && *number <= 0) {
                    record.issues.push_back(CsvRowIssue{rowNumber, "pointsPossible",
                                                        "points possible must be positive",
                                                        CsvRowIssue::Severity::Error});
                }
            }
        }

        for (const CsvFieldSpec& spec : specs) {
            const auto found = values.find(spec.name);
            if (found != values.end()) {
                record.fields.emplace_back(found->first, found->second);
            }
        }

        const bool invalid = hasError(record.issues);
        if (invalid) {
            ++preview.invalidRows;
        }
        const std::string key = duplicateKey(options.kind, record.fields);
        if (!invalid && !key.empty()) {
            if (!keys.insert(key).second) {
                record.duplicate = true;
                ++preview.duplicateRows;
            }
        }
        if (preview.rows.size() < limit) {
            preview.rows.push_back(std::move(record));
        }
    }
    return preview;
}

std::string exportRecords(CsvRecordKind kind, const std::vector<CsvRecordFields>& records,
                          const CsvExportOptions& options)
{
    const std::vector<CsvFieldSpec> specs = csvFieldsFor(kind);
    std::vector<std::vector<std::string>> rows;
    if (options.includeHeader) {
        std::vector<std::string> header;
        for (const CsvFieldSpec& spec : specs) {
            header.push_back(spec.name);
        }
        rows.push_back(std::move(header));
    }
    for (const CsvRecordFields& record : records) {
        std::vector<std::string> row;
        for (const CsvFieldSpec& spec : specs) {
            std::string value;
            for (const auto& field : record) {
                if (field.first == spec.name) {
                    value = field.second;
                    break;
                }
            }
            row.push_back(value);
        }
        rows.push_back(std::move(row));
    }
    return writeCsvRows(rows, options.format, options.protectFormulas);
}

} // namespace equilorien::interoperability
