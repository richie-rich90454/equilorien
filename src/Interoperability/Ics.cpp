#include "Interoperability/Ics.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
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

std::string upper(std::string_view text)
{
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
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

bool isPropertyName(std::string_view name)
{
    if (name.empty()) {
        return false;
    }
    for (const char c : name) {
        const bool valid = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
        if (!valid) {
            return false;
        }
    }
    return true;
}

std::vector<std::string> splitOutsideQuotes(std::string_view input, char separator)
{
    std::vector<std::string> parts;
    std::string current;
    bool quoted = false;
    for (const char c : input) {
        if (c == '"') {
            quoted = !quoted;
            current.push_back(c);
        } else if (c == separator && !quoted) {
            parts.push_back(std::move(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    parts.push_back(std::move(current));
    return parts;
}

std::string unquoteParameter(std::string value)
{
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
        return value.substr(1, value.size() - 2);
    }
    return value;
}

const std::vector<std::string>* findParameter(
    const std::vector<std::pair<std::string, std::vector<std::string>>>& parameters,
    std::string_view name)
{
    for (const auto& [key, values] : parameters) {
        if (key == name) {
            return &values;
        }
    }
    return nullptr;
}

void addDiagnostic(std::vector<IcsDiagnostic>& diagnostics, IcsDiagnostic::Severity severity,
                   const std::string& context, std::string message)
{
    diagnostics.push_back(IcsDiagnostic{severity, context, std::move(message)});
}

Error resourceError(std::string message)
{
    return Error{ErrorCode::ResourceExhausted, std::move(message), {}};
}

void addUnique(std::vector<std::string>& list, const std::string& value)
{
    if (!value.empty() && std::find(list.begin(), list.end(), value) == list.end()) {
        list.push_back(value);
    }
}

std::optional<core::LocalDate> parseBasicDate(std::string_view digits)
{
    if (digits.size() != 8) {
        return std::nullopt;
    }
    for (const char c : digits) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
    }
    const std::string iso = std::string(digits.substr(0, 4)) + "-" + std::string(digits.substr(4, 2)) + "-"
        + std::string(digits.substr(6, 2));
    return core::LocalDate::parseIso(iso);
}

std::optional<core::LocalTime> parseBasicTime(std::string_view digits)
{
    if (digits.size() != 6) {
        return std::nullopt;
    }
    for (const char c : digits) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
    }
    const int hour = (digits[0] - '0') * 10 + (digits[1] - '0');
    const int minute = (digits[2] - '0') * 10 + (digits[3] - '0');
    const int second = (digits[4] - '0') * 10 + (digits[5] - '0');
    if (hour > 23 || minute > 59 || second > 59) {
        return std::nullopt;
    }
    return core::LocalTime{hour, minute, second};
}

std::string formatBasicDate(const core::LocalDate& date)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%04d%02d%02d", date.year, date.month, date.day);
    return buffer;
}

std::string formatBasicTime(const core::LocalTime& time)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d%02d%02d", time.hour, time.minute, time.second);
    return buffer;
}

std::optional<IcsProperty> parseContentLine(std::string_view line, std::string& error)
{
    std::size_t colon = std::string::npos;
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') {
            quoted = !quoted;
        } else if (line[i] == ':' && !quoted) {
            colon = i;
            break;
        }
    }
    if (colon == std::string::npos) {
        error = "content line has no ':' separator";
        return std::nullopt;
    }

    const std::vector<std::string> headParts = splitOutsideQuotes(line.substr(0, colon), ';');
    if (headParts.empty() || headParts[0].empty()) {
        error = "content line has no property name";
        return std::nullopt;
    }

    IcsProperty property;
    property.name = upper(headParts[0]);
    if (!isPropertyName(property.name)) {
        error = "invalid property name '" + property.name + "'";
        return std::nullopt;
    }

    for (std::size_t i = 1; i < headParts.size(); ++i) {
        const std::string& part = headParts[i];
        if (part.empty()) {
            continue;
        }
        const std::size_t equals = part.find('=');
        std::string parameterName;
        std::vector<std::string> values;
        if (equals == std::string::npos) {
            parameterName = upper(part);
        } else {
            parameterName = upper(std::string_view(part).substr(0, equals));
            for (std::string piece : splitOutsideQuotes(std::string_view(part).substr(equals + 1), ',')) {
                values.push_back(unquoteParameter(std::move(piece)));
            }
        }
        if (!isPropertyName(parameterName)) {
            error = "invalid parameter name in content line";
            return std::nullopt;
        }
        property.parameters.emplace_back(std::move(parameterName), std::move(values));
    }

    property.value = std::string(line.substr(colon + 1));
    return property;
}

