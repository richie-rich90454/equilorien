#include "Academics/Essay.h"

#include "TestHarness.h"

#include <string>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

EssayStage stage(EssayStageKind kind, double estimatedMinutes, double minimumMinutes,
                 bool required = true, bool complete = false)
{
    EssayStage result;
    result.kind = kind;
    result.name = toString(kind);
    result.estimatedDuration = core::Duration::fromMinutes(estimatedMinutes);
    result.minimumViableDuration = core::Duration::fromMinutes(minimumMinutes);
    result.requiredForSubmission = required;
    result.complete = complete;
    return result;
}

EssayPlan draftPlan()
{
    EssayPlan plan;
    plan.stages = {
        stage(EssayStageKind::Outline, 20, 10),
        stage(EssayStageKind::Drafting, 60, 20),
        stage(EssayStageKind::Revision, 60, 10, false),
        stage(EssayStageKind::Verification, 10, 5),
    };
    plan.rubric = {{"argument", "Argument", 1.0, 100.0, 50.0, 90.0}};
    plan.wordCount.minimum = 500;
    plan.wordCount.current = 0;
    plan.wordCount.wordsPerMinute = 10.0;
    plan.conditions.citationsComplete = true;
    plan.conditions.peerReviewComplete = true;
    return plan;
}

EssayPlan completeDraftPlan()
{
    EssayPlan plan = draftPlan();
    plan.wordCount.current = 600;
    for (EssayStage& entry : plan.stages) {
        if (entry.kind == EssayStageKind::Drafting) {
            entry.complete = true;
        }
    }
    return plan;
}

} // namespace

TEST(EssayMinimumViableCompletionSumsRequiredStages)
{
    const EssayPlan plan = draftPlan();
    // outline 10 + drafting 20 + verification 5; revision is not required.
    EXPECT_EQ(minimumViableCompletion(plan).minutes(), 35.0);
}

TEST(EssayRevisionBenefitDiminishes)
{
    const EssayPlan plan = completeDraftPlan();
    const double at30 = revisionBenefit(plan, 30.0);
    const double at60 = revisionBenefit(plan, 60.0);
    const double at120 = revisionBenefit(plan, 120.0);
    EXPECT_TRUE(at60 > at30);
    EXPECT_TRUE(at120 > at60);
    // First thirty minutes buy more than the next thirty.
    EXPECT_TRUE(at60 - at30 > at120 - at60);
    EXPECT_TRUE(at120 < 90.0); // never exceeds the attainable score
    EXPECT_TRUE(revisionMarginalBenefit(plan, 30.0) > revisionMarginalBenefit(plan, 120.0));
    EXPECT_NEAR(revisionBenefit(plan, 0.0), 50.0, 1e-9);
}

TEST(EssaySubmissionReadiness)
{
    EssayPlan plan = draftPlan();
    EXPECT_FALSE(submissionReady(plan)); // no stage complete, no words

    plan = completeDraftPlan();
    // Outline and verification are still incomplete.
    EXPECT_FALSE(submissionReady(plan));
    for (EssayStage& entry : plan.stages) {
        entry.complete = true;
    }
    EXPECT_TRUE(submissionReady(plan));

    plan.conditions.citationsComplete = false;
    EXPECT_FALSE(submissionReady(plan));
    EXPECT_TRUE(blockingConditions(plan).size() >= 1);
}

TEST(EssayFirstDraftModePrioritizesDrafting)
{
    const EssayPlan plan = draftPlan();
    const auto allocation = allocateEssayTime(plan, core::Duration::fromMinutes(60),
                                              EssayMode::FirstCompleteDraft);
    EXPECT_TRUE(allocation.hasValue());
    if (!allocation.hasValue()) {
        return;
    }
    // Outline minimum, drafting minimum + the rest toward the draft, verification minimum.
    double draftingMinutes = 0.0;
    for (const EssayStagePlan& entry : allocation.value().stages) {
        if (entry.kind == EssayStageKind::Drafting) {
            draftingMinutes = entry.time.minutes();
        }
    }
    EXPECT_TRUE(draftingMinutes >= 20.0);
    EXPECT_FALSE(allocation.value().draftComplete);
    EXPECT_TRUE(allocation.value().expectedRubricScore > 50.0);
    EXPECT_TRUE(allocation.value().expectedRubricScore <= 90.0);
}

TEST(EssayFirstDraftCanBecomeSubmittable)
{
    const EssayPlan plan = draftPlan();
    const auto allocation = allocateEssayTime(plan, core::Duration::fromMinutes(240),
                                              EssayMode::FirstCompleteDraft);
    EXPECT_TRUE(allocation.hasValue());
    if (!allocation.hasValue()) {
        return;
    }
    EXPECT_TRUE(allocation.value().draftComplete);
    EXPECT_TRUE(allocation.value().submissionReady);
    EXPECT_TRUE(allocation.value().expectedRubricScore > 50.0);
}

TEST(EssayImprovementModeRequiresCompleteDraft)
{
    const EssayPlan incomplete = draftPlan();
    const auto blocked = allocateEssayTime(incomplete, core::Duration::fromMinutes(30),
                                           EssayMode::ImproveCompleteDraft);
    EXPECT_TRUE(blocked.hasValue());
    if (!blocked.hasValue()) {
        return;
    }
    bool reported = false;
    for (const std::string& reason : blocked.value().blockingConditions) {
        reported = reported || reason.find("improvement mode") != std::string::npos;
    }
    EXPECT_TRUE(reported);
    EXPECT_FALSE(blocked.value().submissionReady);

    const EssayPlan complete = completeDraftPlan();
    const auto improved = allocateEssayTime(complete, core::Duration::fromMinutes(45),
                                            EssayMode::ImproveCompleteDraft);
    EXPECT_TRUE(improved.hasValue());
    if (!improved.hasValue()) {
        return;
    }
    for (const EssayStagePlan& entry : improved.value().stages) {
        if (entry.kind == EssayStageKind::Drafting) {
            EXPECT_EQ(entry.time.minutes(), 0.0);
        }
        if (entry.kind == EssayStageKind::Revision) {
            EXPECT_EQ(entry.time.minutes(), 45.0);
        }
    }
    EXPECT_TRUE(improved.value().marginalRevisionBenefit > 0.0);
    EXPECT_TRUE(improved.value().rationale.find("diminishing") != std::string::npos);
}

TEST(EssayWordCountBounds)
{
    WordCountRequirement requirement;
    requirement.minimum = 500;
    requirement.maximum = 800;
    EXPECT_FALSE(requirement.satisfiedAfter(499));
    EXPECT_TRUE(requirement.satisfiedAfter(500));
    EXPECT_TRUE(requirement.satisfiedAfter(800));
    EXPECT_FALSE(requirement.satisfiedAfter(801));
}

TEST(EssayRejectsNegativeBudget)
{
    EXPECT_FALSE(allocateEssayTime(draftPlan(), core::Duration::fromMinutes(-1),
                                   EssayMode::FirstCompleteDraft).hasValue());
}
