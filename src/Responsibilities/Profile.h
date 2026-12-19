#pragma once

#include "Core/Time.h"
#include "Core/Types.h"
#include "Responsibilities/Responsibility.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace equilorien::responsibilities {

enum class FieldValueType {
    Text,
    LongText,
    Integer,
    Decimal,
    Duration,
    Date,
    DateTime,
    Percentage,
    PercentagePoints,
    Boolean,
    Enumeration,
    Ordinal,
    Reference,
    List
};

struct FieldDefinition {
    std::string id;
    std::string label;
    FieldValueType valueType{FieldValueType::Text};
    bool required{false};
    bool advanced{false};
    std::string section;
    std::string description;
    std::vector<std::string> enumerationValues;
    std::optional<std::string> unit;
};

// A concrete value stored for one field. The alternative is determined by the
// FieldDefinition's valueType; no alternative is ever coerced into another.
using FieldValue = std::variant<std::string,
                                std::int64_t,
                                double,
                                bool,
                                core::Duration,
                                core::LocalDate,
                                core::Instant,
                                std::vector<std::string>>;

// How partial completion maps to value. The threshold marks the point where an
// artifact becomes usable; crossing it earns thresholdBonus once. Below the
// threshold value grows linearly with the completed fraction, so 85% and 95%
// stay close unless a threshold separates them.
struct ProgressBehavior {
    double completionThreshold{1.0};
    double thresholdBonus{0.0};
};

struct SchedulingRules {
    SchedulingBehavior defaultBehavior{SchedulingBehavior::Flexible};
    bool allowFragmentation{true};
    core::Duration minimumChunk;
    // 0 means unlimited.
    int maxSessionsPerDay{0};
};

struct ReminderRules {
    std::vector<core::Duration> leadTimes;
    bool repeatUntilDone{true};
};

// A profile is a composition of field declarations and model bindings, never
// a new C++ subclass per responsibility kind.
struct ResponsibilityProfile {
    std::string id;
    std::string displayName;
    std::string category;
    // Optional built-in preset this custom profile derives from.
    std::optional<std::string> inheritsFrom;
    std::vector<FieldDefinition> fields;
    std::vector<std::string> modelBindings;
    int version{1};
    // Defaults for fields, keyed by field id.
    std::map<std::string, FieldValue> defaults;
    // Opaque model parameters (e.g. "duration.optimism" -> "0.2"). Model
    // implementations interpret them; profiles only carry them.
    std::map<std::string, std::string> modelParameters;
    ProgressBehavior progress;
    SchedulingRules scheduling;
    ReminderRules reminders;
    std::vector<std::string> decisionMetrics;
};

// A persisted profile keeps its version so that editing a profile cannot
// silently reinterpret historical data.
struct ProfileVersionRecord {
    std::string profileId;
    int version{1};
    ResponsibilityProfile profile;
    core::Instant recordedAt{};
};

// User edits applied on top of a base profile. Fields with an existing id
// replace the inherited definition in place; new ids are appended.
struct ProfileOverrides {
    std::optional<std::string> displayName;
    std::optional<std::string> category;
    std::vector<FieldDefinition> fields;
    std::map<std::string, FieldValue> defaults;
    std::map<std::string, std::string> modelParameters;
    std::vector<std::string> modelBindings;
    std::optional<ProgressBehavior> progress;
    std::optional<SchedulingRules> scheduling;
    std::optional<ReminderRules> reminders;
    std::vector<std::string> decisionMetrics;
};

[[nodiscard]] ResponsibilityProfile composeProfile(const ResponsibilityProfile& base,
                                                   const ProfileOverrides& overrides);

// Append-only version history. Revising a profile always appends a new record;
// old versions and the data validated against them remain readable.
class ProfileStore {
public:
    // Appends a version. The stored version number is assigned by the store, so
    // a caller cannot overwrite history by supplying an old version number.
    ProfileVersionRecord registerProfile(ResponsibilityProfile profile, core::Instant recordedAt);
    // Returns nullopt when the profile id is unknown; a revision never creates
    // a history entry for a profile that does not exist.
    std::optional<ProfileVersionRecord> revise(ResponsibilityProfile updated, core::Instant recordedAt);

    [[nodiscard]] const ProfileVersionRecord* latest(const std::string& profileId) const;
    [[nodiscard]] const ProfileVersionRecord* version(const std::string& profileId, int version) const;
    [[nodiscard]] std::vector<ProfileVersionRecord> history(const std::string& profileId) const;
    [[nodiscard]] std::vector<std::string> profileIds() const;

private:
    std::map<std::string, std::vector<ProfileVersionRecord>> history_;
};

// A responsibility record validated against one profile version. The version
// is stored with the record, so historical records keep their interpretation.
struct FieldRecord {
    std::string profileId;
    int profileVersion{1};
    std::map<std::string, FieldValue> values;
};

enum class RecordIssueKind {
    MissingRequiredField,
    TypeMismatch,
    UnknownEnumerationValue,
    UnknownField
};

struct RecordIssue {
    RecordIssueKind kind;
    std::string fieldId;
    std::string message;
};

// Missing required fields and type mismatches block the record. Unknown fields
// and unknown enumeration values are reported but preserved: they are never
// dropped or coerced.
[[nodiscard]] bool isBlocking(RecordIssueKind kind);

struct RecordValidationReport {
    std::vector<RecordIssue> issues;

    [[nodiscard]] bool valid() const;
    [[nodiscard]] bool has(RecordIssueKind kind) const;
    [[nodiscard]] std::size_t count(RecordIssueKind kind) const;
};

[[nodiscard]] RecordValidationReport validateRecord(const FieldRecord& record,
                                                    const ResponsibilityProfile& profile);

[[nodiscard]] bool fieldValueMatchesType(FieldValueType type, const FieldValue& value);
[[nodiscard]] const char* toString(FieldValueType type);
[[nodiscard]] const char* toString(RecordIssueKind kind);

} // namespace equilorien::responsibilities
