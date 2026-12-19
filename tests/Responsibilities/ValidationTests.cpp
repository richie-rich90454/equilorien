#include "TestHarness.h"
#include "TestSupport.h"

#include "Responsibilities/Progress.h"
#include "Responsibilities/Validation.h"

#include <chrono>

using namespace equilorien::responsibilities;
namespace core = equilorien::core;
using equilorien::testing::minutes;
using equilorien::testing::responsibilityId;

namespace {

core::Instant instant(int seconds)
{
    return core::Instant{} + std::chrono::seconds(seconds);
}

Responsibility makeValidResponsibility()
{
    Responsibility responsibility;
    responsibility.id = responsibilityId("r1");
    responsibility.title = "Write report";
    responsibility.status = LifecycleState::Active;
    responsibility.estimatedEffort = core::Metric<EffortEstimate>::estimated(
        EffortEstimate{minutes(30), minutes(60), minutes(120)});
    responsibility.remainingEffort = core::Metric<core::Duration>::estimated(minutes(60));
    responsibility.progress = makeProgress(0.4, 1.0);
    responsibility.deadlineType = DeadlineType::Flexible;
    return responsibility;
}

} // namespace

TEST(ValidationAcceptsValidResponsibility)
{
    const ValidationReport report = validateResponsibility(makeValidResponsibility());
    EXPECT_FALSE(report.hasErrors());
    EXPECT_TRUE(report.issues.empty());
}

TEST(ValidationTitleRequired)
{
    Responsibility responsibility = makeValidResponsibility();
    responsibility.title = "   \t";
    const ValidationReport report = validateResponsibility(responsibility);
    EXPECT_TRUE(report.has(IssueCode::TitleRequired));
    EXPECT_TRUE(report.hasErrors());
}

TEST(ValidationEffortEstimate)
{
    Responsibility responsibility = makeValidResponsibility();
    responsibility.estimatedEffort = core::Metric<EffortEstimate>::estimated(
        EffortEstimate{minutes(90), minutes(60), minutes(120)}); // optimistic > typical
    ValidationReport report = validateResponsibility(responsibility);
    EXPECT_TRUE(report.has(IssueCode::ImplausibleEffortEstimate));
    EXPECT_TRUE(report.hasErrors());

    responsibility.estimatedEffort = core::Metric<EffortEstimate>::estimated(
        EffortEstimate{minutes(0), minutes(0), minutes(0)});
    report = validateResponsibility(responsibility);
    EXPECT_TRUE(report.has(IssueCode::ImplausibleEffortEstimate));
    // Zero is plausible ordering-wise but warned about.
    EXPECT_EQ(report.count(IssueSeverity::Warning), std::size_t{1});
}

TEST(ValidationNegativeRemainingEffort)
{
    Responsibility responsibility = makeValidResponsibility();
    responsibility.remainingEffort = core::Metric<core::Duration>::estimated(minutes(-10));
    const ValidationReport report = validateResponsibility(responsibility);
    EXPECT_TRUE(report.has(IssueCode::NegativeRemainingEffort));
    EXPECT_TRUE(report.hasErrors());
}

TEST(ValidationDeadlineOrdering)
{
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.targetDate = instant(1000);
        responsibility.deadline = instant(500);
        EXPECT_TRUE(validateResponsibility(responsibility).has(IssueCode::DeadlineBeforeTarget));
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.earliestStart = instant(2000);
        responsibility.targetDate = instant(1000);
        EXPECT_TRUE(validateResponsibility(responsibility).has(IssueCode::TargetBeforeEarliestStart));
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.earliestStart = instant(2000);
        responsibility.deadline = instant(1500);
        EXPECT_TRUE(validateResponsibility(responsibility).has(IssueCode::DeadlineBeforeEarliestStart));
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.earliestStart = instant(100);
        responsibility.targetDate = instant(200);
        responsibility.deadline = instant(300);
        EXPECT_FALSE(validateResponsibility(responsibility).hasErrors());
    }
}

