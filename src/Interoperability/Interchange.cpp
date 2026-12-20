#include "Interoperability/Interchange.h"

#include "Core/Checked.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace equilorien::interoperability {

namespace {

using core::Error;
using core::ErrorCode;
using core::Result;

std::string formatLocalTime(const core::LocalTime& time)
{
    char buffer[16];
    if (time.second != 0) {
        std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", time.hour, time.minute, time.second);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%02d:%02d", time.hour, time.minute);
    }
    return buffer;
}

std::optional<core::LocalTime> parseLocalTime(std::string_view text)
{
    if (text.size() != 5 && text.size() != 8) {
        return std::nullopt;
    }
    if (text[2] != ':' || (text.size() == 8 && text[5] != ':')) {
        return std::nullopt;
    }
    const auto digits = [](std::string_view source, std::size_t position, std::size_t length) {
        int value = 0;
        for (std::size_t i = 0; i < length; ++i) {
            const char c = source[position + i];
            if (c < '0' || c > '9') {
                return -1;
            }
            value = value * 10 + (c - '0');
        }
        return value;
    };
    const int hour = digits(text, 0, 2);
    const int minute = digits(text, 3, 2);
    const int second = text.size() == 8 ? digits(text, 6, 2) : 0;
    if (hour < 0 || minute < 0 || second < 0 || hour > 23 || minute > 59 || second > 59) {
        return std::nullopt;
    }
    return core::LocalTime{hour, minute, second};
}

std::string formatInstant(core::Instant instant)
{
    const std::int64_t seconds = instant.time_since_epoch().count();
    const std::int64_t days = core::floorDiv(seconds, 86400);
    const std::int64_t remainder = seconds - days * 86400;
    const core::LocalDate date = core::LocalDate::fromEpochDays(days);
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%sT%02d:%02d:%02dZ", date.toIsoString().c_str(),
                  static_cast<int>(remainder / 3600), static_cast<int>((remainder % 3600) / 60),
                  static_cast<int>(remainder % 60));
    return buffer;
}

std::optional<core::Instant> parseInstant(std::string_view text)
{
    if (text.size() != 20 || text[10] != 'T' || text[19] != 'Z') {
        return std::nullopt;
    }
    const auto date = core::LocalDate::parseIso(std::string(text.substr(0, 10)));
    if (!date) {
        return std::nullopt;
    }
    const auto time = parseLocalTime(text.substr(11, 8));
    if (!time) {
        return std::nullopt;
    }
    const std::int64_t seconds = date->toEpochDays() * 86400 + time->hour * 3600 + time->minute * 60 + time->second;
    return core::Instant(std::chrono::seconds(seconds));
}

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

Result<std::string> requiredNonEmptyString(const JsonValue& object, const char* key, const char* context)
{
    Result<std::string> text = requiredString(object, key, context);
    if (!text) {
        return text.error();
    }
    if (text.value().empty()) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must not be empty", context};
    }
    return text.take();
}

Result<std::optional<std::string>> optionalString(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return std::optional<std::string>{};
    }
    const std::string* text = field->asString();
    if (text == nullptr) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be a string", context};
    }
    return std::optional<std::string>{*text};
}

Result<std::int64_t> requiredInteger(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr) {
        return Error{ErrorCode::Validation, std::string("missing required field '") + key + "'", context};
    }
    const std::optional<std::int64_t> integer = field->asInteger();
    if (!integer) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be an integer", context};
    }
    return *integer;
}

Result<std::optional<JsonValue>> optionalObject(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return std::optional<JsonValue>{};
    }
    if (!field->isObject()) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be an object", context};
    }
    return std::optional<JsonValue>{*field};
}

Result<std::optional<JsonValue>> optionalArray(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr || field->isNull()) {
        return std::optional<JsonValue>{};
    }
    if (!field->isArray()) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be an array", context};
    }
    return std::optional<JsonValue>{*field};
}

Result<JsonValue> requiredArray(const JsonValue& object, const char* key, const char* context)
{
    const JsonValue* field = object.find(key);
    if (field == nullptr) {
        return Error{ErrorCode::Validation, std::string("missing required field '") + key + "'", context};
    }
    if (!field->isArray()) {
        return Error{ErrorCode::Validation, std::string("field '") + key + "' must be an array", context};
    }
    return *field;
}