core::Result<IcsDateTime> parseDateTimeValue(
    std::string_view raw,
    const std::vector<std::pair<std::string, std::vector<std::string>>>& parameters,
    const IcsImportOptions& options,
    std::vector<IcsDiagnostic>& diagnostics,
    const std::string& context)
{
    IcsDateTime value;
    if (const auto* valueType = findParameter(parameters, "VALUE"); valueType != nullptr && !valueType->empty()) {
        if (iequals((*valueType)[0], "DATE")) {
            value.dateOnly = true;
        }
    }
    if (const auto* tzid = findParameter(parameters, "TZID"); tzid != nullptr && !tzid->empty()) {
        value.timeZoneId = (*tzid)[0];
    }

    if (raw.size() == 8) {
        value.dateOnly = true;
    }

    if (value.dateOnly) {
        if (raw.size() != 8) {
            return Error{ErrorCode::Parse, "VALUE=DATE requires a YYYYMMDD value", context};
        }
        const auto date = parseBasicDate(raw);
        if (!date) {
            return Error{ErrorCode::Parse, "invalid DATE value '" + std::string(raw) + "'", context};
        }
        value.date = *date;
        value.time = {};
        return value;
    }

    if (raw.size() != 15 && raw.size() != 16) {
        return Error{ErrorCode::Parse, "invalid DATE-TIME value '" + std::string(raw) + "' (expected YYYYMMDDTHHMMSS[Z])", context};
    }
    if (raw[8] != 'T') {
        return Error{ErrorCode::Parse, "invalid DATE-TIME value '" + std::string(raw) + "' (missing 'T')", context};
    }
    const auto date = parseBasicDate(raw.substr(0, 8));
    const auto time = parseBasicTime(raw.substr(9, 6));
    if (!date || !time) {
        return Error{ErrorCode::Parse, "invalid DATE-TIME value '" + std::string(raw) + "'", context};
    }
    value.date = *date;
    value.time = *time;

    if (raw.size() == 16) {
        if (raw[15] != 'Z') {
            return Error{ErrorCode::Parse, "invalid DATE-TIME suffix in '" + std::string(raw) + "'", context};
        }
        value.utc = true;
        if (!value.timeZoneId.empty()) {
            addDiagnostic(diagnostics, IcsDiagnostic::Severity::Warning, context,
                          "TZID is ignored for a UTC DATE-TIME value ending in 'Z'");
            value.timeZoneId.clear();
        }
        const std::int64_t seconds = date->toEpochDays() * 86400 + time->hour * 3600 + time->minute * 60 + time->second;
        value.instant = core::Instant(std::chrono::seconds(seconds));
        return value;
    }

    if (value.timeZoneId.empty()) {
        value.floating = true;
    }
    const std::string zone = !value.timeZoneId.empty() ? value.timeZoneId : options.floatingTimeZone;
    if (zone.empty()) {
        addDiagnostic(diagnostics, IcsDiagnostic::Severity::Warning, context,
                      "floating DATE-TIME has no time zone; kept as wall-clock time");
        return value;
    }
    if (options.timeZoneConverter == nullptr) {
        addDiagnostic(diagnostics, IcsDiagnostic::Severity::Error, context,
                      "cannot resolve time zone '" + zone + "': no time zone converter was provided");
        return value;
    }
    if (!options.timeZoneConverter->isValidZone(zone)) {
        addDiagnostic(diagnostics, IcsDiagnostic::Severity::Error, context,
                      "unknown time zone '" + zone + "'; the value was not reinterpreted as UTC");
        return value;
    }
    const auto instant = options.timeZoneConverter->toInstant(core::ZonedDateTime{*date, *time, zone});
    if (!instant) {
        addDiagnostic(diagnostics, IcsDiagnostic::Severity::Error, context,
                      "local time does not exist in time zone '" + zone + "' (DST gap)");
        return value;
    }
    value.instant = *instant;
    return value;
}

