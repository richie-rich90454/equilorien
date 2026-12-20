#include "Academics/Essay.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace equilorien::academics {
namespace {

const EssayStage* findStage(const EssayPlan& plan, EssayStageKind kind)
{
    for (const EssayStage& stage : plan.stages) {
        if (stage.kind == kind) {
            return &stage;
        }
    }
    return nullptr;
}

bool stageComplete(const EssayPlan& plan, EssayStageKind kind)
{
    const EssayStage* stage = findStage(plan, kind);
    return stage != nullptr && stage->complete;
}

double weightedRubricScore(const EssayPlan& plan, bool achievable)
{
    double weighted = 0.0;
    double totalWeight = 0.0;
    for (const RubricCriterion& criterion : plan.rubric) {
        const double maximum = criterion.maxPoints > 0.0 ? criterion.maxPoints : 1.0;
        const double score = achievable ? criterion.achievableScore : criterion.currentScore;
        weighted += criterion.weight * (score / maximum);
        totalWeight += criterion.weight;
    }
    if (totalWeight <= 0.0) {
        return 0.0;
    }
    return 100.0 * weighted / totalWeight;
}

int projectedWords(const EssayPlan& plan, std::int64_t draftingSeconds)
{
    const double minutes = static_cast<double>(draftingSeconds) / 60.0;
    return plan.wordCount.current
        + static_cast<int>(std::lround(minutes * plan.wordCount.wordsPerMinute));
}

std::int64_t requiredStageShortfall(const EssayPlan& plan)
{
    std::int64_t total = 0;
    for (const EssayStage& stage : plan.stages) {
        if (stage.requiredForSubmission && !stage.complete) {
            total += std::max<std::int64_t>(0, stage.minimumViableDuration.seconds());
        }
    }
    return total;
}

} // namespace

const char* toString(EssayStageKind kind)
{
    switch (kind) {
    case EssayStageKind::PromptAnalysis: return "prompt-analysis";
    case EssayStageKind::Evidence: return "evidence";
    case EssayStageKind::Outline: return "outline";
    case EssayStageKind::Drafting: return "drafting";
    case EssayStageKind::Revision: return "revision";
    case EssayStageKind::Verification: return "verification";
    case EssayStageKind::Submission: return "submission";
    }
    return "unknown";
}

bool WordCountRequirement::satisfied() const
{
    return satisfiedAfter(current);
}

bool WordCountRequirement::satisfiedAfter(int projectedWords) const
{
    if (projectedWords < minimum) {
        return false;
    }
    return !maximum || projectedWords <= *maximum;
}

core::Duration minimumViableCompletion(const EssayPlan& plan)
{
    return core::Duration::fromSeconds(requiredStageShortfall(plan));
}

bool submissionReady(const EssayPlan& plan)
{
    return blockingConditions(plan).empty();
}

std::vector<std::string> blockingConditions(const EssayPlan& plan)
{
    std::vector<std::string> blocking;
    for (const EssayStage& stage : plan.stages) {
        if (stage.requiredForSubmission && !stage.complete) {
            blocking.push_back(std::string("stage: ") + toString(stage.kind) + " incomplete");
        }
    }
    if (!plan.wordCount.satisfied()) {
        blocking.push_back("word count: " + std::to_string(plan.wordCount.current) + " of "
            + std::to_string(plan.wordCount.minimum));
    }
    const EssaySubmissionConditions& conditions = plan.conditions;
    const bool outline = conditions.outlineComplete || stageComplete(plan, EssayStageKind::Outline);
    const bool draft = conditions.draftComplete || stageComplete(plan, EssayStageKind::Drafting);
    const bool verification = conditions.verificationComplete
        || stageComplete(plan, EssayStageKind::Verification);
    if (!outline) {
        blocking.push_back("condition: outline incomplete");
    }
    if (!draft) {
        blocking.push_back("condition: draft incomplete");
    }
    if (!verification) {
        blocking.push_back("condition: verification incomplete");
    }
    if (!conditions.citationsComplete) {
        blocking.push_back("condition: citations incomplete");
    }
    if (!conditions.peerReviewComplete) {
        blocking.push_back("condition: peer review incomplete");
    }
    return blocking;
}

