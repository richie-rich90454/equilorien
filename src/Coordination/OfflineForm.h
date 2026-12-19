#pragma once

#include "Coordination/Availability.h"
#include "Coordination/Ids.h"
#include "Core/Time.h"

#include <string>
#include <vector>

namespace equilorien::coordination {

struct OfflineFormOptions {
    std::string title{"Availability request"};
    std::string requestId;
    std::string participantId;
    std::string participantDisplayName;
    LocalDate rangeBegin{};
    LocalDate rangeEnd{};
    std::string timeZoneId{"UTC"};
    PrivacyRestriction privacy{PrivacyRestriction::SharedWithGroup};
    bool shareable{true};
    std::vector<std::string> instructions;
    int maxDays{31};
};

// Produces one self-contained HTML file. It has no external stylesheet, script,
// font, image or service: the participant opens it locally, fills it in and
// downloads a JSON response in the "equilorien-availability" format.
[[nodiscard]] std::string generateOfflineAvailabilityForm(const OfflineFormOptions& options);

} // namespace equilorien::coordination