Result<core::LocalDate> requiredDate(const JsonValue& object, const char* key, const char* context)
{
    Result<std::string> text = requiredString(object, key, context);
    if (!text) {
        return text.error();
    }
    const auto date = core::LocalDate::parseIso(text.value());
    if (!date) {
        return Error{ErrorCode::Validation,
                     std::string("field '") + key + "' is not a valid ISO date: '" + text.value() + "'", context};
    }
    return *date;
}

Result<DurationUnit> readEnvelope(const JsonValue& value, const char* expectedFormat)
{
    if (!value.isObject()) {
        return Error{ErrorCode::Validation, "document must be a JSON object", "document"};
    }
    Result<std::string> format = requiredString(value, "format", "document");
    if (!format) {
        return format.error();
    }
    if (format.value() != expectedFormat) {
        return Error{ErrorCode::Unsupported,
                     "unexpected format id '" + format.value() + "' (expected '" + expectedFormat + "')", "document"};
    }
    Result<std::int64_t> version = requiredInteger(value, "schemaVersion", "document");
    if (!version) {
        return version.error();
    }
    if (version.value() != kInterchangeSchemaVersion) {
        return Error{ErrorCode::Unsupported,
                     "unsupported schema version " + std::to_string(version.value()) + " for '" + expectedFormat
                         + "' (supported: " + std::to_string(kInterchangeSchemaVersion) + ")",
                     "document"};
    }
    Result<std::string> units = requiredString(value, "units", "document");
    if (!units) {
        return units.error();
    }
    return parseDurationUnit(units.value());
}

void writeEnvelope(JsonValue& root, const char* formatId, int schemaVersion, const std::string& units)
{
    root.set("format", formatId);
    root.set("schemaVersion", schemaVersion);
    root.set("units", units);
}

} // namespace

// ---------------------------------------------------------------------------
// Units
// ---------------------------------------------------------------------------

Result<DurationUnit> parseDurationUnit(const std::string& name)
{
    if (name == "minutes") {
        return DurationUnit::Minutes;
    }
    if (name == "seconds") {
        return DurationUnit::Seconds;
    }
    return Error{ErrorCode::Unsupported, "unsupported units '" + name + "' (supported: minutes, seconds)", "document"};
}

std::string toString(DurationUnit unit)
{
    return unit == DurationUnit::Minutes ? "minutes" : "seconds";
}

core::Duration durationFromCount(double count, DurationUnit unit)
{
    const double seconds = unit == DurationUnit::Minutes ? count * 60.0 : count;
    // Counts arrive from imported documents: NaN, infinities and magnitudes
    // beyond int64 must not reach llround (undefined behaviour). The caller
    // rejects out-of-range counts; this saturates as a last line of defence.
    const std::optional<std::int64_t> rounded = core::checkedRoundToInt64(seconds);
    return core::Duration::fromSeconds(rounded.value_or(core::clampToSeconds(seconds)));
}

double countFromDuration(core::Duration duration, DurationUnit unit)
{
    if (unit == DurationUnit::Minutes) {
        return duration.minutes();
    }
    return static_cast<double>(duration.seconds());
}

// ---------------------------------------------------------------------------
// Workspace
// ---------------------------------------------------------------------------

JsonValue WorkspaceDocument::toJson() const
{
    JsonValue root = JsonValue::object();
    writeEnvelope(root, kWorkspaceFormatId, schemaVersion, units);
    if (!timeZone.empty()) {
        root.set("timeZone", timeZone);
    }
    if (!name.empty()) {
        root.set("name", name);
    }
    if (!modules.empty()) {
        JsonValue list = JsonValue::array();
        for (const std::string& module : modules) {
            list.push(module);
        }
        root.set("modules", std::move(list));
    }
    root.set("settings", settings);
    return root;
}

