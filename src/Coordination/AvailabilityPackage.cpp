#include "Coordination/AvailabilityPackage.h"

#include "Coordination/Json.h"
#include "Core/Checked.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace equilorien::coordination {

namespace {

using detail::JsonValue;

constexpr const char* kFormatId = "equilorien-availability";
constexpr int kSchemaVersion = 1;

core::Error validation(std::string message, std::string context = "availability-package")
{
    return core::makeError(core::ErrorCode::Validation, std::move(message), std::move(context));
}

JsonValue::Object entryToJson(const AvailabilityEntry& entry)
{
    JsonValue::Object object;
    object.emplace("begin", static_cast<double>(entry.interval.begin().time_since_epoch().count()));
    object.emplace("end", static_cast<double>(entry.interval.end().time_since_epoch().count()));
    object.emplace("state", std::string(toString(entry.state)));
    if (!entry.note.empty()) {
        object.emplace("note", entry.note);
    }
    object.emplace("fromRecurrence", entry.fromRecurrence);
    return object;
}

std::string requireString(const JsonValue& object, const char* key)
{
    const JsonValue* value = object.find(key);
    return value != nullptr && value->isString() ? value->asString() : std::string{};
}

} // namespace

const char* toString(AvailabilityPackageKind kind)
{
    return kind == AvailabilityPackageKind::Request ? "request" : "response";
}

std::optional<AvailabilityPackageKind> parseAvailabilityPackageKind(std::string_view text)
{
    if (text == "request") {
        return AvailabilityPackageKind::Request;
    }
    if (text == "response") {
        return AvailabilityPackageKind::Response;
    }
    return std::nullopt;
}

std::string serializeAvailabilityPackage(const AvailabilityPackage& package)
{
    JsonValue::Object participant;
    participant.emplace("id", package.participant.value());
    participant.emplace("displayName", package.participantDisplayName);

    JsonValue::Object range;
    range.emplace("begin", package.rangeBegin.toIsoString());
    range.emplace("end", package.rangeEnd.toIsoString());

    JsonValue::Array entries;
    entries.reserve(package.entries.size());
    for (const auto& entry : package.entries) {
        entries.emplace_back(entryToJson(entry));
    }

    JsonValue::Object root;
    root.emplace("format", std::string(kFormatId));
    root.emplace("schemaVersion", kSchemaVersion);
    root.emplace("kind", std::string(toString(package.kind)));
    root.emplace("packageId", package.packageId);
    root.emplace("requestId", package.requestId);
    root.emplace("timeZone", package.timeZoneId);
    root.emplace("participant", JsonValue(std::move(participant)));
    root.emplace("range", JsonValue(std::move(range)));
    root.emplace("generatedAt", static_cast<double>(package.generatedAt.time_since_epoch().count()));
    root.emplace("source", std::string(toString(package.source)));
    root.emplace("privacy", std::string(toString(package.privacy)));
    root.emplace("shareable", package.shareable);
    root.emplace("confirmed", package.confirmed);
    root.emplace("entries", JsonValue(std::move(entries)));
    return JsonValue(std::move(root)).serialize();
}