std::optional<core::Duration> parseIcsDuration(std::string_view value)
{
    std::size_t i = 0;
    bool negative = false;
    if (i < value.size() && (value[i] == '-' || value[i] == '+')) {
        negative = value[i] == '-';
        ++i;
    }
    if (i >= value.size() || value[i] != 'P') {
        return std::nullopt;
    }
    ++i;

    std::int64_t total = 0;
    bool inTime = false;
    bool any = false;
    while (i < value.size()) {
        if (value[i] == 'T') {
            inTime = true;
            ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < value.size() && value[i] >= '0' && value[i] <= '9') {
            ++i;
        }
        if (start == i || i >= value.size()) {
            return std::nullopt;
        }
        std::int64_t number = 0;
        const auto [pointer, error] = std::from_chars(value.data() + start, value.data() + i, number);
        if (error != std::errc() || pointer != value.data() + i) {
            return std::nullopt;
        }
        const char unit = value[i++];
        switch (unit) {
        case 'W': total += number * 7 * 86400; break;
        case 'D': total += number * 86400; break;
        case 'H':
            if (!inTime) {
                return std::nullopt;
            }
            total += number * 3600;
            break;
        case 'M':
            if (!inTime) {
                return std::nullopt;
            }
            total += number * 60;
            break;
        case 'S':
            if (!inTime) {
                return std::nullopt;
            }
            total += number;
            break;
        default:
            return std::nullopt;
        }
        any = true;
    }
    if (!any) {
        return std::nullopt;
    }
    return core::Duration::fromSeconds(negative ? -total : total);
}

std::string formatIcsDuration(core::Duration duration)
{
    std::int64_t seconds = duration.seconds();
    std::string out;
    if (seconds < 0) {
        out.push_back('-');
        seconds = -seconds;
    }
    out.push_back('P');
    const std::int64_t days = seconds / 86400;
    seconds %= 86400;
    if (days > 0) {
        out += std::to_string(days) + "D";
    }
    if (seconds > 0) {
        out.push_back('T');
        const std::int64_t hours = seconds / 3600;
        seconds %= 3600;
        const std::int64_t minutes = seconds / 60;
        seconds %= 60;
        if (hours > 0) {
            out += std::to_string(hours) + "H";
        }
        if (minutes > 0) {
            out += std::to_string(minutes) + "M";
        }
        if (seconds > 0) {
            out += std::to_string(seconds) + "S";
        }
    }
    if (out == "P" || out == "-P") {
        out += "T0S";
    }
    return out;
}

IcsRecurrenceRule parseRecurrenceRule(const IcsProperty& property)
{
    IcsRecurrenceRule rule;
    rule.property = property;
    static const std::set<std::string> kSupported = {
        "FREQ", "INTERVAL", "COUNT", "UNTIL", "BYDAY", "BYMONTHDAY", "BYMONTH", "BYSETPOS", "WKST"};

    for (const std::string& part : splitOutsideQuotes(property.value, ';')) {
        if (part.empty()) {
            continue;
        }
        const std::size_t equals = part.find('=');
        if (equals == std::string::npos) {
            rule.unsupportedParts.push_back(part);
            continue;
        }
        std::string key = upper(std::string_view(part).substr(0, equals));
        std::string value = part.substr(equals + 1);
        if (key == "FREQ") {
            rule.frequency = upper(value);
        }
        if (kSupported.find(key) == kSupported.end()) {
            rule.unsupportedParts.push_back(key);
        }
        rule.parts.emplace_back(std::move(key), std::move(value));
    }
    if (rule.frequency.empty()) {
        rule.unsupportedParts.push_back("FREQ(missing)");
    }
    return rule;
}

IcsRecurrenceDate parseRecurrenceDate(const IcsProperty& property, const IcsImportOptions& options,
                                      std::vector<IcsDiagnostic>& diagnostics, const std::string& context)
{
    IcsRecurrenceDate result;
    result.property = property;
    const auto* valueType = findParameter(property.parameters, "VALUE");
    const bool period = valueType != nullptr && !valueType->empty() && iequals((*valueType)[0], "PERIOD");

    for (const std::string& piece : splitOutsideQuotes(property.value, ',')) {
        if (period || piece.find('/') != std::string::npos) {
            addDiagnostic(diagnostics, IcsDiagnostic::Severity::Warning, context,
                          "PERIOD recurrence value is preserved but not interpreted");
            continue;
        }
        Result<IcsDateTime> parsed = parseDateTimeValue(piece, property.parameters, options, diagnostics, context);
        if (!parsed) {
            addDiagnostic(diagnostics, IcsDiagnostic::Severity::Error, context, parsed.error().describe());
            continue;
        }
        result.dates.push_back(parsed.take());
    }
    return result;
}

