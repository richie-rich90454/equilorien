#pragma once

#include "Scheduling/Scheduler.h"

#include <cstddef>
#include <string>
#include <vector>

namespace equilorien::scheduling {

enum class IssueSeverity {
    Info,
    Warning,
    Error
};

struct ValidationIssue {
    IssueSeverity severity{IssueSeverity::Error};
    std::string code;
    std::string message;
    std::string entityId;
};

struct ValidationReport {
    std::vector<ValidationIssue> issues;

    [[nodiscard]] bool hasErrors() const;
    [[nodiscard]] bool hasIssues() const noexcept { return !issues.empty(); }
    [[nodiscard]] std::size_t count(IssueSeverity severity) const;
};

// Independent check of a plan against the input it claims to satisfy. The
// solver is never its own only authority.
//
// Issue codes: "referential-integrity", "overlap", "participant-overlap",
// "resource-capacity", "resource-availability", "deadline", "session-length",
// "session-spacing", "dependency", "travel-buffer", "locked-commitment",
// "protected-time",
// "selected-action", "effort-consistency", "unsupported-hard-constraint",
// "unscored-soft-constraint", "status-inconsistent".
[[nodiscard]] ValidationReport validatePlan(const SchedulingInput& input, const Plan& plan);

} // namespace equilorien::scheduling
