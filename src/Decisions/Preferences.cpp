#include "Decisions/Preferences.h"

#include <cmath>

namespace equilorien::decisions {

bool isActive(const Preference& preference, core::Instant now, const std::string& context)
{
    if (!preference.scopeContext.empty() && preference.scopeContext != context) {
        return false;
    }
    if (preference.scopeStart && now < *preference.scopeStart) {
        return false;
    }
    if (preference.scopeEnd && now > *preference.scopeEnd) {
        return false;
    }
    return true;
}

std::optional<int> comparePairwise(
    const Preference& preference,
    const std::string& a,
    const std::string& b)
{
    if (preference.kind != PreferenceKind::PairwiseComparison
        && preference.kind != PreferenceKind::ScopedPriority) {
        return std::nullopt;
    }
    if (a == preference.subjectA && b == preference.subjectB) {
        return -1;
    }
    if (a == preference.subjectB && b == preference.subjectA) {
        return 1;
    }
    return std::nullopt;
}

bool meetsMinimumAcceptable(const Preference& preference, double outcome)
{
    return preference.kind == PreferenceKind::MinimumAcceptableOutcome
        && preference.minimumAcceptable
        && outcome >= *preference.minimumAcceptable;
}

bool isIndifferent(const Preference& preference, double a, double b)
{
    return preference.kind == PreferenceKind::Indifference
        && preference.indifferenceBand
        && std::fabs(a - b) <= *preference.indifferenceBand;
}

std::optional<core::Percentage> protectedAllocation(const Preference& preference)
{
    if (preference.kind != PreferenceKind::ProtectedAllocation) {
        return std::nullopt;
    }
    return preference.protectedAllocation;
}

} // namespace equilorien::decisions