std::string stableUid(const IcsEvent& event)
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
    mix(event.summary);
    mix(event.start.date.toIsoString());
    mix(std::to_string(event.start.time.hour) + ":" + std::to_string(event.start.time.minute));
    mix(event.location);
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(hash));
    return std::string("equilorien-") + buffer + "@equilorien.local";
}

std::string formatProperty(const IcsProperty& property)
{
    std::string out = property.name;
    for (const auto& [name, values] : property.parameters) {
        out.push_back(';');
        out += name;
        if (!values.empty()) {
            out.push_back('=');
            for (std::size_t i = 0; i < values.size(); ++i) {
                if (i > 0) {
                    out.push_back(',');
                }
                const bool needsQuotes = values[i].find_first_of(";:,") != std::string::npos;
                if (needsQuotes) {
                    out.push_back('"');
                    out += values[i];
                    out.push_back('"');
                } else {
                    out += values[i];
                }
            }
        }
    }
    out.push_back(':');
    out += property.value;
    return out;
}

std::string formatDateTimeProperty(const std::string& name, const IcsDateTime& value)
{
    std::string out = name;
    if (value.dateOnly) {
        out += ";VALUE=DATE:";
        out += formatBasicDate(value.date);
        return out;
    }
    if (!value.utc && !value.timeZoneId.empty()) {
        out += ";TZID=";
        if (value.timeZoneId.find_first_of(";:,") != std::string::npos) {
            out.push_back('"');
            out += value.timeZoneId;
            out.push_back('"');
        } else {
            out += value.timeZoneId;
        }
    }
    out.push_back(':');
    out += formatBasicDate(value.date);
    out.push_back('T');
    out += formatBasicTime(value.time);
    if (value.utc) {
        out.push_back('Z');
    }
    return out;
}

std::size_t utf8Length(unsigned char lead)
{
    if (lead < 0x80) {
        return 1;
    }
    if (lead >= 0xC2 && lead <= 0xDF) {
        return 2;
    }
    if (lead >= 0xE0 && lead <= 0xEF) {
        return 3;
    }
    if (lead >= 0xF0 && lead <= 0xF4) {
        return 4;
    }
    return 1;
}

} // namespace

// ---------------------------------------------------------------------------
// IcsProperty
// ---------------------------------------------------------------------------

const std::vector<std::string>* IcsProperty::parameter(std::string_view parameterName) const
{
    return findParameter(parameters, parameterName);
}

bool IcsProperty::hasParameter(std::string_view parameterName) const
{
    return parameter(parameterName) != nullptr;
}

// ---------------------------------------------------------------------------
// Low-level helpers
// ---------------------------------------------------------------------------

std::vector<std::string> unfoldIcsLines(std::string_view text)
{
    std::vector<std::string> lines;
    std::string current;
    bool hasCurrent = false;
    std::size_t position = 0;

    while (position < text.size()) {
        std::size_t end = position;
        while (end < text.size() && text[end] != '\r' && text[end] != '\n') {
            ++end;
        }
        std::string_view line = text.substr(position, end - position);
        if (position == 0 && line.size() >= 3 && line.substr(0, 3) == "\xEF\xBB\xBF") {
            line.remove_prefix(3);
        }
        if (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
            current.append(line.substr(1));
        } else {
            if (hasCurrent) {
                lines.push_back(std::move(current));
            }
            current.assign(line);
            hasCurrent = true;
        }
        if (end < text.size()) {
            position = (text[end] == '\r' && end + 1 < text.size() && text[end + 1] == '\n') ? end + 2 : end + 1;
        } else {
            position = text.size();
        }
    }
    if (hasCurrent) {
        lines.push_back(std::move(current));
    }
    return lines;
}