Result<WorkspaceDocument> WorkspaceDocument::fromJson(const JsonValue& value)
{
    Result<DurationUnit> unit = readEnvelope(value, kWorkspaceFormatId);
    if (!unit) {
        return unit.error();
    }
    WorkspaceDocument document;
    document.units = toString(unit.value());

    Result<std::optional<std::string>> timeZone = optionalString(value, "timeZone", "workspace");
    if (!timeZone) {
        return timeZone.error();
    }
    document.timeZone = timeZone.value().value_or("");

    Result<std::optional<std::string>> name = optionalString(value, "name", "workspace");
    if (!name) {
        return name.error();
    }
    document.name = name.value().value_or("");

    if (const JsonValue* modules = value.find("modules"); modules != nullptr && !modules->isNull()) {
        const JsonValue::Array* list = modules->asArray();
        if (list == nullptr) {
            return Error{ErrorCode::Validation, "field 'modules' must be an array of strings", "workspace"};
        }
        for (const JsonValue& item : *list) {
            const std::string* text = item.asString();
            if (text == nullptr) {
                return Error{ErrorCode::Validation, "field 'modules' must be an array of strings", "workspace"};
            }
            document.modules.push_back(*text);
        }
    }

    Result<std::optional<JsonValue>> settings = optionalObject(value, "settings", "workspace");
    if (!settings) {
        return settings.error();
    }
    if (settings.value()) {
        document.settings = *settings.value();
    }
    return document;
}

// ---------------------------------------------------------------------------
// Availability
// ---------------------------------------------------------------------------

JsonValue AvailabilityDocument::toJson() const
{
    JsonValue root = JsonValue::object();
    writeEnvelope(root, kAvailabilityFormatId, schemaVersion, units);
    root.set("timeZone", timeZone);
    root.set("from", from.toIsoString());
    root.set("to", to.toIsoString());
    JsonValue list = JsonValue::array();
    for (const AvailabilityWindow& window : windows) {
        JsonValue item = JsonValue::object();
        item.set("date", window.date.toIsoString());
        item.set("start", formatLocalTime(window.start));
        item.set("end", formatLocalTime(window.end));
        if (!window.recurrence.empty()) {
            item.set("recurrence", window.recurrence);
        }
        list.push(std::move(item));
    }
    root.set("windows", std::move(list));
    return root;
}

Result<AvailabilityDocument> AvailabilityDocument::fromJson(const JsonValue& value)
{
    Result<DurationUnit> unit = readEnvelope(value, kAvailabilityFormatId);
    if (!unit) {
        return unit.error();
    }
    AvailabilityDocument document;
    document.units = toString(unit.value());

    Result<std::string> timeZone = requiredNonEmptyString(value, "timeZone", "availability");
    if (!timeZone) {
        return timeZone.error();
    }
    document.timeZone = timeZone.take();

    Result<core::LocalDate> from = requiredDate(value, "from", "availability");
    if (!from) {
        return from.error();
    }
    document.from = from.take();
    Result<core::LocalDate> to = requiredDate(value, "to", "availability");
    if (!to) {
        return to.error();
    }
    document.to = to.take();
    if (document.to < document.from) {
        return Error{ErrorCode::Validation, "'to' is before 'from'", "availability"};
    }

    Result<std::optional<JsonValue>> windows = optionalArray(value, "windows", "availability");
    if (!windows) {
        return windows.error();
    }
    if (windows.value()) {
        for (const JsonValue& entry : *windows.value()->asArray()) {
            if (!entry.isObject()) {
                return Error{ErrorCode::Validation, "each window must be an object", "availability"};
            }
            AvailabilityWindow window;
            Result<core::LocalDate> date = requiredDate(entry, "date", "availability window");
            if (!date) {
                return date.error();
            }
            window.date = date.take();
            Result<std::string> start = requiredString(entry, "start", "availability window");
            if (!start) {
                return start.error();
            }
            const auto startTime = parseLocalTime(start.value());
            if (!startTime) {
                return Error{ErrorCode::Validation, "invalid 'start' time '" + start.value() + "'", "availability window"};
            }
            window.start = *startTime;
            Result<std::string> end = requiredString(entry, "end", "availability window");
            if (!end) {
                return end.error();
            }
            const auto endTime = parseLocalTime(end.value());
            if (!endTime) {
                return Error{ErrorCode::Validation, "invalid 'end' time '" + end.value() + "'", "availability window"};
            }
            window.end = *endTime;
            if (window.end <= window.start) {
                return Error{ErrorCode::Validation, "window end must be after its start", "availability window"};
            }
            Result<std::optional<std::string>> recurrence = optionalString(entry, "recurrence", "availability window");
            if (!recurrence) {
                return recurrence.error();
            }
            window.recurrence = recurrence.value().value_or("");
            document.windows.push_back(std::move(window));
        }
    }
    return document;
}

