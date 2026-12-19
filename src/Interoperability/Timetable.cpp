#include "Interoperability/Timetable.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>

namespace equilorien::interoperability {

namespace {

using core::Error;
using core::ErrorCode;
using core::LocalTime;
using core::Result;
using core::Status;

constexpr const char* kTimetablePreviewFormatId = "equilorien-timetable-preview";
constexpr int kTimetablePreviewSchemaVersion = 1;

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

// ---------------------------------------------------------------------------
// Text scanning
// ---------------------------------------------------------------------------

struct DayMatch {
    int weekday{1};
    std::size_t begin{0};
    std::size_t end{0};
};

std::optional<int> weekdayForWord(const std::string& word)
{
    static constexpr std::pair<const char*, int> kNames[] = {
        {"monday", 1},  {"tuesday", 2}, {"wednesday", 3}, {"thursday", 4}, {"friday", 5},
        {"saturday", 6}, {"sunday", 7}, {"mon", 1},       {"tue", 2},      {"tues", 2},
        {"wed", 3},     {"thu", 4},     {"thur", 4},      {"thurs", 4},    {"fri", 5},
        {"sat", 6},     {"sun", 7},
    };
    for (const auto& entry : kNames) {
        if (word == entry.first) {
            return entry.second;
        }
    }
    return std::nullopt;
}

std::vector<DayMatch> scanDayNames(const std::string& text)
{
    std::vector<DayMatch> matches;
    std::size_t i = 0;
    while (i < text.size()) {
        if (std::isalpha(static_cast<unsigned char>(text[i])) == 0) {
            ++i;
            continue;
        }
        const std::size_t begin = i;
        while (i < text.size() && std::isalpha(static_cast<unsigned char>(text[i])) != 0) {
            ++i;
        }
        if (const auto weekday = weekdayForWord(lowered(std::string_view(text).substr(begin, i - begin)))) {
            matches.push_back(DayMatch{*weekday, begin, i});
        }
    }
    return matches;
}

struct TimeToken {
    int hour{0};
    int minute{0};
    std::size_t begin{0};
    std::size_t end{0};
};

// Only clock forms with a colon are accepted ("8:00", "08:00", "16:30").
// Bare numbers are rejected so dates and course numbers cannot become times.
std::vector<TimeToken> scanTimeTokens(std::string_view text)
{
    std::vector<TimeToken> tokens;
    std::size_t i = 0;
    while (i < text.size()) {
        if (std::isdigit(static_cast<unsigned char>(text[i])) == 0) {
            ++i;
            continue;
        }
        const std::size_t begin = i;
        int hour = 0;
        int digits = 0;
        while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0 && digits < 2) {
            hour = hour * 10 + (text[i] - '0');
            ++i;
            ++digits;
        }
        if (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
            while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
                ++i;
            }
            continue;
        }
        if (i >= text.size() || text[i] != ':') {
            continue;
        }
        ++i;
        if (i + 1 >= text.size() || std::isdigit(static_cast<unsigned char>(text[i])) == 0
            || std::isdigit(static_cast<unsigned char>(text[i + 1])) == 0) {
            continue;
        }
        const int minute = (text[i] - '0') * 10 + (text[i + 1] - '0');
        i += 2;
        if (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
            while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
                ++i;
            }
            continue;
        }
        if (hour > 23 || minute > 59) {
            continue;
        }
        tokens.push_back(TimeToken{hour, minute, begin, i});
    }
    return tokens;
}

LocalTime toLocalTime(const TimeToken& token)
{
    return LocalTime{token.hour, token.minute, 0};
}

bool isRangeSeparator(std::string_view between)
{
    const std::string lower = lowered(between);
    return between.find('-') != std::string_view::npos || between.find('\xE2') != std::string_view::npos
           || lower.find(" to ") != std::string::npos || lower.find("until") != std::string::npos
           || lower.find("till") != std::string::npos || lower.find("thru") != std::string::npos;
}

std::string removeSpans(std::string_view text, std::vector<std::pair<std::size_t, std::size_t>> spans)
{
    std::sort(spans.begin(), spans.end());
    std::string out;
    std::size_t cursor = 0;
    for (const auto& [begin, end] : spans) {
        if (end <= cursor) {
            continue;
        }
        if (begin > cursor) {
            out.append(text.substr(cursor, begin - cursor));
        }
        cursor = std::max(cursor, end);
    }
    if (cursor < text.size()) {
        out.append(text.substr(cursor));
    }
    return trim(out);
}