std::string unescapeIcsText(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            const char next = text[i + 1];
            switch (next) {
            case 'n':
            case 'N':
                out.push_back('\n');
                ++i;
                break;
            case '\\':
                out.push_back('\\');
                ++i;
                break;
            case ';':
                out.push_back(';');
                ++i;
                break;
            case ',':
                out.push_back(',');
                ++i;
                break;
            default:
                out.push_back(text[i]);
                break;
            }
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string escapeIcsText(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case ';': out += "\\;"; break;
        case ',': out += "\\,"; break;
        case '\n': out += "\\n"; break;
        case '\r': break; // CRLF is normalized to a single \n escape
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::string foldIcsLine(std::string_view line)
{
    std::string out;
    std::size_t bytesOnLine = 0;
    std::size_t position = 0;
    while (position < line.size()) {
        const std::size_t length = std::min(utf8Length(static_cast<unsigned char>(line[position])), line.size() - position);
        if (bytesOnLine > 0 && bytesOnLine + length > 75) {
            out += "\r\n ";
            bytesOnLine = 1;
        }
        out.append(line.substr(position, length));
        bytesOnLine += length;
        position += length;
    }
    return out;
}

std::string formatIcsUtc(core::Instant instant)
{
    const std::int64_t seconds = instant.time_since_epoch().count();
    const std::int64_t days = core::floorDiv(seconds, 86400);
    const std::int64_t remainder = seconds - days * 86400;
    const core::LocalDate date = core::LocalDate::fromEpochDays(days);
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%04d%02d%02dT%02d%02d%02dZ", date.year, date.month, date.day,
                  static_cast<int>(remainder / 3600), static_cast<int>((remainder % 3600) / 60),
                  static_cast<int>(remainder % 60));
    return buffer;
}

// ---------------------------------------------------------------------------
// Import
// ---------------------------------------------------------------------------

bool IcsImportResult::hasErrors() const
{
    return errorCount() > 0;
}

std::size_t IcsImportResult::errorCount() const
{
    return static_cast<std::size_t>(std::count_if(diagnostics.begin(), diagnostics.end(), [](const IcsDiagnostic& diagnostic) {
        return diagnostic.severity == IcsDiagnostic::Severity::Error;
    }));
}

Result<IcsImportResult> importIcs(std::string_view text, const IcsImportOptions& options)
{
    if (text.size() > options.maxBytes) {
        return resourceError("iCalendar input exceeds the maximum size");
    }

    IcsImportResult result;
    const std::vector<std::string> lines = unfoldIcsLines(text);
    std::vector<std::string> stack;
    IcsEvent event;
    bool inEvent = false;
    bool hasStart = false;
    bool eventBroken = false;
    bool warnedOutside = false;
    std::size_t eventDepth = 0;
    std::size_t propertiesInEvent = 0;
    std::size_t eventsSeen = 0;
    std::string context;

    const auto collectZone = [&](const IcsDateTime& value) {
        addUnique(event.timeZoneIds, value.timeZoneId);
        addUnique(result.timeZoneIds, value.timeZoneId);
    };

    const auto finishEvent = [&]() {
        if (eventBroken) {
            addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error, context,
                          "VEVENT was not terminated correctly; skipped");
            ++result.skippedEvents;
        } else if (event.uid.empty()) {
            addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error, context,
                          "VEVENT has no UID; skipped because it cannot be reconciled");
            ++result.skippedEvents;
        } else if (!hasStart) {
            addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error, context,
                          "VEVENT has no DTSTART; skipped");
            ++result.skippedEvents;
        } else {
            if (event.dtstamp.empty()) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                              "VEVENT has no DTSTAMP");
            }
            if (event.end && event.duration) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                              "both DTEND and DURATION are present; DTEND takes precedence");
            }
            if (event.end && event.end->instant && event.start.instant && *event.end->instant < *event.start.instant) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                              "DTEND is before DTSTART");
            }
            result.events.push_back(std::move(event));
        }
        event = IcsEvent{};
        hasStart = false;
        eventBroken = false;
        propertiesInEvent = 0;
    };

    std::size_t lineNumber = 0;
    for (const std::string& line : lines) {
        ++lineNumber;
        if (line.empty()) {
            continue;
        }
        std::string parseError;
        std::optional<IcsProperty> parsed = parseContentLine(line, parseError);
        if (!parsed) {
            addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error,
                          "line " + std::to_string(lineNumber), parseError);
            continue;
        }
        IcsProperty property = std::move(*parsed);

        if (property.name == "BEGIN" || property.name == "END") {
            const std::string component = upper(trim(property.value));
            if (component.empty()) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error,
                              "line " + std::to_string(lineNumber), property.name + " has no component name");
                continue;
            }
            if (property.name == "BEGIN") {
                if (stack.size() >= 16) {
                    return resourceError("iCalendar component nesting is too deep");
                }
                stack.push_back(component);
                if (!inEvent && component == "VEVENT") {
                    if (++eventsSeen > options.maxEvents) {
                        return resourceError("iCalendar input has too many events");
                    }
                    inEvent = true;
                    eventDepth = stack.size();
                    event = IcsEvent{};
                    event.source = options.sourceName;
                    hasStart = false;
                    eventBroken = false;
                    propertiesInEvent = 0;
                    context = "VEVENT " + std::to_string(eventsSeen);
                } else if (inEvent && stack.size() > eventDepth && component != "VALARM") {
                    addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                                  "nested component " + component + " is ignored");
                }
            } else {
                if (stack.empty()) {
                    addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error,
                                  "line " + std::to_string(lineNumber), "END:" + component + " without BEGIN");
                    continue;
                }
                if (stack.back() != component) {
                    addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error,
                                  "line " + std::to_string(lineNumber),
                                  "END:" + component + " does not match BEGIN:" + stack.back());
                    if (inEvent && eventDepth == stack.size()) {
                        eventBroken = true;
                    }
                    stack.pop_back();
                    if (inEvent && eventDepth > stack.size()) {
                        finishEvent();
                        inEvent = false;
                    }
                    continue;
                }
                const bool closesEvent = inEvent && component == "VEVENT" && eventDepth == stack.size();
                stack.pop_back();
                if (closesEvent) {
                    finishEvent();
                    inEvent = false;
                }
            }
            continue;
        }

        if (!inEvent) {
            if (!warnedOutside && stack.empty()) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, "document",
                              "properties outside VCALENDAR/VEVENT are ignored");
                warnedOutside = true;
            }
            continue;
        }
        if (stack.size() > eventDepth) {
            continue; // inside a nested component (VALARM etc.)
        }
        if (++propertiesInEvent > options.maxPropertiesPerEvent) {
            return resourceError("VEVENT has too many properties");
        }

        const std::string& name = property.name;
        const std::string& raw = property.value;

        if (name == "UID") {
            event.uid = unescapeIcsText(raw);
        } else if (name == "DTSTAMP") {
            event.dtstamp = raw;
        } else if (name == "LAST-MODIFIED") {
            event.lastModified = raw;
        } else if (name == "SEQUENCE") {
            long long sequence = 0;
            const auto [pointer, error] = std::from_chars(raw.data(), raw.data() + raw.size(), sequence);
            if (error != std::errc() || pointer != raw.data() + raw.size()) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                              "invalid SEQUENCE '" + raw + "'; treated as 0");
            } else {
                event.sequence = sequence;
            }
        } else if (name == "DTSTART" || name == "DTEND") {
            Result<IcsDateTime> parsedDate = parseDateTimeValue(raw, property.parameters, options, result.diagnostics, context);
            if (!parsedDate) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error, context, parsedDate.error().describe());
            } else if (name == "DTSTART") {
                event.start = parsedDate.take();
                hasStart = true;
                collectZone(event.start);
            } else {
                event.end = parsedDate.take();
                collectZone(*event.end);
            }
        } else if (name == "DURATION") {
            const auto duration = parseIcsDuration(raw);
            if (!duration) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error, context,
                              "invalid DURATION '" + raw + "'");
            } else {
                event.duration = *duration;
            }
        } else if (name == "SUMMARY") {
            event.summary = unescapeIcsText(raw);
        } else if (name == "DESCRIPTION") {
            event.description = unescapeIcsText(raw);
        } else if (name == "LOCATION") {
            event.location = unescapeIcsText(raw);
        } else if (name == "STATUS") {
            event.status = unescapeIcsText(raw);
        } else if (name == "RRULE") {
            IcsRecurrenceRule rule = parseRecurrenceRule(property);
            addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                          "RRULE is preserved but not expanded on import");
            if (!rule.unsupportedParts.empty()) {
                std::string joined;
                for (const std::string& part : rule.unsupportedParts) {
                    addUnique(event.unsupportedParts, "RRULE:" + part);
                    joined += (joined.empty() ? "" : ", ") + part;
                }
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                              "unsupported RRULE parts preserved but not interpreted: " + joined);
            }
            event.recurrenceRules.push_back(std::move(rule));
        } else if (name == "EXDATE" || name == "RDATE") {
            IcsRecurrenceDate recurrenceDate = parseRecurrenceDate(property, options, result.diagnostics, context);
            for (const IcsDateTime& value : recurrenceDate.dates) {
                collectZone(value);
            }
            if (name == "EXDATE") {
                event.exceptionDates.push_back(std::move(recurrenceDate));
            } else {
                event.additionalDates.push_back(std::move(recurrenceDate));
            }
        } else if (name == "RECURRENCE-ID") {
            IcsRecurrenceDate recurrenceDate = parseRecurrenceDate(property, options, result.diagnostics, context);
            for (const IcsDateTime& value : recurrenceDate.dates) {
                collectZone(value);
            }
            if (event.recurrenceId) {
                addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                              "multiple RECURRENCE-ID properties; the last one is kept");
            }
            event.recurrenceId = std::move(recurrenceDate);
        } else if (name == "BEGIN" || name == "END") {
            // handled above
        } else if (options.keepUnknownProperties) {
            event.unknownProperties.push_back(std::move(property));
        } else {
            addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Warning, context,
                          "unknown property " + name + " was dropped");
        }
    }

    if (inEvent) {
        addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error, context, "unterminated VEVENT at end of input");
        ++result.skippedEvents;
    }
    if (!stack.empty()) {
        std::string open;
        for (const std::string& component : stack) {
            open += (open.empty() ? "" : " > ") + component;
        }
        addDiagnostic(result.diagnostics, IcsDiagnostic::Severity::Error, "document",
                      "unterminated component(s): " + open);
    }

    return result;
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------

