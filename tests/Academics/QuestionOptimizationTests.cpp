#include "Academics/QuestionOptimization.h"

#include "TestHarness.h"

#include <algorithm>
#include <limits>
#include <string>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

AssessmentComponent component(const std::string& id, double points, double minutes,
                               std::vector<QuestionId> dependsOn = {},
                               bool required = false)
{
    AssessmentComponent result;
    result.id = QuestionId(id);
    result.label = id;
    result.points = points;
    result.estimatedTime = core::Duration::fromMinutes(minutes);
    result.dependsOn = std::move(dependsOn);
    result.requiredForSubmission = required;
    return result;
}

QuestionOptimizationRequest calculusRequest()
{
    QuestionOptimizationRequest request;
    request.components = {
        component("q1", 10, 4),
        component("q2", 10, 5),
        component("q3", 15, 8),
        component("q4", 15, 12, {QuestionId("q3")}),
        component("q5", 20, 15),
        component("q6", 30, 25, {QuestionId("q3"), QuestionId("q4")}),
    };
    request.timeBudget = core::Duration::fromMinutes(30);
    return request;
}

bool contains(const std::vector<QuestionId>& ids, const std::string& id)
{
    return std::any_of(ids.begin(), ids.end(), [&](const QuestionId& entry) { return entry.value() == id; });
}

bool hasSelection(const QuestionOptimizationAlternative& alternative, const std::string& id)
{
    return std::any_of(alternative.selections.begin(), alternative.selections.end(),
        [&](const ComponentSelection& selection) { return selection.id.value() == id; });
}

} // namespace

TEST(QuestionOptimizerRejectsNonFiniteInputs)
{
    QuestionOptimizationRequest request = calculusRequest();
    request.components[0].points = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(optimizeQuestionWork(request).hasValue());

    request = calculusRequest();
    request.components[0].successLikelihood = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(optimizeQuestionWork(request).hasValue());

    request = calculusRequest();
    ComponentProgress progress;
    progress.id = request.components[0].id;
    progress.completedFraction = std::numeric_limits<double>::quiet_NaN();
    request.progress = {progress};
    EXPECT_FALSE(optimizeQuestionWork(request).hasValue());
}

TEST(QuestionOptimizerFindsBestFeasibleCombination)
{
    QuestionOptimizationRequest request = calculusRequest();
    request.includePartialCompletion = false;
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    EXPECT_TRUE(result.value().exactSearch);
    EXPECT_TRUE(result.value().anyFeasible);
    EXPECT_FALSE(result.value().alternatives.empty());
    const QuestionOptimizationAlternative& best = result.value().alternatives.front();
    // q1 + q2 + q3 + q4 = 29 minutes, 50 points.
    EXPECT_NEAR(best.expectedPoints, 50.0, 1e-9);
    EXPECT_EQ(best.timeUsed.minutes(), 29.0);
    for (const char* id : {"q1", "q2", "q3", "q4"}) {
        EXPECT_TRUE(hasSelection(best, id));
    }
    EXPECT_FALSE(best.autoSubmits);
}

TEST(QuestionOptimizerRespectsDependencies)
{
    QuestionOptimizationRequest request;
    request.components = {component("q3", 15, 8), component("q4", 15, 12, {QuestionId("q3")})};
    request.timeBudget = core::Duration::fromMinutes(12);
    request.includePartialCompletion = false;
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    for (const QuestionOptimizationAlternative& alternative : result.value().alternatives) {
        EXPECT_FALSE(hasSelection(alternative, "q4") && !hasSelection(alternative, "q3"));
    }
    // q4 alone does not fit its prerequisite, so only q3 (8 min) can be done.
    EXPECT_NEAR(result.value().alternatives.front().expectedPoints, 15.0, 1e-9);
}

TEST(QuestionOptimizerNeverSilentlyOmitsRequired)
{
    QuestionOptimizationRequest request = calculusRequest();
    request.includePartialCompletion = false;
    request.components[5].requiredForSubmission = true; // q6 needs 45 minutes of closure
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    EXPECT_TRUE(contains(result.value().unavoidableGaps, "q6"));
    for (const QuestionOptimizationAlternative& alternative : result.value().alternatives) {
        EXPECT_FALSE(alternative.submissionReady);
        EXPECT_TRUE(contains(alternative.requiredLeftUndone, "q6"));
    }
}

TEST(QuestionOptimizerOffersSubmissionReadyAlternative)
{
    QuestionOptimizationRequest request = calculusRequest();
    request.includePartialCompletion = false;
    request.components[4].requiredForSubmission = true; // q5 fits on its own
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    const auto& alternatives = result.value().alternatives;
    EXPECT_FALSE(alternatives.empty());
    // The most valuable alternative may leave q5 undone...
    EXPECT_TRUE(contains(alternatives.front().requiredLeftUndone, "q5"));
    // ...but a ready alternative is always offered when one exists.
    const bool hasReady = std::any_of(alternatives.begin(), alternatives.end(),
        [&](const QuestionOptimizationAlternative& alternative) {
            return alternative.submissionReady && hasSelection(alternative, "q5");
        });
    EXPECT_TRUE(hasReady);
}