bool isBareDayLabel(const std::string& text, const std::vector<DayMatch>& days)
{
    if (days.size() != 1) {
        return false;
    }
    return removeSpans(text, {{days[0].begin, days[0].end}}).empty();
}

std::vector<std::pair<std::size_t, std::size_t>> timeSpans(const std::vector<TimeToken>& times)
{
    std::vector<std::pair<std::size_t, std::size_t>> spans;
    spans.reserve(times.size());
    for (const TimeToken& token : times) {
        spans.emplace_back(token.begin, token.end);
    }
    return spans;
}

// True when a line is only clock labels and separators, i.e. a row header.
bool isBareTimeLabel(const std::string& text, const std::vector<TimeToken>& times)
{
    if (times.empty()) {
        return false;
    }
    const std::string rest = removeSpans(text, timeSpans(times));
    for (const unsigned char c : rest) {
        if (std::isspace(c) != 0) {
            continue;
        }
        if (c == '-' || c == '.' || c == ',' || c == '/' || c == ':' || c == '_') {
            continue;
        }
        if (c == 0xE2 || c == 0x80 || c == 0x93 || c == 0x94) { // UTF-8 dash bytes
            continue;
        }
        const char lower = static_cast<char>(std::tolower(c));
        if (lower == 't' || lower == 'o') {
            continue;
        }
        return false;
    }
    return true;
}

std::string formatClock(const LocalTime& time)
{
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", time.hour, time.minute);
    return buffer;
}

std::optional<LocalTime> parseClock(std::string_view text)
{
    if (text.size() != 5 || text[2] != ':') {
        return std::nullopt;
    }
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    if (!digit(text[0]) || !digit(text[1]) || !digit(text[3]) || !digit(text[4])) {
        return std::nullopt;
    }
    const int hour = (text[0] - '0') * 10 + (text[1] - '0');
    const int minute = (text[3] - '0') * 10 + (text[4] - '0');
    if (hour > 23 || minute > 59) {
        return std::nullopt;
    }
    return LocalTime{hour, minute, 0};
}

// ---------------------------------------------------------------------------
// JSON helpers
// ---------------------------------------------------------------------------

Result<std::string> requiredString(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr) {
        return Error{ErrorCode::Validation, std::string("missing required field '") + key + "'", context};
    }
    const std::string* text = field->asString();
    if (text == nullptr) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be a string", context};
    }
    return *text;
}

Result<double> numberOr(const JsonValue& object, const char* key, double fallback, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return fallback;
    }
    const std::optional<double> number = field->asNumber();
    if (!number) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be a number", context};
    }
    return *number;
}

Result<std::optional<double>> optionalConfidence(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return std::optional<double>{};
    }
    const std::optional<double> number = field->asNumber();
    if (!number) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be a number", context};
    }
    if (*number < 0.0 || *number > 1.0) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be within 0..1", context};
    }
    return std::optional<double>{*number};
}

Result<bool> optionalBool(const JsonValue& object, const char* key, bool fallback, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return fallback;
    }
    const std::optional<bool> value = field->asBoolean();
    if (!value) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be a boolean", context};
    }
    return *value;
}

Result<std::vector<std::string>> stringArray(const JsonValue& value, const char* context)
{
    if (!value.isArray()) {
        return Error{ErrorCode::Validation, "expected an array of strings", context};
    }
    std::vector<std::string> result;
    for (const JsonValue& item : *value.asArray()) {
        const std::string* text = item.asString();
        if (text == nullptr) {
            return Error{ErrorCode::Validation, "expected an array of strings", context};
        }
        result.push_back(*text);
    }
    return result;
}

Result<std::vector<std::string>> optionalStringArray(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return std::vector<std::string>{};
    }
    return stringArray(*field, context);
}

Result<std::optional<int>> optionalWeekday(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return std::optional<int>{};
    }
    const std::optional<std::int64_t> value = field->asInteger();
    if (!value || *value < 1 || *value > 7) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be a weekday 1..7", context};
    }
    return std::optional<int>{static_cast<int>(*value)};
}

Result<std::optional<LocalTime>> optionalTime(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return std::optional<LocalTime>{};
    }
    const std::string* text = field->asString();
    if (text == nullptr) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be a time string", context};
    }
    const std::optional<LocalTime> time = parseClock(*text);
    if (!time) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' is not HH:MM", context};
    }
    return std::optional<LocalTime>{*time};
}