std::string exportIcs(const std::vector<IcsEvent>& events, const IcsExportOptions& options)
{
    std::vector<std::string> lines;
    lines.push_back("BEGIN:VCALENDAR");
    lines.push_back("VERSION:2.0");
    lines.push_back("PRODID:" + options.prodId);
    lines.push_back("CALSCALE:GREGORIAN");
    if (!options.calendarName.empty()) {
        lines.push_back("X-WR-CALNAME:" + escapeIcsText(options.calendarName));
    }

    for (const IcsEvent& event : events) {
        lines.push_back("BEGIN:VEVENT");
        lines.push_back("UID:" + escapeIcsText(event.uid.empty() ? stableUid(event) : event.uid));

        std::string dtstamp = event.dtstamp;
        if (dtstamp.empty()) {
            if (options.dtstamp) {
                dtstamp = formatIcsUtc(*options.dtstamp);
            } else if (event.start.instant) {
                dtstamp = formatIcsUtc(*event.start.instant);
            } else {
                dtstamp = "19700101T000000Z";
            }
        }
        lines.push_back("DTSTAMP:" + dtstamp);
        if (!event.lastModified.empty()) {
            lines.push_back("LAST-MODIFIED:" + event.lastModified);
        }
        if (event.sequence != 0) {
            lines.push_back("SEQUENCE:" + std::to_string(event.sequence));
        }

        lines.push_back(formatDateTimeProperty("DTSTART", event.start));
        if (event.end) {
            lines.push_back(formatDateTimeProperty("DTEND", *event.end));
        } else if (event.duration) {
            lines.push_back("DURATION:" + formatIcsDuration(*event.duration));
        }
        if (!event.summary.empty()) {
            lines.push_back("SUMMARY:" + escapeIcsText(event.summary));
        }
        if (!event.description.empty()) {
            lines.push_back("DESCRIPTION:" + escapeIcsText(event.description));
        }
        if (!event.location.empty()) {
            lines.push_back("LOCATION:" + escapeIcsText(event.location));
        }
        if (!event.status.empty()) {
            lines.push_back("STATUS:" + escapeIcsText(event.status));
        }

        if (options.includeRecurrence) {
            for (const IcsRecurrenceRule& rule : event.recurrenceRules) {
                lines.push_back(formatProperty(rule.property));
            }
            for (const IcsRecurrenceDate& date : event.exceptionDates) {
                lines.push_back(formatProperty(date.property));
            }
            for (const IcsRecurrenceDate& date : event.additionalDates) {
                lines.push_back(formatProperty(date.property));
            }
            if (event.recurrenceId) {
                lines.push_back(formatProperty(event.recurrenceId->property));
            }
        }
        if (options.includeUnknownProperties) {
            for (const IcsProperty& property : event.unknownProperties) {
                lines.push_back(formatProperty(property));
            }
        }
        lines.push_back("END:VEVENT");
    }

    lines.push_back("END:VCALENDAR");

    std::string out;
    for (const std::string& line : lines) {
        out += foldIcsLine(line);
        out += "\r\n";
    }
    return out;
}