TEST(QuestionOptimizerOffersPartialCompletion)
{
    QuestionOptimizationRequest request;
    request.components = {component("q1", 10, 4), component("q2", 10, 5), component("q3", 15, 8)};
    request.timeBudget = core::Duration::fromMinutes(10);
    request.includePartialCompletion = true;
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    const auto& alternatives = result.value().alternatives;
    EXPECT_FALSE(alternatives.empty());
    // q1 + q2 (9 min) plus one minute of q3: 20 + 15/8.
    EXPECT_NEAR(alternatives.front().expectedPoints, 20.0 + 15.0 / 8.0, 1e-9);
    const bool hasPartial = std::any_of(alternatives.begin(), alternatives.end(),
        [](const QuestionOptimizationAlternative& alternative) {
            return std::any_of(alternative.selections.begin(), alternative.selections.end(),
                [](const ComponentSelection& selection) {
                    return selection.plannedFraction > 0.0 && selection.plannedFraction < 1.0
                        && !selection.completesComponent;
                });
        });
    EXPECT_TRUE(hasPartial);
}

TEST(QuestionOptimizerUsesSuccessLikelihood)
{
    QuestionOptimizationRequest request;
    AssessmentComponent uncertain = component("uncertain", 10, 5);
    uncertain.successLikelihood = 0.5;
    request.components = {uncertain, component("reliable", 10, 5)};
    request.timeBudget = core::Duration::fromMinutes(5);
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    const QuestionOptimizationAlternative& best = result.value().alternatives.front();
    EXPECT_NEAR(best.expectedPoints, 10.0, 1e-9);
    EXPECT_TRUE(hasSelection(best, "reliable"));
}

TEST(QuestionOptimizerHandlesProgress)
{
    QuestionOptimizationRequest request;
    request.components = {component("q1", 10, 10)};
    request.progress = {{QuestionId("q1"), ComponentState::PartiallyDone, 0.5}};
    request.timeBudget = core::Duration::fromMinutes(5);
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    // Half the work remains: 5 minutes and 5 points.
    const QuestionOptimizationAlternative& best = result.value().alternatives.front();
    EXPECT_FALSE(best.selections.empty());
    EXPECT_NEAR(best.selections.front().time.minutes(), 5.0, 1e-9);
    EXPECT_NEAR(best.expectedPoints, 5.0, 1e-9);

    request.progress = {{QuestionId("q1"), ComponentState::Done, 1.0}};
    const auto done = optimizeQuestionWork(request);
    EXPECT_TRUE(done.hasValue());
    if (done.hasValue()) {
        EXPECT_FALSE(done.value().anyFeasible);
    }
}

TEST(QuestionOptimizerRejectsInvalidInput)
{
    QuestionOptimizationRequest request;
    request.timeBudget = core::Duration::fromMinutes(-1);
    EXPECT_FALSE(optimizeQuestionWork(request).hasValue());

    QuestionOptimizationRequest cycle;
    cycle.timeBudget = core::Duration::fromMinutes(30);
    cycle.components = {component("a", 1, 1, {QuestionId("b")}),
        component("b", 1, 1, {QuestionId("a")})};
    EXPECT_FALSE(optimizeQuestionWork(cycle).hasValue());

    QuestionOptimizationRequest unknown;
    unknown.timeBudget = core::Duration::fromMinutes(30);
    unknown.components = {component("a", 1, 1, {QuestionId("missing")})};
    EXPECT_FALSE(optimizeQuestionWork(unknown).hasValue());

    QuestionOptimizationRequest badLikelihood;
    badLikelihood.timeBudget = core::Duration::fromMinutes(30);
    badLikelihood.components = {component("a", 1, 1)};
    badLikelihood.components.front().successLikelihood = 1.5;
    EXPECT_FALSE(optimizeQuestionWork(badLikelihood).hasValue());

    QuestionOptimizationRequest duplicate;
    duplicate.timeBudget = core::Duration::fromMinutes(30);
    duplicate.components = {component("a", 1, 1), component("a", 2, 2)};
    EXPECT_FALSE(optimizeQuestionWork(duplicate).hasValue());
}

TEST(QuestionOptimizerZeroBudgetReportsEverythingUndone)
{
    QuestionOptimizationRequest request = calculusRequest();
    request.timeBudget = core::Duration::zero();
    request.components.front().requiredForSubmission = true;
    const auto result = optimizeQuestionWork(request);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    EXPECT_FALSE(result.value().anyFeasible);
    EXPECT_FALSE(result.value().alternatives.empty());
    EXPECT_TRUE(contains(result.value().alternatives.front().requiredLeftUndone, "q1"));
}