core::Result<AvailabilityPackage> parseAvailabilityPackage(std::string_view text)
{
    auto parsed = JsonValue::parse(text);
    if (!parsed) {
        return parsed.error();
    }
    const JsonValue& root = parsed.value();
    if (!root.isObject()) {
        return validation("root must be a JSON object");
    }
    if (const JsonValue* format = root.find("format"); format == nullptr || !format->isString()
                                                       || format->asString() != kFormatId) {
        return validation("format id must be '" + std::string(kFormatId) + "'");
    }
    const JsonValue* version = root.find("schemaVersion");
    if (version == nullptr || !version->isNumber()) {
        return validation("schemaVersion is required");
    }
    const int schemaVersion = static_cast<int>(version->asNumber());
    if (schemaVersion != kSchemaVersion) {
        if (schemaVersion > kSchemaVersion) {
            return core::makeError(core::ErrorCode::Unsupported,
                                   "schema version " + std::to_string(schemaVersion) + " is newer than supported version "
                                       + std::to_string(kSchemaVersion),
                                   "availability-package");
        }
        return validation("schema version " + std::to_string(schemaVersion) + " is invalid");
    }

    AvailabilityPackage package;
    package.formatId = kFormatId;
    package.schemaVersion = schemaVersion;

    const std::string kind = requireString(root, "kind");
    if (!kind.empty()) {
        const auto parsedKind = parseAvailabilityPackageKind(kind);
        if (!parsedKind) {
            return validation("unknown package kind '" + kind + "'");
        }
        package.kind = *parsedKind;
    }
    package.packageId = requireString(root, "packageId");
    package.requestId = requireString(root, "requestId");
    package.timeZoneId = requireString(root, "timeZone");
    if (package.timeZoneId.empty()) {
        package.timeZoneId = "UTC";
    }

    if (const JsonValue* participant = root.find("participant"); participant != nullptr && participant->isObject()) {
        package.participant = participantId(requireString(*participant, "id"));
        package.participantDisplayName = requireString(*participant, "displayName");
    }

    if (const JsonValue* range = root.find("range"); range != nullptr && range->isObject()) {
        const auto begin = LocalDate::parseIso(requireString(*range, "begin"));
        const auto end = LocalDate::parseIso(requireString(*range, "end"));
        if (!begin || !end) {
            return validation("range.begin and range.end must be ISO dates");
        }
        package.rangeBegin = *begin;
        package.rangeEnd = *end;
    }

    if (const JsonValue* generatedAt = root.find("generatedAt"); generatedAt != nullptr && generatedAt->isNumber()) {
        const std::optional<std::int64_t> seconds = core::checkedToInt64(generatedAt->asNumber());
        if (!seconds) {
            return validation("generatedAt is out of range");
        }
        package.generatedAt = Instant(std::chrono::seconds(*seconds));
    }

    const std::string source = requireString(root, "source");
    if (!source.empty()) {
        const auto parsedSource = parseAvailabilitySource(source);
        if (!parsedSource) {
            return validation("unknown availability source '" + source + "'");
        }
        package.source = *parsedSource;
    }
    const std::string privacy = requireString(root, "privacy");
    if (!privacy.empty()) {
        const auto parsedPrivacy = parsePrivacyRestriction(privacy);
        if (!parsedPrivacy) {
            return validation("unknown privacy restriction '" + privacy + "'");
        }
        package.privacy = *parsedPrivacy;
    }
    if (const JsonValue* shareable = root.find("shareable"); shareable != nullptr && shareable->isBool()) {
        package.shareable = shareable->asBool();
    }
    if (const JsonValue* confirmed = root.find("confirmed"); confirmed != nullptr && confirmed->isBool()) {
        package.confirmed = confirmed->asBool();
    }

    if (const JsonValue* entries = root.find("entries"); entries != nullptr) {
        if (!entries->isArray()) {
            return validation("entries must be an array");
        }
        for (const auto& item : entries->asArray()) {
            if (!item.isObject()) {
                return validation("each entry must be an object");
            }
            const JsonValue* begin = item.find("begin");
            const JsonValue* end = item.find("end");
            if (begin == nullptr || end == nullptr || !begin->isNumber() || !end->isNumber()) {
                return validation("entry begin and end are required numbers");
            }
            const std::optional<std::int64_t> beginSeconds = core::checkedToInt64(begin->asNumber());
            const std::optional<std::int64_t> endSeconds = core::checkedToInt64(end->asNumber());
            if (!beginSeconds || !endSeconds) {
                return validation("entry begin and end are out of range");
            }
            if (*beginSeconds >= *endSeconds) {
                return validation("entry end must be after begin");
            }
            AvailabilityEntry entry;
            entry.interval = Interval(Instant(std::chrono::seconds(*beginSeconds)),
                                      Instant(std::chrono::seconds(*endSeconds)));
            const std::string stateText = requireString(item, "state");
            const auto state = parseAvailabilityState(stateText);
            if (!state) {
                return validation("unknown availability state '" + stateText + "'");
            }
            entry.state = *state;
            entry.note = requireString(item, "note");
            if (const JsonValue* fromRecurrence = item.find("fromRecurrence");
                fromRecurrence != nullptr && fromRecurrence->isBool()) {
                entry.fromRecurrence = fromRecurrence->asBool();
            }
            package.entries.push_back(std::move(entry));
        }
    }
    return package;
}

AvailabilitySubmission toSubmission(const AvailabilityPackage& package, std::string submissionId)
{
    AvailabilitySubmission submission;
    submission.id = std::move(submissionId);
    submission.participant = package.participant;
    submission.rangeBegin = package.rangeBegin;
    submission.rangeEnd = package.rangeEnd;
    submission.source = package.source;
    submission.lastConfirmed = package.generatedAt;
    submission.privacy = package.privacy;
    submission.shareable = package.shareable;
    submission.confirmed = package.confirmed;
    submission.timeZoneId = package.timeZoneId;
    submission.entries = package.entries;
    return submission;
}

const char* toString(ShareAudience audience)
{
    switch (audience) {
    case ShareAudience::Owner: return "owner";
    case ShareAudience::Organizer: return "organizer";
    case ShareAudience::Group: return "group";
    case ShareAudience::Public: return "public";
    }
    return "owner";
}

ShareDecision shareAvailabilityPackage(const AvailabilityPackage& package, ShareAudience audience)
{
    ShareDecision decision;
    decision.package = package;
    decision.package.entries = package.entries;
    if (audience == ShareAudience::Owner) {
        decision.allowed = true;
        decision.reason = "the owner may always read their own availability";
        return decision;
    }

    std::string refusal;
    if (!package.shareable) {
        refusal = "the package is marked not shareable";
    } else {
        switch (package.privacy) {
        case PrivacyRestriction::Private:
            refusal = "the package is private";
            break;
        case PrivacyRestriction::OrganizerOnly:
            if (audience == ShareAudience::Group || audience == ShareAudience::Public) {
                refusal = "the package is restricted to the organizer";
            }
            break;
        case PrivacyRestriction::SharedWithGroup:
            if (audience == ShareAudience::Public) {
                refusal = "the package is only shared with the group";
            }
            break;
        case PrivacyRestriction::Public:
            break;
        }
    }

    if (refusal.empty()) {
        decision.allowed = true;
        decision.reason = std::string("shared with ") + toString(audience);
        return decision;
    }

    decision.allowed = false;
    decision.reason = refusal;
    decision.package.entries.clear();
    decision.package.participant = ParticipantId{};
    decision.package.participantDisplayName.clear();
    decision.package.privacy = PrivacyRestriction::Private;
    decision.package.shareable = false;
    return decision;
}

std::string serializeSharedAvailabilityPackage(const AvailabilityPackage& package, ShareAudience audience)
{
    return serializeAvailabilityPackage(shareAvailabilityPackage(package, audience).package);
}

} // namespace equilorien::coordination