JsonValue optionalTimeJson(const std::optional<LocalTime>& time)
{
    return time ? JsonValue(formatClock(*time)) : JsonValue();
}

JsonValue optionalNumberJson(const std::optional<double>& number)
{
    return number ? JsonValue(*number) : JsonValue();
}

JsonValue lineToJson(const OcrLine& line)
{
    JsonValue box = JsonValue::object();
    box.set("x", line.box.x);
    box.set("y", line.box.y);
    box.set("width", line.box.width);
    box.set("height", line.box.height);

    JsonValue object = JsonValue::object();
    object.set("text", line.text);
    object.set("box", std::move(box));
    object.set("confidence", optionalNumberJson(line.confidence));
    return object;
}

Result<OcrLine> lineFromJson(const JsonValue& value)
{
    if (!value.isObject()) {
        return Error{ErrorCode::Validation, "OCR line must be an object", "ocr line"};
    }
    Result<std::string> text = requiredString(value, "text", "ocr line");
    if (!text) {
        return text.error();
    }
    OcrLine line;
    line.text = text.take();
    if (const JsonValue* box = value.find("box"); box != nullptr && !box->isNull()) {
        if (!box->isObject()) {
            return Error{ErrorCode::Validation, "field 'box' must be an object", "ocr line"};
        }
        Result<double> x = numberOr(*box, "x", 0.0, "ocr line box");
        if (!x) {
            return x.error();
        }
        Result<double> y = numberOr(*box, "y", 0.0, "ocr line box");
        if (!y) {
            return y.error();
        }
        Result<double> width = numberOr(*box, "width", 0.0, "ocr line box");
        if (!width) {
            return width.error();
        }
        Result<double> height = numberOr(*box, "height", 0.0, "ocr line box");
        if (!height) {
            return height.error();
        }
        line.box = BoundingBox{x.take(), y.take(), width.take(), height.take()};
    }
    Result<std::optional<double>> confidence = optionalConfidence(value, "confidence", "ocr line");
    if (!confidence) {
        return confidence.error();
    }
    line.confidence = confidence.take();
    return line;
}

JsonValue candidateToJson(const TimetableCandidate& candidate)
{
    JsonValue ambiguity = JsonValue::array();
    for (const std::string& flag : candidate.ambiguityFlags) {
        ambiguity.push(flag);
    }

    JsonValue object = JsonValue::object();
    object.set("id", candidate.id);
    object.set("weekday", candidate.weekday ? JsonValue(*candidate.weekday) : JsonValue());
    object.set("start", optionalTimeJson(candidate.start));
    object.set("end", optionalTimeJson(candidate.end));
    object.set("title", candidate.title);
    object.set("sourceLine", candidate.sourceLine);
    object.set("confidence", optionalNumberJson(candidate.confidence));
    object.set("ambiguity", std::move(ambiguity));
    object.set("state", toString(candidate.state));
    return object;
}

Result<TimetableCandidate> candidateFromJson(const JsonValue& value)
{
    if (!value.isObject()) {
        return Error{ErrorCode::Validation, "candidate must be an object", "timetable candidate"};
    }
    TimetableCandidate candidate;
    Result<std::string> id = requiredString(value, "id", "timetable candidate");
    if (!id) {
        return id.error();
    }
    candidate.id = id.take();

    Result<std::optional<int>> weekday = optionalWeekday(value, "weekday", "timetable candidate");
    if (!weekday) {
        return weekday.error();
    }
    candidate.weekday = weekday.take();

    Result<std::optional<LocalTime>> start = optionalTime(value, "start", "timetable candidate");
    if (!start) {
        return start.error();
    }
    candidate.start = start.take();

    Result<std::optional<LocalTime>> end = optionalTime(value, "end", "timetable candidate");
    if (!end) {
        return end.error();
    }
    candidate.end = end.take();

    Result<std::string> title = requiredString(value, "title", "timetable candidate");
    if (!title) {
        return title.error();
    }
    candidate.title = title.take();

    Result<std::string> sourceLine = requiredString(value, "sourceLine", "timetable candidate");
    if (!sourceLine) {
        return sourceLine.error();
    }
    candidate.sourceLine = sourceLine.take();

    Result<std::optional<double>> confidence = optionalConfidence(value, "confidence", "timetable candidate");
    if (!confidence) {
        return confidence.error();
    }
    candidate.confidence = confidence.take();

    Result<std::vector<std::string>> ambiguity = optionalStringArray(value, "ambiguity", "timetable candidate");
    if (!ambiguity) {
        return ambiguity.error();
    }
    candidate.ambiguityFlags = ambiguity.take();

    if (const JsonValue* state = value.find("state"); state != nullptr && !state->isNull()) {
        const std::string* text = state->asString();
        if (text == nullptr) {
            return Error{ErrorCode::Validation, "field 'state' must be a string", "timetable candidate"};
        }
        const std::optional<CandidateState> parsed = parseCandidateState(*text);
        if (!parsed) {
            return Error{ErrorCode::Validation, "unknown candidate state '" + *text + "'", "timetable candidate"};
        }
        candidate.state = *parsed;
    }
    return candidate;
}

} // namespace

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

