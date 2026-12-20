#pragma once

#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// The explicit fallback hierarchy of specification section 13.5. Lower levels
// are authoritative over higher ones, regardless of the order in which the
// candidates are supplied.
enum class InputLevel {
    AuthoritativeUserValue = 1,
    ExistingConfiguration = 2,
    CredibleHistory = 3,
    ApprovedPreset = 4,
    BuiltInAssumption = 5,
    Unknown = 6
};

[[nodiscard]] const char* toString(InputLevel level) noexcept;

// One possible source for an input. A candidate may be present but Unknown:
// that means the source exists but does not establish a value, so the
// resolver continues to the next level instead of treating it as zero.
struct InputCandidate {
    InputLevel level{InputLevel::Unknown};
    std::optional<double> value;
    core::Availability availability{core::Availability::Unknown};
    std::string sourceId;
    std::string unit;
    std::optional<core::MetricUncertainty> uncertainty;
};

// The resolved input keeps the provenance of the level that supplied it.
// value is absent whenever availability is Unknown or NotApplicable.
struct ResolvedInput {
    std::string inputId;
    InputLevel level{InputLevel::Unknown};
    core::Availability availability{core::Availability::Unknown};
    std::optional<double> value;
    std::string unit;
    std::string sourceId;
    std::optional<core::MetricUncertainty> uncertainty;
    std::string basis;
};

// Applies the six-level hierarchy and returns the first candidate that
// actually establishes a value. If every candidate is unknown, the result is
// Unknown with no value; it is never defaulted to zero.
[[nodiscard]] ResolvedInput resolveMinimumInput(
    std::string inputId,
    std::vector<InputCandidate> candidates);

} // namespace equilorien::decisions
