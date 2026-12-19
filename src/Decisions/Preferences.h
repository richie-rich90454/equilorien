#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>

namespace equilorien::decisions {

// Preferences are statements about what the user wants, not predictions about
// what will happen. Nothing here is converted into a probability.
enum class PreferenceKind {
    PairwiseComparison,
    MinimumAcceptableOutcome,
    ProtectedAllocation,
    Indifference,
    ScopedPriority
};

struct Preference {
    PreferenceKind kind{PreferenceKind::PairwiseComparison};
    std::string id;
    std::string subjectA;
    std::string subjectB;
    core::Ordinal strength{core::Ordinal::Medium};

    std::optional<double> minimumAcceptable;
    std::optional<core::Percentage> protectedAllocation;
    std::optional<double> indifferenceBand;

    // Scoped or temporary priorities: inactive outside their context or
    // window.
    std::optional<core::Instant> scopeStart;
    std::optional<core::Instant> scopeEnd;
    std::string scopeContext;

    std::string note;
};

// A scoped priority outside its context or time window is not active.
[[nodiscard]] bool isActive(const Preference& preference, core::Instant now, const std::string& context);

// Negative when a is preferred to b, positive when b is preferred, nullopt
// when the preference does not concern this pair.
[[nodiscard]] std::optional<int> comparePairwise(
    const Preference& preference,
    const std::string& a,
    const std::string& b);

[[nodiscard]] bool meetsMinimumAcceptable(const Preference& preference, double outcome);
[[nodiscard]] bool isIndifferent(const Preference& preference, double a, double b);
[[nodiscard]] std::optional<core::Percentage> protectedAllocation(const Preference& preference);

} // namespace equilorien::decisions