bool TimetableLayout::complete() const noexcept
{
    return !dayColumns.empty() && !timeRows.empty();
}

std::optional<int> TimetableLayout::weekdayAt(double x) const
{
    std::optional<int> found;
    for (const DayColumn& column : dayColumns) {
        if (x < column.xBegin || x > column.xEnd) {
            continue;
        }
        if (found && *found != column.weekday) {
            return std::nullopt;
        }
        found = column.weekday;
    }
    return found;
}

const TimeRow* TimetableLayout::rowAt(double y) const
{
    const TimeRow* found = nullptr;
    for (const TimeRow& row : timeRows) {
        if (y < row.yBegin || y > row.yEnd) {
            continue;
        }
        if (found != nullptr && (found->time.hour != row.time.hour || found->time.minute != row.time.minute)) {
            return nullptr;
        }
        if (found == nullptr) {
            found = &row;
        }
    }
    return found;
}

TimetableLayout detectTimetableLayout(const std::vector<OcrLine>& lines)
{
    TimetableLayout layout;
    for (const OcrLine& line : lines) {
        const std::vector<DayMatch> days = scanDayNames(line.text);
        const std::vector<TimeToken> times = scanTimeTokens(line.text);

        if (days.size() > 1) {
            layout.notes.push_back("multiple day labels on one line; column positions need user assistance: "
                                   + line.text);
            layout.requiresUserAssistance = true;
            continue;
        }
        if (days.size() == 1 && times.empty() && isBareDayLabel(line.text, days)) {
            if (line.box.width <= 0.0) {
                layout.notes.push_back("day label has no horizontal extent; column needs user assistance: " + line.text);
                layout.requiresUserAssistance = true;
            }
            layout.dayColumns.push_back(DayColumn{days[0].weekday, line.box.x, line.box.x + line.box.width});
            continue;
        }
        if (days.empty() && isBareTimeLabel(line.text, times)) {
            if (line.box.height <= 0.0) {
                layout.notes.push_back("time label has no vertical extent; row needs user assistance: " + line.text);
                layout.requiresUserAssistance = true;
            }
            layout.timeRows.push_back(
                TimeRow{toLocalTime(times.front()), line.box.y, line.box.y + line.box.height});
        }
    }

    std::sort(layout.dayColumns.begin(), layout.dayColumns.end(),
              [](const DayColumn& left, const DayColumn& right) { return left.xBegin < right.xBegin; });
    for (std::size_t i = 1; i < layout.dayColumns.size(); ++i) {
        const DayColumn& previous = layout.dayColumns[i - 1];
        const DayColumn& current = layout.dayColumns[i];
        if (previous.weekday == current.weekday) {
            layout.notes.push_back("duplicate day label; column needs user assistance");
            layout.requiresUserAssistance = true;
        } else if (current.xBegin < previous.xEnd) {
            layout.notes.push_back("overlapping day columns; column needs user assistance");
            layout.requiresUserAssistance = true;
        }
    }

    std::sort(layout.timeRows.begin(), layout.timeRows.end(),
              [](const TimeRow& left, const TimeRow& right) { return left.yBegin < right.yBegin; });
    for (std::size_t i = 1; i < layout.timeRows.size(); ++i) {
        const TimeRow& previous = layout.timeRows[i - 1];
        const TimeRow& current = layout.timeRows[i];
        const bool sameTime = previous.time.hour == current.time.hour && previous.time.minute == current.time.minute;
        if (sameTime) {
            layout.notes.push_back("duplicate time label; row needs user assistance");
            layout.requiresUserAssistance = true;
        } else if (current.yBegin < previous.yEnd) {
            layout.notes.push_back("overlapping time rows; row needs user assistance");
            layout.requiresUserAssistance = true;
        }
    }
    return layout;
}

