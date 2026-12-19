#include "Responsibilities/Profile.h"

#include <algorithm>
#include <utility>

namespace equilorien::responsibilities {

ResponsibilityProfile composeProfile(const ResponsibilityProfile& base, const ProfileOverrides& overrides)
{
    ResponsibilityProfile result = base;
    if (overrides.displayName) {
        result.displayName = *overrides.displayName;
    }
    if (overrides.category) {
        result.category = *overrides.category;
    }
    for (const FieldDefinition& field : overrides.fields) {
        const auto existing = std::find_if(result.fields.begin(), result.fields.end(),
            [&field](const FieldDefinition& candidate) { return candidate.id == field.id; });
        if (existing != result.fields.end()) {
            *existing = field;
        } else {
            result.fields.push_back(field);
        }
    }
    for (const auto& [key, value] : overrides.defaults) {
        result.defaults[key] = value;
    }
    for (const auto& [key, value] : overrides.modelParameters) {
        result.modelParameters[key] = value;
    }
    for (const std::string& binding : overrides.modelBindings) {
        if (std::find(result.modelBindings.begin(), result.modelBindings.end(), binding)
            == result.modelBindings.end()) {
            result.modelBindings.push_back(binding);
        }
    }
    if (overrides.progress) {
        result.progress = *overrides.progress;
    }
    if (overrides.scheduling) {
        result.scheduling = *overrides.scheduling;
    }
    if (overrides.reminders) {
        result.reminders = *overrides.reminders;
    }
    if (!overrides.decisionMetrics.empty()) {
        result.decisionMetrics = overrides.decisionMetrics;
    }
    return result;
}

ProfileVersionRecord ProfileStore::registerProfile(ResponsibilityProfile profile, core::Instant recordedAt)
{
    std::vector<ProfileVersionRecord>& versions = history_[profile.id];
    const int nextVersion = versions.empty() ? 1 : versions.back().version + 1;
    profile.version = nextVersion;
    ProfileVersionRecord record{profile.id, nextVersion, std::move(profile), recordedAt};
    versions.push_back(record);
    return record;
}

std::optional<ProfileVersionRecord> ProfileStore::revise(ResponsibilityProfile updated, core::Instant recordedAt)
{
    if (!history_.contains(updated.id)) {
        return std::nullopt;
    }
    return registerProfile(std::move(updated), recordedAt);
}

const ProfileVersionRecord* ProfileStore::latest(const std::string& profileId) const
{
    const auto it = history_.find(profileId);
    if (it == history_.end() || it->second.empty()) {
        return nullptr;
    }
    return &it->second.back();
}

const ProfileVersionRecord* ProfileStore::version(const std::string& profileId, int version) const
{
    const auto it = history_.find(profileId);
    if (it == history_.end()) {
        return nullptr;
    }
    const auto found = std::find_if(it->second.begin(), it->second.end(),
        [version](const ProfileVersionRecord& record) { return record.version == version; });
    return found == it->second.end() ? nullptr : &*found;
}

std::vector<ProfileVersionRecord> ProfileStore::history(const std::string& profileId) const
{
    const auto it = history_.find(profileId);
    return it == history_.end() ? std::vector<ProfileVersionRecord>{} : it->second;
}

std::vector<std::string> ProfileStore::profileIds() const
{
    std::vector<std::string> ids;
    ids.reserve(history_.size());
    for (const auto& [id, versions] : history_) {
        (void)versions;
        ids.push_back(id);
    }
    return ids;
}

bool isBlocking(RecordIssueKind kind)
{
    return kind == RecordIssueKind::MissingRequiredField || kind == RecordIssueKind::TypeMismatch;
}

bool RecordValidationReport::valid() const
{
    return std::none_of(issues.begin(), issues.end(),
        [](const RecordIssue& issue) { return isBlocking(issue.kind); });
}

bool RecordValidationReport::has(RecordIssueKind kind) const
{
    return std::any_of(issues.begin(), issues.end(),
        [kind](const RecordIssue& issue) { return issue.kind == kind; });
}

std::size_t RecordValidationReport::count(RecordIssueKind kind) const
{
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(),
        [kind](const RecordIssue& issue) { return issue.kind == kind; }));
}