// ---------------------------------------------------------------------------
// Scenario
// ---------------------------------------------------------------------------

JsonValue ScenarioDocument::toJson() const
{
    JsonValue root = JsonValue::object();
    writeEnvelope(root, kScenarioFormatId, schemaVersion, units);
    if (!timeZone.empty()) {
        root.set("timeZone", timeZone);
    }
    root.set("name", name);
    root.set("assumptions", assumptions);
    root.set("objectives", objectives);
    return root;
}

Result<ScenarioDocument> ScenarioDocument::fromJson(const JsonValue& value)
{
    Result<DurationUnit> unit = readEnvelope(value, kScenarioFormatId);
    if (!unit) {
        return unit.error();
    }
    ScenarioDocument document;
    document.units = toString(unit.value());

    Result<std::string> name = requiredNonEmptyString(value, "name", "scenario");
    if (!name) {
        return name.error();
    }
    document.name = name.take();

    Result<std::optional<std::string>> timeZone = optionalString(value, "timeZone", "scenario");
    if (!timeZone) {
        return timeZone.error();
    }
    document.timeZone = timeZone.value().value_or("");

    Result<std::optional<JsonValue>> assumptions = optionalObject(value, "assumptions", "scenario");
    if (!assumptions) {
        return assumptions.error();
    }
    if (assumptions.value()) {
        document.assumptions = *assumptions.value();
    }
    Result<std::optional<JsonValue>> objectives = optionalObject(value, "objectives", "scenario");
    if (!objectives) {
        return objectives.error();
    }
    if (objectives.value()) {
        document.objectives = *objectives.value();
    }
    return document;
}

// ---------------------------------------------------------------------------
// Profile
// ---------------------------------------------------------------------------

JsonValue ProfileDocument::toJson() const
{
    JsonValue root = JsonValue::object();
    writeEnvelope(root, kProfileFormatId, schemaVersion, units);
    root.set("displayName", displayName);
    if (!timeZone.empty()) {
        root.set("timeZone", timeZone);
    }
    root.set("preferences", preferences);
    return root;
}

Result<ProfileDocument> ProfileDocument::fromJson(const JsonValue& value)
{
    Result<DurationUnit> unit = readEnvelope(value, kProfileFormatId);
    if (!unit) {
        return unit.error();
    }
    ProfileDocument document;
    document.units = toString(unit.value());

    Result<std::string> displayName = requiredNonEmptyString(value, "displayName", "profile");
    if (!displayName) {
        return displayName.error();
    }
    document.displayName = displayName.take();

    Result<std::optional<std::string>> timeZone = optionalString(value, "timeZone", "profile");
    if (!timeZone) {
        return timeZone.error();
    }
    document.timeZone = timeZone.value().value_or("");

    Result<std::optional<JsonValue>> preferences = optionalObject(value, "preferences", "profile");
    if (!preferences) {
        return preferences.error();
    }
    if (preferences.value()) {
        document.preferences = *preferences.value();
    }
    return document;
}

// ---------------------------------------------------------------------------
// Plan
// ---------------------------------------------------------------------------

JsonValue PlanItem::toJson(DurationUnit unit) const
{
    JsonValue root = JsonValue::object();
    root.set("id", id);
    root.set("title", title);
    if (startsAt) {
        root.set("startsAt", formatInstant(*startsAt));
    }
    root.set("duration", countFromDuration(duration, unit));
    if (!status.empty()) {
        root.set("status", status);
    }
    return root;
}