// ---------------------------------------------------------------------------
// Reconciliation
// ---------------------------------------------------------------------------

namespace {

IcsExistingRecord recordFor(const IcsEvent& event)
{
    IcsExistingRecord record;
    record.uid = event.uid;
    record.sequence = event.sequence;
    record.lastModified = event.lastModified;
    record.dtstamp = event.dtstamp;
    record.source = event.source;
    record.recurrenceId = event.recurrenceId ? event.recurrenceId->property.value : std::string{};
    return record;
}

std::string identityKey(const std::string& uid, const std::string& recurrenceId)
{
    return uid + '\x1f' + recurrenceId;
}

IcsReconcileAction decide(const IcsExistingRecord& existing, const IcsEvent& incoming, std::string& reason)
{
    if (incoming.sequence != existing.sequence) {
        if (incoming.sequence > existing.sequence) {
            reason = "SEQUENCE increased from " + std::to_string(existing.sequence) + " to "
                + std::to_string(incoming.sequence);
            return IcsReconcileAction::Update;
        }
        reason = "SEQUENCE " + std::to_string(incoming.sequence) + " is older than stored "
            + std::to_string(existing.sequence);
        return IcsReconcileAction::Skip;
    }
    if (!incoming.lastModified.empty() && incoming.lastModified != existing.lastModified) {
        if (existing.lastModified.empty() || incoming.lastModified > existing.lastModified) {
            reason = "LAST-MODIFIED is newer";
            return IcsReconcileAction::Update;
        }
        reason = "LAST-MODIFIED is older";
        return IcsReconcileAction::Skip;
    }
    if (!incoming.dtstamp.empty() && incoming.dtstamp != existing.dtstamp) {
        if (existing.dtstamp.empty() || incoming.dtstamp > existing.dtstamp) {
            reason = "DTSTAMP is newer";
            return IcsReconcileAction::Update;
        }
        reason = "DTSTAMP is older";
        return IcsReconcileAction::Skip;
    }
    reason = "no newer revision information";
    return IcsReconcileAction::Skip;
}

} // namespace