RecordValidationReport validateRecord(const FieldRecord& record, const ResponsibilityProfile& profile)
{
    RecordValidationReport report;
    std::map<std::string, const FieldDefinition*> definitions;
    for (const FieldDefinition& field : profile.fields) {
        definitions[field.id] = &field;
    }

    for (const auto& [fieldId, value] : record.values) {
        const auto definition = definitions.find(fieldId);
        if (definition == definitions.end()) {
            report.issues.push_back({RecordIssueKind::UnknownField, fieldId,
                "field '" + fieldId + "' is not declared by profile '" + profile.id + "'; value preserved"});
            continue;
        }
        const FieldDefinition& field = *definition->second;
        if (!fieldValueMatchesType(field.valueType, value)) {
            report.issues.push_back({RecordIssueKind::TypeMismatch, fieldId,
                "field '" + fieldId + "' expects " + toString(field.valueType) + " but holds another type"});
            continue;
        }
        if (field.valueType == FieldValueType::Enumeration) {
            const std::string& text = std::get<std::string>(value);
            if (std::find(field.enumerationValues.begin(), field.enumerationValues.end(), text)
                == field.enumerationValues.end()) {
                report.issues.push_back({RecordIssueKind::UnknownEnumerationValue, fieldId,
                    "value '" + text + "' is not one of the declared values of '" + fieldId
                        + "'; value preserved"});
            }
        }
    }

    for (const FieldDefinition& field : profile.fields) {
        if (field.required && !record.values.contains(field.id)) {
            report.issues.push_back({RecordIssueKind::MissingRequiredField, field.id,
                "required field '" + field.id + "' is missing"});
        }
    }
    return report;
}

bool fieldValueMatchesType(FieldValueType type, const FieldValue& value)
{
    switch (type) {
    case FieldValueType::Text:
    case FieldValueType::LongText:
    case FieldValueType::Enumeration:
    case FieldValueType::Ordinal:
    case FieldValueType::Reference:
        return std::holds_alternative<std::string>(value);
    case FieldValueType::Integer:
        return std::holds_alternative<std::int64_t>(value);
    case FieldValueType::Decimal:
    case FieldValueType::Percentage:
    case FieldValueType::PercentagePoints:
        return std::holds_alternative<double>(value);
    case FieldValueType::Duration:
        return std::holds_alternative<core::Duration>(value);
    case FieldValueType::Date:
        return std::holds_alternative<core::LocalDate>(value);
    case FieldValueType::DateTime:
        return std::holds_alternative<core::Instant>(value);
    case FieldValueType::Boolean:
        return std::holds_alternative<bool>(value);
    case FieldValueType::List:
        return std::holds_alternative<std::vector<std::string>>(value);
    }
    return false;
}

const char* toString(FieldValueType type)
{
    switch (type) {
    case FieldValueType::Text: return "text";
    case FieldValueType::LongText: return "long-text";
    case FieldValueType::Integer: return "integer";
    case FieldValueType::Decimal: return "decimal";
    case FieldValueType::Duration: return "duration";
    case FieldValueType::Date: return "date";
    case FieldValueType::DateTime: return "date-time";
    case FieldValueType::Percentage: return "percentage";
    case FieldValueType::PercentagePoints: return "percentage-points";
    case FieldValueType::Boolean: return "boolean";
    case FieldValueType::Enumeration: return "enumeration";
    case FieldValueType::Ordinal: return "ordinal";
    case FieldValueType::Reference: return "reference";
    case FieldValueType::List: return "list";
    }
    return "unknown";
}

const char* toString(RecordIssueKind kind)
{
    switch (kind) {
    case RecordIssueKind::MissingRequiredField: return "missing-required-field";
    case RecordIssueKind::TypeMismatch: return "type-mismatch";
    case RecordIssueKind::UnknownEnumerationValue: return "unknown-enumeration-value";
    case RecordIssueKind::UnknownField: return "unknown-field";
    }
    return "unknown";
}

} // namespace equilorien::responsibilities