// ---------------------------------------------------------------------------
// Candidate extraction
// ---------------------------------------------------------------------------

const char* toString(CandidateState state)
{
    switch (state) {
    case CandidateState::Proposed: return "proposed";
    case CandidateState::Confirmed: return "confirmed";
    case CandidateState::Rejected: return "rejected";
    }
    return "proposed";
}

std::optional<CandidateState> parseCandidateState(std::string_view text)
{
    if (text == "proposed") {
        return CandidateState::Proposed;
    }
    if (text == "confirmed") {
        return CandidateState::Confirmed;
    }
    if (text == "rejected") {
        return CandidateState::Rejected;
    }
    return std::nullopt;
}

bool TimetableCandidate::isAuthoritative() const noexcept
{
    return state == CandidateState::Confirmed && weekday.has_value() && start.has_value() && end.has_value()
           && *start < *end;
}

TimetableDetection recognizeTimetable(const std::vector<OcrLine>& lines, const TimetableLayout& layout)
{
    TimetableDetection detection;
    detection.notes = layout.notes;
    detection.requiresUserAssistance = layout.requiresUserAssistance;
    int nextId = 1;

    for (const OcrLine& line : lines) {
        const std::vector<DayMatch> days = scanDayNames(line.text);
        const std::vector<TimeToken> times = scanTimeTokens(line.text);

        if (isBareDayLabel(line.text, days) && times.empty()) {
            continue;
        }
        if (isBareTimeLabel(line.text, times) && days.empty()) {
            continue;
        }
        if (trim(line.text).empty()) {
            continue;
        }

        std::vector<std::string> flags;
        std::optional<int> weekday;
        if (days.size() == 1) {
            weekday = days[0].weekday;
        } else if (days.size() > 1) {
            flags.push_back("multiple-day-names");
            detection.requiresUserAssistance = true;
        } else if (const std::optional<int> column = layout.weekdayAt(line.box.x + line.box.width / 2.0)) {
            weekday = column;
            flags.push_back("weekday-from-column");
        } else {
            flags.push_back("weekday-unresolved");
            detection.requiresUserAssistance = true;
        }

        struct Range {
            TimeToken first;
            std::optional<TimeToken> second;
        };
        std::vector<Range> ranges;
        std::vector<std::pair<std::size_t, std::size_t>> spans;
        for (const DayMatch& day : days) {
            spans.emplace_back(day.begin, day.end);
        }
        for (std::size_t i = 0; i < times.size();) {
            if (i + 1 < times.size()
                && isRangeSeparator(std::string_view(line.text).substr(times[i].end,
                                                                       times[i + 1].begin - times[i].end))) {
                ranges.push_back(Range{times[i], times[i + 1]});
                spans.emplace_back(times[i].begin, times[i + 1].end);
                i += 2;
            } else {
                ranges.push_back(Range{times[i], std::nullopt});
                spans.emplace_back(times[i].begin, times[i].end);
                ++i;
            }
        }
        const std::string title = removeSpans(line.text, spans);

        const auto addCandidate = [&](std::optional<LocalTime> start, std::optional<LocalTime> end,
                                      const std::vector<std::string>& specificFlags) {
            TimetableCandidate candidate;
            candidate.id = "c" + std::to_string(nextId++);
            candidate.weekday = weekday;
            candidate.start = start;
            candidate.end = end;
            candidate.title = title;
            candidate.sourceLine = line.text;
            candidate.confidence = line.confidence;
            candidate.ambiguityFlags = flags;
            candidate.ambiguityFlags.insert(candidate.ambiguityFlags.end(), specificFlags.begin(),
                                            specificFlags.end());
            candidate.state = CandidateState::Proposed;
            detection.candidates.push_back(std::move(candidate));
        };

        if (ranges.empty()) {
            std::optional<LocalTime> rowStart;
            std::optional<LocalTime> rowEnd;
            if (const TimeRow* row = layout.rowAt(line.box.y + line.box.height / 2.0)) {
                rowStart = row->time;
                const auto index = static_cast<std::size_t>(row - layout.timeRows.data());
                if (index + 1 < layout.timeRows.size()) {
                    rowEnd = layout.timeRows[index + 1].time;
                }
            }
            if (rowStart) {
                if (rowEnd) {
                    addCandidate(rowStart, rowEnd, {"time-from-row", "end-from-next-row"});
                } else {
                    addCandidate(rowStart, std::nullopt, {"time-from-row", "end-unknown"});
                }
            } else {
                addCandidate(std::nullopt, std::nullopt, {"time-unresolved"});
            }
            detection.requiresUserAssistance = true;
            continue;
        }

        if (ranges.size() > 1) {
            detection.requiresUserAssistance = true;
            for (const Range& range : ranges) {
                LocalTime start = toLocalTime(range.first);
                if (range.second) {
                    LocalTime end = toLocalTime(*range.second);
                    std::vector<std::string> specific{"multiple-times"};
                    if (end <= start) {
                        std::swap(start, end);
                        specific.push_back("range-reordered");
                    }
                    addCandidate(start, end, specific);
                } else {
                    addCandidate(start, std::nullopt, {"multiple-times", "end-unknown"});
                }
            }
            continue;
        }

        LocalTime start = toLocalTime(ranges.front().first);
        if (!ranges.front().second) {
            detection.requiresUserAssistance = true;
            addCandidate(start, std::nullopt, {"single-time", "end-unknown"});
        } else {
            LocalTime end = toLocalTime(*ranges.front().second);
            if (end <= start) {
                std::swap(start, end);
                addCandidate(start, end, {"range-reordered"});
            } else {
                addCandidate(start, end, {});
            }
        }
    }
    return detection;
}