double revisionBenefit(const EssayPlan& plan, double revisionMinutes)
{
    const double current = weightedRubricScore(plan, false);
    const double achievable = weightedRubricScore(plan, true);
    const double gap = std::max(0.0, achievable - current);
    if (revisionMinutes <= 0.0 || plan.revision.tauMinutes <= 0.0) {
        return current;
    }
    const double progress = 1.0 - std::exp(-revisionMinutes / plan.revision.tauMinutes);
    const double attainable = std::clamp(plan.revision.attainableFraction, 0.0, 1.0);
    return std::min(achievable, current + gap * attainable * progress);
}

double revisionMarginalBenefit(const EssayPlan& plan, double revisionMinutes, double deltaMinutes)
{
    if (deltaMinutes <= 0.0) {
        return 0.0;
    }
    return revisionBenefit(plan, revisionMinutes + deltaMinutes) - revisionBenefit(plan, revisionMinutes);
}

core::Result<EssayAllocation> allocateEssayTime(const EssayPlan& plan, core::Duration budget, EssayMode mode)
{
    if (budget.isNegative()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "essay time budget must not be negative");
    }

    EssayAllocation allocation;
    allocation.mode = mode;
    allocation.maximumRubricScore = weightedRubricScore(plan, true);
    std::int64_t remaining = budget.seconds();

    for (const EssayStage& stage : plan.stages) {
        EssayStagePlan entry;
        entry.kind = stage.kind;
        entry.complete = stage.complete;
        entry.viable = stage.complete;
        allocation.stages.push_back(entry);
    }
    auto entryFor = [&allocation](EssayStageKind kind) -> EssayStagePlan* {
        for (EssayStagePlan& entry : allocation.stages) {
            if (entry.kind == kind) {
                return &entry;
            }
        }
        return nullptr;
    };

    const bool draftAlreadyComplete = stageComplete(plan, EssayStageKind::Drafting)
        && plan.wordCount.satisfied();
    const bool improvementMode = mode == EssayMode::ImproveCompleteDraft;
    if (improvementMode && !draftAlreadyComplete) {
        allocation.blockingConditions.push_back("improvement mode requires a complete draft");
    }

    // Adds at most limitSeconds to one stage. A stage is complete only when it
    // received its full estimated duration.
    auto spend = [&](EssayStageKind kind, std::int64_t limitSeconds) {
        EssayStagePlan* entry = entryFor(kind);
        const EssayStage* declared = findStage(plan, kind);
        if (entry == nullptr || declared == nullptr || entry->complete || remaining <= 0
            || limitSeconds <= 0) {
            return;
        }
        const std::int64_t spent = std::min(limitSeconds, remaining);
        entry->time = entry->time + core::Duration::fromSeconds(spent);
        remaining -= spent;
        entry->viable = entry->time >= declared->minimumViableDuration;
        entry->shortfall = core::Duration::fromSeconds(
            std::max<std::int64_t>(0, declared->minimumViableDuration.seconds() - entry->time.seconds()));
        if (entry->time >= declared->estimatedDuration) {
            entry->complete = true;
        }
    };

    if (!draftAlreadyComplete) {
        // First make every required stage usable.
        for (const EssayStage& stage : plan.stages) {
            if (!stage.requiredForSubmission) {
                continue;
            }
            const EssayStagePlan* entry = entryFor(stage.kind);
            const std::int64_t missing = entry == nullptr ? stage.minimumViableDuration.seconds()
                : stage.minimumViableDuration.seconds() - entry->time.seconds();
            spend(stage.kind, std::max<std::int64_t>(0, missing));
        }
        // Then finish the draft itself before polishing anything.
        if (const EssayStagePlan* drafting = entryFor(EssayStageKind::Drafting); drafting != nullptr) {
            const EssayStage* declared = findStage(plan, EssayStageKind::Drafting);
            if (declared != nullptr) {
                spend(EssayStageKind::Drafting, declared->estimatedDuration.seconds() - drafting->time.seconds());
            }
        }
        for (const EssayStage& stage : plan.stages) {
            if (!stage.requiredForSubmission) {
                continue;
            }
            const EssayStagePlan* entry = entryFor(stage.kind);
            if (entry != nullptr) {
                spend(stage.kind, stage.estimatedDuration.seconds() - entry->time.seconds());
            }
        }
    }

    std::int64_t draftingSeconds = 0;
    if (const EssayStagePlan* drafting = entryFor(EssayStageKind::Drafting); drafting != nullptr) {
        draftingSeconds = drafting->time.seconds();
    }
    const int words = projectedWords(plan, draftingSeconds);
    const bool draftComplete = (stageComplete(plan, EssayStageKind::Drafting)
        || [&] {
               const EssayStagePlan* drafting = entryFor(EssayStageKind::Drafting);
               return drafting != nullptr && drafting->complete;
           }())
        && plan.wordCount.satisfiedAfter(words);
    allocation.draftComplete = draftAlreadyComplete || draftComplete;

    double revisionMinutes = 0.0;
    if (remaining > 0 && allocation.draftComplete) {
        if (EssayStagePlan* revision = entryFor(EssayStageKind::Revision); revision != nullptr) {
            revision->time = revision->time + core::Duration::fromSeconds(remaining);
            revisionMinutes = revision->time.minutes();
            revision->viable = revision->time.seconds() > 0;
            const EssayStage* declared = findStage(plan, EssayStageKind::Revision);
            if (declared != nullptr && revision->time >= declared->estimatedDuration) {
                revision->complete = true;
            }
            remaining = 0;
        }
    }

    allocation.timeUsed = budget - core::Duration::fromSeconds(remaining);
    allocation.unallocated = core::Duration::fromSeconds(remaining);

    const double current = weightedRubricScore(plan, false);
    const double achievable = weightedRubricScore(plan, true);
    const double gap = std::max(0.0, achievable - current);
    const double firstDraftShare = std::clamp(plan.revision.firstDraftShare, 0.0, 1.0);
    const double attainable = std::clamp(plan.revision.attainableFraction, 0.0, 1.0);

    double expected = current;
    if (draftAlreadyComplete) {
        expected = revisionBenefit(plan, revisionMinutes);
    } else if (draftComplete) {
        expected = current + gap * firstDraftShare;
        if (revisionMinutes > 0.0 && attainable > firstDraftShare && plan.revision.tauMinutes > 0.0) {
            expected += gap * (attainable - firstDraftShare)
                * (1.0 - std::exp(-revisionMinutes / plan.revision.tauMinutes));
        }
    } else {
        const EssayStage* declared = findStage(plan, EssayStageKind::Drafting);
        const double stageFraction = declared != nullptr && declared->estimatedDuration.seconds() > 0
            ? static_cast<double>(draftingSeconds) / static_cast<double>(declared->estimatedDuration.seconds())
            : 0.0;
        const double wordFraction = plan.wordCount.minimum > 0
            ? static_cast<double>(words) / static_cast<double>(plan.wordCount.minimum)
            : 1.0;
        const double progress = std::clamp(std::min(stageFraction, wordFraction), 0.0, 1.0);
        expected = current + gap * firstDraftShare * progress;
    }
    allocation.expectedRubricScore = std::clamp(expected, current, achievable);
    allocation.marginalRevisionBenefit = revisionMarginalBenefit(plan, revisionMinutes);

    const EssaySubmissionConditions& conditions = plan.conditions;
    auto finalComplete = [&](EssayStageKind kind) {
        const EssayStagePlan* entry = entryFor(kind);
        return stageComplete(plan, kind) || (entry != nullptr && entry->complete);
    };
    const bool outline = conditions.outlineComplete || finalComplete(EssayStageKind::Outline);
    const bool draft = conditions.draftComplete || finalComplete(EssayStageKind::Drafting);
    const bool verification = conditions.verificationComplete || finalComplete(EssayStageKind::Verification);
    if (!outline) {
        allocation.blockingConditions.push_back("condition: outline incomplete");
    }
    if (!draft || !allocation.draftComplete) {
        allocation.blockingConditions.push_back("condition: draft incomplete");
    }
    if (!verification) {
        allocation.blockingConditions.push_back("condition: verification incomplete");
    }
    if (!conditions.citationsComplete) {
        allocation.blockingConditions.push_back("condition: citations incomplete");
    }
    if (!conditions.peerReviewComplete) {
        allocation.blockingConditions.push_back("condition: peer review incomplete");
    }
    if (!plan.wordCount.satisfiedAfter(words)) {
        allocation.blockingConditions.push_back("word count: " + std::to_string(words) + " of "
            + std::to_string(plan.wordCount.minimum));
    }
    allocation.submissionReady = allocation.blockingConditions.empty();

    if (improvementMode && draftAlreadyComplete) {
        allocation.rationale = revisionMinutes > 0.0
            ? "improving a complete draft: revision has diminishing marginal benefit"
            : "complete draft; no time left for improvement";
    } else if (improvementMode) {
        allocation.rationale = "no complete draft: the budget first produces the draft";
    } else {
        allocation.rationale = allocation.draftComplete
            ? "complete draft reached; remaining time goes to improvement"
            : "budget did not reach a complete draft";
    }
    return allocation;
}

} // namespace equilorien::academics