Result<PlanItem> PlanItem::fromJson(const JsonValue& value, DurationUnit unit)
{
    if (!value.isObject()) {
        return Error{ErrorCode::Validation, "plan item must be an object", "plan item"};
    }
    PlanItem item;
    Result<std::string> id = requiredNonEmptyString(value, "id", "plan item");
    if (!id) {
        return id.error();
    }
    item.id = id.take();
    Result<std::string> title = requiredString(value, "title", "plan item");
    if (!title) {
        return title.error();
    }
    item.title = title.take();

    Result<std::optional<std::string>> startsAt = optionalString(value, "startsAt", "plan item");
    if (!startsAt) {
        return startsAt.error();
    }
    if (startsAt.value() && !startsAt.value()->empty()) {
        const auto instant = parseInstant(*startsAt.value());
        if (!instant) {
            return Error{ErrorCode::Validation,
                         "invalid 'startsAt' instant '" + *startsAt.value() + "' (expected YYYY-MM-DDTHH:MM:SSZ)",
                         "plan item"};
        }
        item.startsAt = *instant;
    }

    const JsonValue* duration = value.find("duration");
    if (duration == nullptr) {
        return Error{ErrorCode::Validation, "missing required field 'duration'", "plan item"};
    }
    const std::optional<double> count = duration->asNumber();
    if (!count) {
        return Error{ErrorCode::Validation, "field 'duration' must be a number", "plan item"};
    }
    if (*count < 0.0) {
        return Error{ErrorCode::Validation, "field 'duration' must not be negative", "plan item"};
    }
    const double seconds = unit == DurationUnit::Minutes ? *count * 60.0 : *count;
    if (!std::isfinite(seconds) || seconds >= 9223372036854775808.0) {
        return Error{ErrorCode::Validation, "field 'duration' is out of range", "plan item"};
    }
    item.duration = durationFromCount(*count, unit);

    Result<std::optional<std::string>> status = optionalString(value, "status", "plan item");
    if (!status) {
        return status.error();
    }
    item.status = status.value().value_or("");
    return item;
}

JsonValue PlanDocument::toJson() const
{
    JsonValue root = JsonValue::object();
    writeEnvelope(root, kPlanFormatId, schemaVersion, units);
    root.set("timeZone", timeZone);
    if (!scenarioId.empty()) {
        root.set("scenarioId", scenarioId);
    }
    const Result<DurationUnit> unit = parseDurationUnit(units);
    const DurationUnit effective = unit ? unit.value() : DurationUnit::Minutes;
    JsonValue list = JsonValue::array();
    for (const PlanItem& item : items) {
        list.push(item.toJson(effective));
    }
    root.set("items", std::move(list));
    return root;
}

Result<PlanDocument> PlanDocument::fromJson(const JsonValue& value)
{
    Result<DurationUnit> unit = readEnvelope(value, kPlanFormatId);
    if (!unit) {
        return unit.error();
    }
    PlanDocument document;
    document.units = toString(unit.value());

    Result<std::string> timeZone = requiredNonEmptyString(value, "timeZone", "plan");
    if (!timeZone) {
        return timeZone.error();
    }
    document.timeZone = timeZone.take();

    Result<std::optional<std::string>> scenarioId = optionalString(value, "scenarioId", "plan");
    if (!scenarioId) {
        return scenarioId.error();
    }
    document.scenarioId = scenarioId.value().value_or("");

    Result<JsonValue> items = requiredArray(value, "items", "plan");
    if (!items) {
        return items.error();
    }
    std::vector<std::string> ids;
    for (const JsonValue& entry : *items.value().asArray()) {
        Result<PlanItem> item = PlanItem::fromJson(entry, unit.value());
        if (!item) {
            return item.error();
        }
        if (std::find(ids.begin(), ids.end(), item.value().id) != ids.end()) {
            return Error{ErrorCode::Validation, "duplicate plan item id '" + item.value().id + "'", "plan"};
        }
        ids.push_back(item.value().id);
        document.items.push_back(item.take());
    }
    return document;
}

} // namespace equilorien::interoperability
