#pragma once

#include "Coordination/Availability.h"
#include "Coordination/Ids.h"
#include "Core/Result.h"

#include <string>
#include <string_view>
#include <vector>

namespace equilorien::coordination {

enum class AvailabilityPackageKind { Request, Response };
[[nodiscard]] const char* toString(AvailabilityPackageKind kind);
[[nodiscard]] std::optional<AvailabilityPackageKind> parseAvailabilityPackageKind(std::string_view text);

// The versioned interchange format between an organizer and a participant.
// It is plain JSON, written and read by this module without a JSON library.
struct AvailabilityPackage {
    std::string formatId{"equilorien-availability"};
    int schemaVersion{1};
    AvailabilityPackageKind kind{AvailabilityPackageKind::Response};
    std::string packageId;
    std::string requestId;
    std::string timeZoneId{"UTC"};
    ParticipantId participant;
    std::string participantDisplayName;
    LocalDate rangeBegin{};
    LocalDate rangeEnd{};
    Instant generatedAt{};
    AvailabilitySource source{AvailabilitySource::ManualEntry};
    PrivacyRestriction privacy{PrivacyRestriction::Private};
    bool shareable{false};
    bool confirmed{false};
    std::vector<AvailabilityEntry> entries;
};

[[nodiscard]] std::string serializeAvailabilityPackage(const AvailabilityPackage& package);

// Rejects a different format id, an unsupported schema version and malformed
// fields instead of guessing.
[[nodiscard]] core::Result<AvailabilityPackage> parseAvailabilityPackage(std::string_view text);

// Connects a response package to the rest of the coordination model.
[[nodiscard]] AvailabilitySubmission toSubmission(const AvailabilityPackage& package, std::string submissionId);

// Who will receive a package. The owner is the participant it belongs to.
enum class ShareAudience { Owner, Organizer, Group, Public };
[[nodiscard]] const char* toString(ShareAudience audience);

struct ShareDecision {
    bool allowed{false};
    std::string reason;
    // The package that may actually be shared. When sharing is not allowed it
    // is redacted: no availability entries, no participant identity.
    AvailabilityPackage package;
};

// Applies the shareable flag and the privacy restriction. Local consumption by
// the owner is always allowed; anything else needs shareable and a privacy
// level that covers the audience.
[[nodiscard]] ShareDecision shareAvailabilityPackage(const AvailabilityPackage& package, ShareAudience audience);

// Convenience: applies the decision and serializes the (possibly redacted)
// package.
[[nodiscard]] std::string serializeSharedAvailabilityPackage(const AvailabilityPackage& package,
                                                             ShareAudience audience);

} // namespace equilorien::coordination
