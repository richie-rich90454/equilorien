#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Interoperability/Json.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::interoperability {

// Every interchange document is an object with:
//   format        (required) one of the ids below
//   schemaVersion (required) integer, currently 1
//   units         (required) "minutes" or "seconds"; duration values use it
//   timeZone      (required or optional depending on the document)
// Unknown fields are ignored on import. A known field with the wrong type, an
// unknown format id or an unsupported schema version is an error.

inline constexpr int kInterchangeSchemaVersion = 1;
inline constexpr const char* kWorkspaceFormatId = "equilorien-workspace";
inline constexpr const char* kAvailabilityFormatId = "equilorien-availability";
inline constexpr const char* kScenarioFormatId = "equilorien-scenario";
inline constexpr const char* kProfileFormatId = "equilorien-profile";
inline constexpr const char* kPlanFormatId = "equilorien-plan";

enum class DurationUnit { Minutes, Seconds };

[[nodiscard]] core::Result<DurationUnit> parseDurationUnit(const std::string& name);
[[nodiscard]] std::string toString(DurationUnit unit);
[[nodiscard]] core::Duration durationFromCount(double count, DurationUnit unit);
[[nodiscard]] double countFromDuration(core::Duration duration, DurationUnit unit);

struct WorkspaceDocument {
    int schemaVersion = kInterchangeSchemaVersion;
    std::string units = "minutes";
    std::string timeZone; // optional
    std::string name; // optional
    std::vector<std::string> modules; // optional
    JsonValue settings = JsonValue::object(); // optional object

    [[nodiscard]] JsonValue toJson() const;
    [[nodiscard]] static core::Result<WorkspaceDocument> fromJson(const JsonValue& value);
};

struct AvailabilityWindow {
    core::LocalDate date;
    core::LocalTime start;
    core::LocalTime end;
    std::string recurrence; // optional, e.g. a recurrence descriptor

    friend bool operator==(const AvailabilityWindow&, const AvailabilityWindow&) = default;
};

struct AvailabilityDocument {
    int schemaVersion = kInterchangeSchemaVersion;
    std::string units = "minutes";
    std::string timeZone; // required
    core::LocalDate from;
    core::LocalDate to;
    std::vector<AvailabilityWindow> windows;

    [[nodiscard]] JsonValue toJson() const;
    [[nodiscard]] static core::Result<AvailabilityDocument> fromJson(const JsonValue& value);
};

struct ScenarioDocument {
    int schemaVersion = kInterchangeSchemaVersion;
    std::string units = "minutes";
    std::string timeZone; // optional
    std::string name; // required
    JsonValue assumptions = JsonValue::object(); // optional object
    JsonValue objectives = JsonValue::object(); // optional object

    [[nodiscard]] JsonValue toJson() const;
    [[nodiscard]] static core::Result<ScenarioDocument> fromJson(const JsonValue& value);
};

struct ProfileDocument {
    int schemaVersion = kInterchangeSchemaVersion;
    std::string units = "minutes";
    std::string displayName; // required
    std::string timeZone; // optional
    JsonValue preferences = JsonValue::object(); // optional object

    [[nodiscard]] JsonValue toJson() const;
    [[nodiscard]] static core::Result<ProfileDocument> fromJson(const JsonValue& value);
};

struct PlanItem {
    std::string id; // required
    std::string title; // required
    std::optional<core::Instant> startsAt; // optional
    core::Duration duration; // required, expressed in the document units
    std::string status; // optional

    [[nodiscard]] JsonValue toJson(DurationUnit unit) const;
    [[nodiscard]] static core::Result<PlanItem> fromJson(const JsonValue& value, DurationUnit unit);
};

struct PlanDocument {
    int schemaVersion = kInterchangeSchemaVersion;
    std::string units = "minutes";
    std::string timeZone; // required
    std::string scenarioId; // optional
    std::vector<PlanItem> items;

    [[nodiscard]] JsonValue toJson() const;
    [[nodiscard]] static core::Result<PlanDocument> fromJson(const JsonValue& value);
};

} // namespace equilorien::interoperability
