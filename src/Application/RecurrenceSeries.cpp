#include "Application/RecurrenceSeries.h"

#include "Application/Workspace.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace equilorien::application {

namespace {

constexpr const char* kVersion = "v1";
constexpr const char* kPreferencePrefix = "calendar/series/";

const char* frequencyName(scheduling::RecurrenceFrequency frequency)
{
    switch (frequency) {
    case scheduling::RecurrenceFrequency::Daily: return "daily";
    case scheduling::RecurrenceFrequency::Weekly: return "weekly";
    case scheduling::RecurrenceFrequency::Monthly: return "monthly";
    case scheduling::RecurrenceFrequency::Yearly: return "yearly";
    }
    return "weekly";
}

std::optional<scheduling::RecurrenceFrequency> frequencyFrom(const std::string& name)
{
    if (name == "daily") {
        return scheduling::RecurrenceFrequency::Daily;
    }
    if (name == "weekly") {
        return scheduling::RecurrenceFrequency::Weekly;
    }
    if (name == "monthly") {
        return scheduling::RecurrenceFrequency::Monthly;
    }
    if (name == "yearly") {
        return scheduling::RecurrenceFrequency::Yearly;
    }
    return std::nullopt;
}

std::optional<int> parseInt(const std::string& text)
{
    int value = 0;
    const auto [pointer, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || pointer != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::string formatTime(const core::LocalTime& time)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", time.hour, time.minute, time.second);
    return buffer;
}

std::optional<core::LocalTime> parseTime(const std::string& text)
{
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (std::sscanf(text.c_str(), "%d:%d:%d", &hour, &minute, &second) < 2) {
        return std::nullopt;
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
        return std::nullopt;
    }
    return core::LocalTime{hour, minute, second};
}

std::vector<std::string> split(const std::string& text, char separator)
{
    std::vector<std::string> parts;
    std::string current;
    for (const char character : text) {
        if (character == separator) {
            parts.push_back(current);
            current.clear();
        } else {
            current.push_back(character);
        }
    }
    parts.push_back(current);
    return parts;
}

std::string joinDates(const std::vector<core::LocalDate>& dates)
{
    std::string text;
    for (const auto& date : dates) {
        if (!text.empty()) {
            text.push_back(',');
        }
        text += date.toIsoString();
    }
    return text;
}

std::string eventPreferenceKey(const std::string& eventId) { return std::string(kPreferencePrefix) + eventId; }

} // namespace

std::string RecurrenceSeries::encode() const
{
    std::string text = std::string(kVersion) + ";event=" + eventId + ";start=" + seriesStart.toIsoString() +
                       ";length=" + std::to_string(static_cast<long long>(length.seconds())) +
                       ";freq=" + frequencyName(rule.frequency) + ";interval=" + std::to_string(rule.interval) +
                       ";time=" + formatTime(rule.timeOfDay) + ";tz=" + rule.timeZoneId +
                       ";count=" + std::to_string(rule.countLimit) + ";monthlyDay=" + std::to_string(rule.monthlyDay);

    text += ";weekdays=";
    for (std::size_t index = 0; index < rule.weekdays.size(); ++index) {
        if (index != 0) {
            text.push_back(',');
        }
        text += std::to_string(rule.weekdays[index]);
    }
    if (rule.until) {
        text += ";until=" + rule.until->toIsoString();
    }
    text += ";ex=" + joinDates(rule.exceptions);
    text += ";ov=";
    bool first = true;
    for (const auto& [nominal, moved] : rule.overrides) {
        if (!first) {
            text.push_back(',');
        }
        first = false;
        text += nominal.toIsoString() + ">" + moved.toIsoString();
    }
    return text;
}

std::optional<RecurrenceSeries> RecurrenceSeries::decode(const std::string& text)
{
    const std::vector<std::string> parts = split(text, ';');
    if (parts.empty() || parts.front() != kVersion) {
        return std::nullopt;
    }
    std::map<std::string, std::string> values;
    for (std::size_t index = 1; index < parts.size(); ++index) {
        const std::size_t equals = parts[index].find('=');
        if (equals == std::string::npos) {
            return std::nullopt;
        }
        values[parts[index].substr(0, equals)] = parts[index].substr(equals + 1);
    }

    RecurrenceSeries series;
    series.eventId = values["event"];
    const auto start = core::LocalDate::parseIso(values["start"]);
    if (series.eventId.empty() || !start) {
        return std::nullopt;
    }
    series.seriesStart = *start;

    if (const auto lengthSeconds = parseInt(values["length"])) {
        series.length = core::Duration(std::chrono::seconds(*lengthSeconds));
    }
    const auto frequency = frequencyFrom(values["freq"]);
    if (!frequency) {
        return std::nullopt;
    }
    series.rule.frequency = *frequency;
    series.rule.interval = std::max(1, parseInt(values["interval"]).value_or(1));
    series.rule.timeZoneId = values["tz"];
    series.rule.countLimit = std::max(0, parseInt(values["count"]).value_or(0));
    series.rule.monthlyDay = parseInt(values["monthlyDay"]).value_or(0);
    if (const auto time = parseTime(values["time"])) {
        series.rule.timeOfDay = *time;
    }
    if (!values["weekdays"].empty()) {
        for (const std::string& weekday : split(values["weekdays"], ',')) {
            if (const auto value = parseInt(weekday)) {
                series.rule.weekdays.push_back(*value);
            }
        }
    }
    if (!values["until"].empty()) {
        series.rule.until = core::LocalDate::parseIso(values["until"]);
    }
    if (!values["ex"].empty()) {
        for (const std::string& date : split(values["ex"], ',')) {
            if (auto parsed = core::LocalDate::parseIso(date)) {
                series.rule.exceptions.push_back(*parsed);
            }
        }
    }
    if (!values["ov"].empty()) {
        for (const std::string& pair : split(values["ov"], ',')) {
            const std::size_t arrow = pair.find('>');
            if (arrow == std::string::npos) {
                continue;
            }
            const auto nominal = core::LocalDate::parseIso(pair.substr(0, arrow));
            const auto moved = core::LocalDate::parseIso(pair.substr(arrow + 1));
            if (nominal && moved) {
                series.rule.overrides[*nominal] = *moved;
            }
        }
    }
    return series;
}

core::Result<std::vector<scheduling::RecurrenceOccurrence>> expandSeries(const RecurrenceSeries& series,
                                                                         const core::TimeZoneConverter& converter,
                                                                         const scheduling::ExpansionLimits& limits)
{
    if (series.rule.timeZoneId.empty()) {
        return core::Error{core::ErrorCode::InvalidArgument, "the series has no time zone", "recurrence series"};
    }
    return scheduling::expandRecurrence(series.rule, series.seriesStart, series.length, converter, limits);
}

core::Status excludeOccurrence(RecurrenceSeries& series, core::LocalDate nominal)
{
    series.rule.overrides.erase(nominal);
    if (std::find(series.rule.exceptions.begin(), series.rule.exceptions.end(), nominal) ==
        series.rule.exceptions.end()) {
        series.rule.exceptions.push_back(nominal);
    }
    return {};
}

core::Status moveOccurrence(RecurrenceSeries& series, core::LocalDate nominal, core::LocalDate movedTo)
{
    series.rule.exceptions.erase(std::remove(series.rule.exceptions.begin(), series.rule.exceptions.end(), nominal),
                                 series.rule.exceptions.end());
    for (const auto& [date, moved] : series.rule.overrides) {
        if (date != nominal && moved == movedTo) {
            return core::Status{core::makeError(
                core::ErrorCode::Conflict, "another occurrence is already moved to that date", "recurrence series")};
        }
    }
    series.rule.overrides[nominal] = movedTo;
    return {};
}

core::Status restoreOccurrence(RecurrenceSeries& series, core::LocalDate nominal)
{
    series.rule.exceptions.erase(std::remove(series.rule.exceptions.begin(), series.rule.exceptions.end(), nominal),
                                 series.rule.exceptions.end());
    series.rule.overrides.erase(nominal);
    return {};
}

core::Status saveRecurrenceSeries(Workspace& workspace, const RecurrenceSeries& series)
{
    if (workspace.readOnly()) {
        return core::Status{
            core::makeError(core::ErrorCode::Conflict, "the workspace is read-only", "recurrence series")};
    }
    return workspace.setPreference(eventPreferenceKey(series.eventId), series.encode());
}

core::Result<std::optional<RecurrenceSeries>> loadRecurrenceSeries(Workspace& workspace, const std::string& eventId)
{
    const auto stored = workspace.preference(eventPreferenceKey(eventId), "");
    if (!stored) {
        return stored.error();
    }
    if (stored.value().empty()) {
        return std::optional<RecurrenceSeries>{};
    }
    auto series = RecurrenceSeries::decode(stored.value());
    if (!series) {
        return core::Error{core::ErrorCode::Validation, "the stored recurrence series is not readable", eventId};
    }
    return std::optional<RecurrenceSeries>{std::move(series)};
}

core::Status removeRecurrenceSeries(Workspace& workspace, const std::string& eventId)
{
    return workspace.setPreference(eventPreferenceKey(eventId), "");
}

} // namespace equilorien::application
