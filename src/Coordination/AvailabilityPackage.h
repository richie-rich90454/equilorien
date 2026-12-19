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

} // namespace equilorien::coordination