// ---------------------------------------------------------------------------
// Review
// ---------------------------------------------------------------------------

TimetableReview::TimetableReview(std::vector<TimetableCandidate> candidates) : candidates_(std::move(candidates)) {}

Status TimetableReview::confirm(std::size_t index)
{
    if (index >= candidates_.size()) {
        return Error{ErrorCode::NotFound, "candidate index is out of range", "timetable review"};
    }
    TimetableCandidate& candidate = candidates_[index];
    if (candidate.state == CandidateState::Rejected) {
        return Error{ErrorCode::Conflict, "rejected candidate must be edited before it can be confirmed",
                     "timetable review"};
    }
    if (!candidate.weekday || !candidate.start || !candidate.end) {
        return Error{ErrorCode::Validation, "candidate needs a weekday, start and end before it can be confirmed",
                     "timetable review"};
    }
    if (!(*candidate.start < *candidate.end)) {
        return Error{ErrorCode::Validation, "candidate end must be after start", "timetable review"};
    }
    candidate.state = CandidateState::Confirmed;
    return {};
}

Status TimetableReview::reject(std::size_t index)
{
    if (index >= candidates_.size()) {
        return Error{ErrorCode::NotFound, "candidate index is out of range", "timetable review"};
    }
    candidates_[index].state = CandidateState::Rejected;
    return {};
}

Status TimetableReview::edit(std::size_t index, TimetableCandidate updated)
{
    if (index >= candidates_.size()) {
        return Error{ErrorCode::NotFound, "candidate index is out of range", "timetable review"};
    }
    updated.id = candidates_[index].id;
    updated.state = CandidateState::Proposed;
    candidates_[index] = std::move(updated);
    return {};
}

std::vector<TimetableCandidate> TimetableReview::authoritative() const
{
    std::vector<TimetableCandidate> result;
    for (const TimetableCandidate& candidate : candidates_) {
        if (candidate.isAuthoritative()) {
            result.push_back(candidate);
        }
    }
    return result;
}

