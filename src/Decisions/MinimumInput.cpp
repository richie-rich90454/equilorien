#include "Decisions/MinimumInput.h"

#include <algorithm>

namespace equilorien::decisions {

const char* toString(InputLevel level) noexcept
{
    switch (level) {
    case InputLevel::AuthoritativeUserValue: return "authoritative user value";
    case InputLevel::ExistingConfiguration: return "existing configuration";
    case InputLevel::CredibleHistory: return "credible history";
    case InputLevel::ApprovedPreset: return "user-approved preset";
    case InputLevel::BuiltInAssumption: return "built-in exploratory assumption";
    case InputLevel::Unknown: return "unknown";
    }
    return "unknown";
}

ResolvedInput resolveMinimumInput(std::string inputId, std::vector<InputCandidate> candidates)
{
    std::stable_sort(candidates.begin(), candidates.end(), [](const InputCandidate& a, const InputCandidate& b) {
        return static_cast<int>(a.level) < static_cast<int>(b.level);
    });

    ResolvedInput resolved;
    resolved.inputId = std::move(inputId);

    for (const InputCandidate& candidate : candidates) {
        if (candidate.level == InputLevel::Unknown) {
            continue;
        }
        if (candidate.availability == core::Availability::NotApplicable) {
            resolved.level = candidate.level;
            resolved.availability = core::Availability::NotApplicable;
            resolved.sourceId = candidate.sourceId;
            resolved.basis = std::string(toString(candidate.level)) + ": declared not applicable";
            return resolved;
        }
        if (!candidate.value.has_value() || candidate.availability == core::Availability::Unknown) {
            // The level exists but establishes nothing; keep looking lower.
            continue;
        }
        resolved.level = candidate.level;
        resolved.availability = candidate.availability;
        resolved.value = candidate.value;
        resolved.unit = candidate.unit;
        resolved.sourceId = candidate.sourceId;
        resolved.uncertainty = candidate.uncertainty;
        resolved.basis = std::string(toString(candidate.level)) + (candidate.sourceId.empty()
                ? std::string{}
                : " (" + candidate.sourceId + ")");
        return resolved;
    }

    resolved.basis = "no level of the fallback hierarchy establishes a value";
    return resolved;
}

} // namespace equilorien::decisions
