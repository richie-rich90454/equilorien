#include "Responsibilities/Validation.h"

#include <algorithm>

namespace equilorien::responsibilities {
namespace {

bool isBlank(const std::string& text)
{
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

void addError(ValidationReport& report, IssueCode code, std::string field, std::string message)
{
    report.issues.push_back({IssueSeverity::Error, code, std::move(field), std::move(message)});
}

void addWarning(ValidationReport& report, IssueCode code, std::string field, std::string message)
{
    report.issues.push_back({IssueSeverity::Warning, code, std::move(field), std::move(message)});
}

} // namespace

bool ValidationReport::hasErrors() const
{
    return std::any_of(issues.begin(), issues.end(),
        [](const ValidationIssue& issue) { return issue.severity == IssueSeverity::Error; });
}

bool ValidationReport::has(IssueCode code) const
{
    return std::any_of(issues.begin(), issues.end(),
        [code](const ValidationIssue& issue) { return issue.code == code; });
}

std::size_t ValidationReport::count(IssueCode code) const
{
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(),
        [code](const ValidationIssue& issue) { return issue.code == code; }));
}

std::size_t ValidationReport::count(IssueSeverity severity) const
{
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(),
        [severity](const ValidationIssue& issue) { return issue.severity == severity; }));
}

ValidationReport validateResponsibility(const Responsibility& responsibility, const ValidationContext& context)
{
    ValidationReport report;

    if (isBlank(responsibility.title)) {
        addError(report, IssueCode::TitleRequired, "title", "a responsibility needs a non-empty title");
    }

    const double fraction = responsibility.progress.fraction;
    if (fraction < 0.0 || fraction > 1.0) {
        addError(report, IssueCode::ProgressOutOfRange, "progress",
            "progress fraction must be within 0..1");
    }

    if (responsibility.estimatedEffort.hasValue()) {
        const EffortEstimate& estimate = responsibility.estimatedEffort.value();
        if (!estimate.isPlausible()) {
            addError(report, IssueCode::ImplausibleEffortEstimate, "estimatedEffort",
                "optimistic <= typical <= conservative must hold and none may be negative");
        }
        if (estimate.typical.isZero()) {
            addWarning(report, IssueCode::ImplausibleEffortEstimate, "estimatedEffort",
                "a typical effort of zero is implausible");
        }
        if (estimate.conservative > core::Duration::fromMinutes(365.0 * 24.0 * 60.0)) {
            addWarning(report, IssueCode::ImplausibleEffortEstimate, "estimatedEffort",
                "conservative effort exceeds one year; split the responsibility");
        }
    }

    if (responsibility.remainingEffort.hasValue() && responsibility.remainingEffort.value().isNegative()) {
        addError(report, IssueCode::NegativeRemainingEffort, "remainingEffort",
            "remaining effort cannot be negative");
    }

    if (responsibility.earliestStart && responsibility.targetDate
        && *responsibility.targetDate < *responsibility.earliestStart) {
        addError(report, IssueCode::TargetBeforeEarliestStart, "targetDate",
            "target date is before the earliest start");
    }
    if (responsibility.targetDate && responsibility.deadline
        && *responsibility.deadline < *responsibility.targetDate) {
        addError(report, IssueCode::DeadlineBeforeTarget, "deadline",
            "deadline is before the target date");
    }
    if (responsibility.earliestStart && responsibility.deadline
        && *responsibility.deadline < *responsibility.earliestStart) {
        addError(report, IssueCode::DeadlineBeforeEarliestStart, "deadline",
            "deadline is before the earliest start");
    }

    if (responsibility.parentId) {
        if (*responsibility.parentId == responsibility.id) {
            addError(report, IssueCode::ParentIsSelf, "parentId",
                "a responsibility cannot be its own parent");
        } else if (!context.knownResponsibilityIds.empty()
            && std::find(context.knownResponsibilityIds.begin(), context.knownResponsibilityIds.end(),
                   *responsibility.parentId)
                == context.knownResponsibilityIds.end()) {
            addError(report, IssueCode::ParentNotFound, "parentId",
                "parent responsibility does not exist");
        }
    }

    if (responsibility.status == LifecycleState::Submitted
        || responsibility.status == LifecycleState::AwaitingEvaluation) {
        if (fraction < 1.0) {
            addError(report, IssueCode::LifecycleInconsistent, "status",
                "work cannot be submitted or evaluated before it is complete");
        }
    } else if (responsibility.status == LifecycleState::Completed && fraction < 1.0) {
        addWarning(report, IssueCode::LifecycleInconsistent, "status",
            "completed responsibility reports incomplete progress");
    } else if (responsibility.status == LifecycleState::InProgress && fraction >= 1.0) {
        addWarning(report, IssueCode::LifecycleInconsistent, "status",
            "progress is complete but the responsibility is still in progress");
    } else if (responsibility.status == LifecycleState::Blocked
        && !context.hasUnresolvedDependencies) {
        addWarning(report, IssueCode::BlockedWithoutUnresolvedDependency, "status",
            "responsibility is blocked but no unresolved dependency was reported");
    }

    if (context.completionThreshold) {
        const bool reached = fraction + 1e-9 >= *context.completionThreshold;
        if (responsibility.progress.reachedCompletionThreshold && !reached) {
            addError(report, IssueCode::CompletionThresholdInconsistent, "progress",
                "completion threshold flagged but the fraction is below the threshold");
        }
    }

    if (responsibility.deadlineType == DeadlineType::None && responsibility.deadline) {
        addWarning(report, IssueCode::DeadlineTypeInconsistent, "deadlineType",
            "a deadline is set but the deadline type is 'none'");
    }
    if (responsibility.deadlineType == DeadlineType::Hard && !responsibility.deadline) {
        addWarning(report, IssueCode::DeadlineTypeInconsistent, "deadline",
            "a hard deadline is declared without a deadline value");
    }

    if (context.now && responsibility.deadline && responsibility.isOpen()
        && *responsibility.deadline < *context.now) {
        addWarning(report, IssueCode::LifecycleInconsistent, "deadline",
            "the deadline has passed but the responsibility is still open");
    }

    return report;
}

const char* toString(IssueCode code)
{
    switch (code) {
    case IssueCode::TitleRequired: return "title-required";
    case IssueCode::ImplausibleEffortEstimate: return "implausible-effort-estimate";
    case IssueCode::NegativeRemainingEffort: return "negative-remaining-effort";
    case IssueCode::DeadlineBeforeTarget: return "deadline-before-target";
    case IssueCode::DeadlineBeforeEarliestStart: return "deadline-before-earliest-start";
    case IssueCode::TargetBeforeEarliestStart: return "target-before-earliest-start";
    case IssueCode::ParentNotFound: return "parent-not-found";
    case IssueCode::ParentIsSelf: return "parent-is-self";
    case IssueCode::LifecycleInconsistent: return "lifecycle-inconsistent";
    case IssueCode::ProgressOutOfRange: return "progress-out-of-range";
    case IssueCode::CompletionThresholdInconsistent: return "completion-threshold-inconsistent";
    case IssueCode::DeadlineTypeInconsistent: return "deadline-type-inconsistent";
    case IssueCode::BlockedWithoutUnresolvedDependency: return "blocked-without-unresolved-dependency";
    }
    return "unknown";
}

const char* toString(IssueSeverity severity)
{
    switch (severity) {
    case IssueSeverity::Error: return "error";
    case IssueSeverity::Warning: return "warning";
    case IssueSeverity::Information: return "information";
    }
    return "unknown";
}

} // namespace equilorien::responsibilities