std::vector<TimetableCandidate> TimetableReview::proposed() const
{
    std::vector<TimetableCandidate> result;
    for (const TimetableCandidate& candidate : candidates_) {
        if (candidate.state == CandidateState::Proposed) {
            result.push_back(candidate);
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Preview JSON
// ---------------------------------------------------------------------------

JsonValue TimetablePreview::toJson() const
{
    JsonValue lineList = JsonValue::array();
    for (const OcrLine& line : lines) {
        lineList.push(lineToJson(line));
    }
    JsonValue candidateList = JsonValue::array();
    for (const TimetableCandidate& candidate : candidates) {
        candidateList.push(candidateToJson(candidate));
    }
    JsonValue noteList = JsonValue::array();
    for (const std::string& note : notes) {
        noteList.push(note);
    }

    JsonValue root = JsonValue::object();
    root.set("format", kTimetablePreviewFormatId);
    root.set("schemaVersion", kTimetablePreviewSchemaVersion);
    root.set("source", sourceDescription);
    root.set("engine", engineName);
    root.set("requiresUserAssistance", requiresUserAssistance);
    root.set("lines", std::move(lineList));
    root.set("candidates", std::move(candidateList));
    root.set("notes", std::move(noteList));
    return root;
}

Result<TimetablePreview> TimetablePreview::fromJson(const JsonValue& value)
{
    if (!value.isObject()) {
        return Error{ErrorCode::Validation, "preview must be a JSON object", "timetable preview"};
    }
    Result<std::string> format = requiredString(value, "format", "timetable preview");
    if (!format) {
        return format.error();
    }
    if (format.value() != kTimetablePreviewFormatId) {
        return Error{ErrorCode::Unsupported, "unexpected format id '" + format.value() + "'", "timetable preview"};
    }
    const JsonValue* version = value.find("schemaVersion");
    if (version == nullptr) {
        return Error{ErrorCode::Validation, "missing required field 'schemaVersion'", "timetable preview"};
    }
    const std::optional<std::int64_t> versionNumber = version->asInteger();
    if (!versionNumber) {
        return Error{ErrorCode::Validation, "field 'schemaVersion' must be an integer", "timetable preview"};
    }
    if (*versionNumber != kTimetablePreviewSchemaVersion) {
        return Error{ErrorCode::Unsupported, "unsupported schema version " + std::to_string(*versionNumber),
                     "timetable preview"};
    }

    TimetablePreview preview;
    Result<std::string> source = requiredString(value, "source", "timetable preview");
    if (!source) {
        return source.error();
    }
    preview.sourceDescription = source.take();
    Result<std::string> engine = requiredString(value, "engine", "timetable preview");
    if (!engine) {
        return engine.error();
    }
    preview.engineName = engine.take();

    Result<bool> assistance = optionalBool(value, "requiresUserAssistance", false, "timetable preview");
    if (!assistance) {
        return assistance.error();
    }
    preview.requiresUserAssistance = assistance.take();

    if (const JsonValue* lines = value.find("lines"); lines != nullptr && !lines->isNull()) {
        if (!lines->isArray()) {
            return Error{ErrorCode::Validation, "field 'lines' must be an array", "timetable preview"};
        }
        for (const JsonValue& item : *lines->asArray()) {
            Result<OcrLine> line = lineFromJson(item);
            if (!line) {
                return line.error();
            }
            preview.lines.push_back(line.take());
        }
    }

    if (const JsonValue* candidates = value.find("candidates"); candidates != nullptr && !candidates->isNull()) {
        if (!candidates->isArray()) {
            return Error{ErrorCode::Validation, "field 'candidates' must be an array", "timetable preview"};
        }
        for (const JsonValue& item : *candidates->asArray()) {
            Result<TimetableCandidate> candidate = candidateFromJson(item);
            if (!candidate) {
                return candidate.error();
            }
            preview.candidates.push_back(candidate.take());
        }
    }

    Result<std::vector<std::string>> notes = optionalStringArray(value, "notes", "timetable preview");
    if (!notes) {
        return notes.error();
    }
    preview.notes = notes.take();
    return preview;
}

// ---------------------------------------------------------------------------
// Pipeline
// ---------------------------------------------------------------------------

Result<TimetablePreview> ingestTimetableImage(const OcrEngine& engine, std::string_view imagePath,
                                              std::string sourceDescription)
{
    if (!engine.isAvailable()) {
        return Error{ErrorCode::Unsupported,
                     "no local OCR engine is available; install one or paste the text instead", "ocr"};
    }
    Result<OcrResult> recognized = engine.recognize(imagePath);
    if (!recognized) {
        return recognized.error();
    }
    OcrResult ocr = recognized.take();

    TimetablePreview preview;
    preview.sourceDescription = std::move(sourceDescription);
    preview.engineName = ocr.engineName;
    preview.lines = std::move(ocr.lines);

    const TimetableLayout layout = detectTimetableLayout(preview.lines);
    TimetableDetection detection = recognizeTimetable(preview.lines, layout);
    preview.candidates = std::move(detection.candidates);
    preview.notes = std::move(detection.notes);
    preview.requiresUserAssistance = detection.requiresUserAssistance;
    return preview;
}

} // namespace equilorien::interoperability
