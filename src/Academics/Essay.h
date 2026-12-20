#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

// The stages of a long-form assignment. They are configuration, not a fixed
// pipeline: a plan may omit a stage, and a custom stage keeps its own name.
enum class EssayStageKind {
    PromptAnalysis,
    Evidence,
    Outline,
    Drafting,
    Revision,
    Verification,
    Submission
};

[[nodiscard]] const char* toString(EssayStageKind kind);

struct EssayStage {
    EssayStageKind kind{EssayStageKind::Drafting};
    std::string name;
    // Time for a complete pass and the least time that still produces a usable
    // artifact. A stage below its minimum is not marked viable.
    core::Duration estimatedDuration;
    core::Duration minimumViableDuration;
    bool requiredForSubmission{true};
    bool complete{false};
    // Share of the rubric this stage can influence.
    double rubricWeight{0.0};
};

struct RubricCriterion {
    std::string id;
    std::string description;
    double weight{1.0};
    double maxPoints{100.0};
    // Where the draft is now and where a fully polished submission could be.
    double currentScore{0.0};
    double achievableScore{0.0};
};

struct WordCountRequirement {
    int minimum{0};
    std::optional<int> maximum;
    int current{0};
    // Words produced per minute of drafting, used to project the count.
    double wordsPerMinute{0.0};

    [[nodiscard]] bool satisfied() const;
    [[nodiscard]] bool satisfiedAfter(int projectedWords) const;
};

struct EssaySubmissionConditions {
    bool outlineComplete{false};
    bool draftComplete{false};
    bool verificationComplete{false};
    bool citationsComplete{false};
    bool peerReviewComplete{true};
    std::optional<core::Instant> deadline;
};

// Revision benefit with diminishing returns. The parameters are a declared
// model, not a law of writing: tau is the minutes at which roughly 63% of the
// attainable revision gain has been realised.
struct RevisionModel {
    double tauMinutes{60.0};
    // Fraction of the current-to-achievable rubric gap a full revision can win.
    double attainableFraction{1.0};
    // The first complete draft already earns this share of the gap without
    // any revision; revision is an improvement on top of it.
    double firstDraftShare{0.6};
};

struct EssayPlan {
    std::vector<EssayStage> stages;
    std::vector<RubricCriterion> rubric;
    WordCountRequirement wordCount;
    EssaySubmissionConditions conditions;
    RevisionModel revision;
};

// Producing the first complete draft and improving a complete draft are
// different problems with different marginal benefits.
enum class EssayMode { FirstCompleteDraft, ImproveCompleteDraft };

struct EssayStagePlan {
    EssayStageKind kind{EssayStageKind::Drafting};
    core::Duration time;
    bool complete{false};
    bool viable{false};
    // Time still missing for the stage's minimum viable artifact.
    core::Duration shortfall;
};

struct EssayAllocation {
    EssayMode mode{EssayMode::FirstCompleteDraft};
    std::vector<EssayStagePlan> stages;
    core::Duration timeUsed;
    core::Duration unallocated;
    double expectedRubricScore{0.0};
    double maximumRubricScore{0.0};
    double marginalRevisionBenefit{0.0};
    bool draftComplete{false};
    bool submissionReady{false};
    // Conditions or stages that prevent submission after this allocation.
    std::vector<std::string> blockingConditions;
    std::string rationale;
};

// Sum of the minimum viable durations of incomplete required stages: the
// shortest plan that produces a usable, submittable artifact.
[[nodiscard]] core::Duration minimumViableCompletion(const EssayPlan& plan);

// True when every required stage is complete, the word count is met and every
// declared submission condition holds.
[[nodiscard]] bool submissionReady(const EssayPlan& plan);

[[nodiscard]] std::vector<std::string> blockingConditions(const EssayPlan& plan);

// Rubric score (weighted, normalised to 0..max) after a number of revision
// minutes. Diminishing returns: the first minutes are worth more than later
// ones, and the gain never exceeds the attainable gap.
[[nodiscard]] double revisionBenefit(const EssayPlan& plan, double revisionMinutes);
[[nodiscard]] double revisionMarginalBenefit(const EssayPlan& plan, double revisionMinutes,
                                            double deltaMinutes = 15.0);

// Distributes a time budget over the stages. In FirstCompleteDraft mode the
// budget goes to producing a complete draft before polish; in
// ImproveCompleteDraft mode it goes to revision and verification, and a plan
// without a complete draft is reported as blocking rather than pretended.
[[nodiscard]] core::Result<EssayAllocation> allocateEssayTime(const EssayPlan& plan,
                                                             core::Duration budget,
                                                             EssayMode mode);

} // namespace equilorien::academics
