#include "Coordination/Ingestion.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

namespace equilorien::coordination {

namespace {

std::string trim(std::string_view text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string lowered(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

bool contains(const std::string& haystack, const char* needle)
{
    return haystack.find(needle) != std::string::npos;
}

// ---------------------------------------------------------------------------
// Time-of-day scanning
// ---------------------------------------------------------------------------

struct ClockToken {
    int hour{0};
    int minute{0};
    std::size_t beginPos{0};
    std::size_t endPos{0};
};

std::vector<ClockToken> scanClockTokens(const std::string& text)
{
    std::vector<ClockToken> tokens;
    std::size_t i = 0;
    while (i < text.size()) {
        if (std::isdigit(static_cast<unsigned char>(text[i])) == 0) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        int value = 0;
        int digits = 0;
        while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0 && digits < 2) {
            value = value * 10 + (text[i] - '0');
            ++i;
            ++digits;
        }
        if (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
            while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
                ++i;
            }
            continue;
        }
        int minute = 0;
        if (i + 1 < text.size() && text[i] == ':' && std::isdigit(static_cast<unsigned char>(text[i + 1])) != 0) {
            ++i;
            minute = (text[i] - '0') * 10;
            ++i;
            if (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
                minute += text[i] - '0';
                ++i;
            }
        }
        std::size_t look = i;
        while (look < text.size() && std::isspace(static_cast<unsigned char>(text[look])) != 0) {
            ++look;
        }
        int hour = value;
        bool hasMeridiem = false;
        bool isPm = false;
        if (look + 1 < text.size()) {
            const char first = static_cast<char>(std::tolower(static_cast<unsigned char>(text[look])));
            const char second = static_cast<char>(std::tolower(static_cast<unsigned char>(text[look + 1])));
            if ((first == 'a' || first == 'p') && second == 'm') {
                hasMeridiem = true;
                isPm = first == 'p';
                i = look + 2;
            }
        }
        if (hasMeridiem) {
            if (hour < 1 || hour > 12) {
                continue;
            }
            if (isPm && hour < 12) {
                hour += 12;
            } else if (!isPm && hour == 12) {
                hour = 0;
            }
        }
        if (hour > 23 || minute > 59) {
            continue;
        }
        tokens.push_back(ClockToken{hour, minute, start, i});
    }
    return tokens;
}

LocalTime toLocalTime(const ClockToken& token)
{
    return LocalTime{token.hour, token.minute, 0};
}

bool isRangeSeparator(const std::string& between)
{
    return between.find('-') != std::string::npos || between.find('\xE2') != std::string::npos // en/em dash
           || contains(between, " to ") || contains(between, "until") || contains(between, "till")
           || contains(between, "thru");
}

// ---------------------------------------------------------------------------
// Weekdays
// ---------------------------------------------------------------------------

std::optional<int> weekdayOf(const std::string& lower)
{
    static const std::array<std::pair<const char*, int>, 21> kNames{{
        {"monday", 1}, {"tuesday", 2}, {"wednesday", 3}, {"thursday", 4}, {"friday", 5}, {"saturday", 6},
        {"sunday", 7}, {"mon", 1}, {"tues", 2}, {"tue", 2}, {"wed", 3}, {"thurs", 4}, {"thur", 4},
        {"thu", 4}, {"fri", 5}, {"sat", 6}, {"sun", 7}, {"montag", 1}, {"dienstag", 2}, {"mittwoch", 3},
        {"donnerstag", 4},
    }};

    std::size_t i = 0;
    while (i < lower.size()) {
        if (std::isalpha(static_cast<unsigned char>(lower[i])) == 0) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < lower.size() && std::isalpha(static_cast<unsigned char>(lower[i])) != 0) {
            ++i;
        }
        const std::string word = lower.substr(start, i - start);
        for (const auto& entry : kNames) {
            if (word == entry.first) {
                return entry.second;
            }
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// State and reason detection
// ---------------------------------------------------------------------------

AvailabilityState detectState(const std::string& lower, bool& explicitState)
{
    explicitState = true;
    if (contains(lower, "unavailable") || contains(lower, "not available") || contains(lower, "busy")
        || contains(lower, "can't") || contains(lower, "cannot") || contains(lower, "blocked")) {
        return AvailabilityState::Unavailable;
    }
    if (contains(lower, "negotiable") || contains(lower, "maybe") || contains(lower, "could move")
        || contains(lower, "if needed")) {
        return AvailabilityState::Negotiable;
    }
    if (contains(lower, "inconvenient") || contains(lower, "not ideal") || contains(lower, "rather not")) {
        return AvailabilityState::Inconvenient;
    }
    if (contains(lower, "unconfirmed") || contains(lower, "not confirmed") || contains(lower, "tentative")) {
        return AvailabilityState::Unconfirmed;
    }
    if (contains(lower, "not sure") || contains(lower, "unsure") || contains(lower, "unknown")) {
        return AvailabilityState::Unknown;
    }
    if (contains(lower, "prefer") || contains(lower, "ideal") || contains(lower, "best")) {
        return AvailabilityState::Preferred;
    }
    if (contains(lower, "available") || contains(lower, "free") || contains(lower, "open")
        || contains(lower, "works")) {
        return AvailabilityState::Available;
    }
    explicitState = false;
    return AvailabilityState::Unknown;
}

std::string extractReason(const std::string& text)
{
    const std::string lower = lowered(text);
    for (const char* marker : {"because of", "because", "due to", "reason:"}) {
        const auto position = lower.find(marker);
        if (position != std::string::npos) {
            return trim(std::string_view(text).substr(position + std::string(marker).size()));
        }
    }
    return {};
}

std::vector<std::string> splitSegments(std::string_view text)
{
    std::string normalized(text);
    for (char& c : normalized) {
        if (c == '\n' || c == '\r' || c == ';' || c == '|') {
            c = '/';
        }
    }
    std::vector<std::string> segments;
    std::size_t start = 0;
    while (start <= normalized.size()) {
        const auto position = normalized.find('/', start);
        const std::size_t end = position == std::string::npos ? normalized.size() : position;
        std::string segment = trim(std::string_view(normalized).substr(start, end - start));
        if (!segment.empty()) {
            segments.push_back(std::move(segment));
        }
        if (position == std::string::npos) {
            break;
        }
        start = position + 1;
    }
    return segments;
}

} // namespace

// ---------------------------------------------------------------------------
// Table import
// ---------------------------------------------------------------------------

TableImportResult importTableRows(const std::vector<TableRow>& rows, const TableImportOptions& options,
                                 const TimeZoneConverter& converter)
{
    TableImportResult result;
    const std::size_t first = options.hasHeader ? 1 : 0;

    auto cell = [](const TableRow& row, int column) -> std::string {
        if (column < 0 || static_cast<std::size_t>(column) >= row.cells.size()) {
            return {};
        }
        return row.cells[static_cast<std::size_t>(column)];
    };

    auto parseClock = [](const std::string& text) -> std::optional<LocalTime> {
        const std::string value = trim(text);
        if (value.empty()) {
            return std::nullopt;
        }
        const auto colon = value.find(':');
        try {
            if (colon == std::string::npos) {
                const int hour = std::stoi(value);
                if (hour < 0 || hour > 23) {
                    return std::nullopt;
                }
                return LocalTime{hour, 0, 0};
            }
            const int hour = std::stoi(value.substr(0, colon));
            const int minute = std::stoi(value.substr(colon + 1));
            if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
                return std::nullopt;
            }
            return LocalTime{hour, minute, 0};
        } catch (...) {
            return std::nullopt;
        }
    };

    for (std::size_t index = first; index < rows.size(); ++index) {
        const TableRow& row = rows[index];
        const std::string rowLabel = "row " + std::to_string(index + 1) + ": ";
        const auto date = LocalDate::parseIso(trim(cell(row, options.dateColumn)));
        if (!date) {
            result.errors.push_back(rowLabel + "invalid date '" + cell(row, options.dateColumn) + "'");
            continue;
        }
        const auto state = parseAvailabilityState(trim(cell(row, options.stateColumn)));
        if (!state) {
            result.errors.push_back(rowLabel + "unknown state '" + cell(row, options.stateColumn) + "'");
            continue;
        }
        const std::string beginText = trim(cell(row, options.beginColumn));
        const std::string endText = trim(cell(row, options.endColumn));
        const LocalTime begin = parseClock(beginText).value_or(LocalTime{0, 0, 0});
        if (!beginText.empty() && !parseClock(beginText)) {
            result.errors.push_back(rowLabel + "invalid begin time '" + beginText + "'");
            continue;
        }
        std::optional<LocalTime> end = parseClock(endText);
        if (!endText.empty() && !end) {
            result.errors.push_back(rowLabel + "invalid end time '" + endText + "'");
            continue;
        }
        Instant beginInstant = instantAt(*date, begin, converter, options.timeZoneId);
        Instant endInstant = end ? instantAt(*date, *end, converter, options.timeZoneId)
                                 : instantAt(date->addDays(1), LocalTime{0, 0, 0}, converter, options.timeZoneId);
        if (endInstant <= beginInstant) {
            if (end) {
                result.warnings.push_back(rowLabel + "end is not after begin; using end of day");
            }
            endInstant = instantAt(date->addDays(1), LocalTime{0, 0, 0}, converter, options.timeZoneId);
        }
        const std::string note = options.noteColumn >= 0 ? trim(cell(row, options.noteColumn)) : std::string{};
        result.entries.push_back(AvailabilityEntry{Interval(beginInstant, endInstant), *state, note, false});
    }
    return result;
}

// ---------------------------------------------------------------------------
// Pasted-message parser
// ---------------------------------------------------------------------------

PastedParseResult parsePastedAvailability(std::string_view text, LocalDate weekStart)
{
    PastedParseResult result;
    const LocalDate monday = weekStart.addDays(-(weekStart.isoWeekday() - 1));

    std::optional<int> previousWeekday;
    for (const std::string& segment : splitSegments(text)) {
        const std::string lower = lowered(segment);
        std::optional<int> weekday = weekdayOf(lower);
        if (!weekday) {
            if (previousWeekday) {
                weekday = previousWeekday;
                result.warnings.push_back("segment without a weekday attached to the previous day: " + segment);
            } else {
                result.warnings.push_back("segment without a weekday skipped: " + segment);
                continue;
            }
        }
        previousWeekday = weekday;
        const LocalDate date = monday.addDays(*weekday - 1);

        bool explicitState = false;
        const AvailabilityState state = detectState(lower, explicitState);
        const std::string reason = extractReason(segment);
        const std::string source = segment;

        const std::vector<ClockToken> tokens = scanClockTokens(segment);
        struct Window {
            LocalTime begin;
            std::optional<LocalTime> end;
            bool assumedEnd{false};
            bool reordered{false};
        };
        std::vector<Window> windows;

        for (std::size_t i = 0; i + 1 < tokens.size();) {
            const std::string between = lowered(segment.substr(tokens[i].endPos, tokens[i + 1].beginPos - tokens[i].endPos));
            if (isRangeSeparator(between)) {
                LocalTime begin = toLocalTime(tokens[i]);
                LocalTime end = toLocalTime(tokens[i + 1]);
                bool reordered = false;
                if (end <= begin) {
                    std::swap(begin, end);
                    reordered = true;
                }
                windows.push_back(Window{begin, end, false, reordered});
                i += 2;
            } else {
                ++i;
            }
        }

        if (windows.empty() && !tokens.empty()) {
            const ClockToken& token = tokens.front();
            const std::string before = lowered(segment.substr(0, token.beginPos));
            const LocalTime time = toLocalTime(token);
            if (contains(before, "after") || contains(before, "from") || contains(before, "starting")) {
                windows.push_back(Window{time, LocalTime{22, 0, 0}, true, false});
            } else if (contains(before, "before") || contains(before, "until") || contains(before, "till")) {
                windows.push_back(Window{LocalTime{0, 0, 0}, time, false, false});
            } else {
                windows.push_back(Window{time, LocalTime{22, 0, 0}, true, false});
            }
        }

        if (windows.empty()) {
            if (state == AvailabilityState::Unavailable || state == AvailabilityState::Unknown
                || state == AvailabilityState::Unconfirmed) {
                windows.push_back(Window{LocalTime{0, 0, 0}, std::nullopt, false, false});
            } else {
                windows.push_back(Window{LocalTime{9, 0, 0}, LocalTime{18, 0, 0}, false, false});
            }
        }

        for (std::size_t index = 0; index < windows.size(); ++index) {
            const Window& window = windows[index];
            ExtractedInterval interval;
            interval.date = date;
            interval.state = state;
            interval.begin = window.begin;
            interval.end = window.end;
            interval.reason = reason;
            interval.sourceText = source;

            if (!explicitState) {
                if (!tokens.empty()) {
                    interval.state = AvailabilityState::Available;
                    interval.ambiguityFlags.push_back("state-assumed-available");
                } else {
                    interval.ambiguityFlags.push_back("no-state-keyword");
                }
            }
            if (window.assumedEnd) {
                interval.ambiguityFlags.push_back("end-time-assumed");
            }
            if (window.reordered) {
                interval.ambiguityFlags.push_back("range-reordered");
            }
            if (windows.size() > 1) {
                interval.ambiguityFlags.push_back("multiple-ranges");
            }
            if (tokens.empty() && explicitState && state != AvailabilityState::Unavailable
                && state != AvailabilityState::Unknown && state != AvailabilityState::Unconfirmed) {
                interval.ambiguityFlags.push_back("default-window-assumed");
            }

            double confidence = 1.0;
            if (!explicitState) {
                confidence -= 0.3;
            }
            if (window.assumedEnd) {
                confidence -= 0.2;
            }
            if (window.reordered) {
                confidence -= 0.2;
            }
            if (std::find(interval.ambiguityFlags.begin(), interval.ambiguityFlags.end(), "default-window-assumed")
                != interval.ambiguityFlags.end()) {
                confidence -= 0.3;
            }
            if (windows.size() > 1) {
                confidence -= 0.05;
            }
            interval.confidence = std::clamp(confidence, 0.1, 1.0);

            if (!explicitState && tokens.empty()) {
                interval.state = AvailabilityState::Unknown;
            }
            result.intervals.push_back(std::move(interval));
        }
    }
    return result;
}

std::vector<AvailabilityEntry> toAvailabilityEntries(const std::vector<ExtractedInterval>& extracted,
                                                    const TimeZoneConverter& converter,
                                                    const std::string& timeZoneId)
{
    std::vector<AvailabilityEntry> entries;
    for (const auto& interval : extracted) {
        if (!interval.accepted) {
            continue;
        }
        const LocalTime begin = interval.begin.value_or(LocalTime{0, 0, 0});
        const Instant beginInstant = instantAt(interval.date, begin, converter, timeZoneId);
        const Instant endInstant = interval.end
                                       ? instantAt(interval.date, *interval.end, converter, timeZoneId)
                                       : instantAt(interval.date.addDays(1), LocalTime{0, 0, 0}, converter, timeZoneId);
        if (endInstant <= beginInstant) {
            continue;
        }
        std::string note = interval.reason;
        if (!interval.ambiguityFlags.empty()) {
            if (!note.empty()) {
                note += " ";
            }
            note += "[ambiguity:";
            for (const auto& flag : interval.ambiguityFlags) {
                note += " " + flag;
            }
            note += "]";
        }
        entries.push_back(AvailabilityEntry{Interval(beginInstant, endInstant), interval.state, note, false});
    }
    return entries;
}

// ---------------------------------------------------------------------------
// External busy intervals
// ---------------------------------------------------------------------------

std::vector<NormalizedBusyInterval> StaticBusyIntervalSource::busyIntervals(Interval window) const
{
    std::vector<NormalizedBusyInterval> result;
    for (const auto& interval : intervals_) {
        if (interval.interval.overlaps(window)) {
            result.push_back(interval);
        }
    }
    return result;
}

AvailabilitySubmission ingestBusyIntervals(const ParticipantId& participant, std::string submissionId,
                                          const BusyIntervalSource& source, Interval window,
                                          std::string timeZoneId, Instant lastConfirmed)
{
    AvailabilitySubmission submission;
    submission.id = std::move(submissionId);
    submission.participant = participant;
    submission.timeZoneId = std::move(timeZoneId);
    submission.source = AvailabilitySource::ExternalIcs;
    submission.lastConfirmed = lastConfirmed;
    submission.privacy = PrivacyRestriction::Private;
    submission.shareable = false;
    submission.confirmed = true;

    if (isValidInterval(window)) {
        submission.rangeBegin = dateAt(window.begin(), core::FixedOffsetZoneConverter{}, submission.timeZoneId);
        submission.rangeEnd = dateAt(window.end(), core::FixedOffsetZoneConverter{}, submission.timeZoneId);
    }

    for (const auto& busy : source.busyIntervals(window)) {
        const auto clipped = busy.interval.intersection(window);
        if (!clipped) {
            continue;
        }
        std::string note = "busy interval from " + source.name();
        if (!busy.summary.empty()) {
            note += ": " + busy.summary;
        }
        submission.entries.push_back(AvailabilityEntry{*clipped, AvailabilityState::Unavailable, note, false});
    }
    return submission;
}

} // namespace equilorien::coordination