std::vector<IcsReconciledEvent> reconcileIcs(const std::vector<IcsEvent>& incoming, const std::vector<IcsExistingRecord>& existing)
{
    std::map<std::string, IcsExistingRecord> known;
    for (const IcsExistingRecord& record : existing) {
        if (record.uid.empty()) {
            continue;
        }
        const auto [iterator, inserted] = known.emplace(identityKey(record.uid, record.recurrenceId), record);
        if (!inserted && record.sequence > iterator->second.sequence) {
            iterator->second = record;
        }
    }

    std::vector<IcsReconciledEvent> result;
    result.reserve(incoming.size());
    for (const IcsEvent& event : incoming) {
        IcsReconciledEvent reconciled;
        reconciled.event = event;
        if (event.uid.empty()) {
            reconciled.action = IcsReconcileAction::Create;
            reconciled.reason = "event has no UID";
        } else {
            const auto iterator = known.find(identityKey(event.uid, recordFor(event).recurrenceId));
            if (iterator == known.end()) {
                reconciled.action = IcsReconcileAction::Create;
                reconciled.reason = "new UID";
                known.emplace(identityKey(event.uid, recordFor(event).recurrenceId), recordFor(event));
            } else {
                reconciled.action = decide(iterator->second, event, reconciled.reason);
                if (reconciled.action == IcsReconcileAction::Update) {
                    iterator->second = recordFor(event);
                }
            }
        }
        result.push_back(std::move(reconciled));
    }
    return result;
}

} // namespace equilorien::interoperability
