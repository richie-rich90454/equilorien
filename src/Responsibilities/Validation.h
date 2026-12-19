#pragma once

#include "Responsibilities/Responsibility.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::responsibilities {

enum class IssueSeverity { Error, Warning, Information };

enum class IssueCode {
    TitleRequired,
    ImplausibleEffortEstimate,
    NegativeRemainingEffort,
    DeadlineBeforeTarget,
    DeadlineBeforeEarliestStart,
    TargetBeforeEarliestStart,
    ParentNotFound,
    ParentIsSelf,
    LifecycleInconsistent,
    ProgressOutOfRange,
    CompletionThresholdInconsistent,
    DeadlineTypeInconsistent,
    BlockedWithoutUnresolvedDependency
};

struct ValidationIssue {
    IssueSeverity severity{IssueSeverity::Error};
    IssueCode code{IssueCode::TitleRequired};
    std::string field;
    std::string message;
};

struct ValidationContext {
    std::vector<ResponsibilityId> knownResponsibilityIds;
    std::optional<double> completionThreshold;
    bool hasUnresolvedDependencies{false};
    std::optional<core::Instant> now;
};

struct ValidationReport {
    std::vector<ValidationIssue> issues;

    [[nodiscard]] bool hasErrors() const;
    [[nodiscard]] bool has(IssueCode code) const;
    [[nodiscard]] std::size_t count(IssueCode code) const;
    [[nodiscard]] std::size_t count(IssueSeverity severity) const;
};

[[nodiscard]] ValidationReport validateResponsibility(const Responsibility& responsibility,
                                                      const ValidationContext& context = {});
[[nodiscard]] const char* toString(IssueCode code);
[[nodiscard]] const char* toString(IssueSeverity severity);

} // namespace equilorien::responsibilities