TEST(ValidationParentExistence)
{
    Responsibility responsibility = makeValidResponsibility();
    responsibility.parentId = responsibilityId("missing");
    ValidationContext context;
    context.knownResponsibilityIds = {responsibility.id};
    EXPECT_TRUE(validateResponsibility(responsibility, context).has(IssueCode::ParentNotFound));

    responsibility.parentId = responsibility.id;
    EXPECT_TRUE(validateResponsibility(responsibility, context).has(IssueCode::ParentIsSelf));
}

TEST(ValidationLifecycleConsistency)
{
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.status = LifecycleState::Submitted;
        responsibility.progress = makeProgress(0.5, 1.0);
        const ValidationReport report = validateResponsibility(responsibility);
        EXPECT_TRUE(report.has(IssueCode::LifecycleInconsistent));
        EXPECT_TRUE(report.hasErrors());
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.status = LifecycleState::Completed;
        responsibility.progress = makeProgress(0.5, 1.0);
        const ValidationReport report = validateResponsibility(responsibility);
        EXPECT_TRUE(report.has(IssueCode::LifecycleInconsistent));
        EXPECT_FALSE(report.hasErrors()); // warning only
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.status = LifecycleState::InProgress;
        responsibility.progress = makeProgress(1.0, 1.0);
        EXPECT_TRUE(validateResponsibility(responsibility).has(IssueCode::LifecycleInconsistent));
    }
}

TEST(ValidationProgressAndThreshold)
{
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.progress.fraction = 1.5;
        EXPECT_TRUE(validateResponsibility(responsibility).has(IssueCode::ProgressOutOfRange));
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.progress = Progress{0.5, true};
        ValidationContext context;
        context.completionThreshold = 0.9;
        EXPECT_TRUE(validateResponsibility(responsibility, context)
                        .has(IssueCode::CompletionThresholdInconsistent));
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.progress = makeProgress(0.95, 0.9);
        ValidationContext context;
        context.completionThreshold = 0.9;
        EXPECT_FALSE(validateResponsibility(responsibility, context)
                         .has(IssueCode::CompletionThresholdInconsistent));
    }
}

TEST(ValidationDeadlineTypeConsistency)
{
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.deadline = instant(1000);
        responsibility.deadlineType = DeadlineType::None;
        EXPECT_TRUE(validateResponsibility(responsibility).has(IssueCode::DeadlineTypeInconsistent));
    }
    {
        Responsibility responsibility = makeValidResponsibility();
        responsibility.deadlineType = DeadlineType::Hard;
        EXPECT_TRUE(validateResponsibility(responsibility).has(IssueCode::DeadlineTypeInconsistent));
    }
}

TEST(ValidationBlockedState)
{
    Responsibility responsibility = makeValidResponsibility();
    responsibility.status = LifecycleState::Blocked;

    ValidationContext withoutDependencies;
    withoutDependencies.hasUnresolvedDependencies = false;
    EXPECT_TRUE(validateResponsibility(responsibility, withoutDependencies)
                    .has(IssueCode::BlockedWithoutUnresolvedDependency));

    ValidationContext withDependencies;
    withDependencies.hasUnresolvedDependencies = true;
    EXPECT_FALSE(validateResponsibility(responsibility, withDependencies)
                     .has(IssueCode::BlockedWithoutUnresolvedDependency));
}

TEST(ValidationPastDeadlineWarns)
{
    Responsibility responsibility = makeValidResponsibility();
    responsibility.deadline = instant(500);
    responsibility.deadlineType = DeadlineType::Hard;
    ValidationContext context;
    context.now = instant(1000);
    const ValidationReport report = validateResponsibility(responsibility, context);
    EXPECT_FALSE(report.hasErrors());
    EXPECT_TRUE(report.has(IssueCode::LifecycleInconsistent));
}
