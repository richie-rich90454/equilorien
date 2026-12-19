#include "Academics/Grading.h"

#include "TestHarness.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

constexpr double Tolerance = 1e-9;

GradeEntry graded(std::string id, double score, double maxScore, std::vector<std::string> path = {})
{
    GradeEntry entry;
    entry.assessmentId = AssessmentId(std::move(id));
    entry.title = entry.assessmentId.value();
    entry.score = score;
    entry.maxScore = maxScore;
    entry.status = ScoreStatus::Graded;
    entry.categoryPath = std::move(path);
    return entry;
}

GradeEntry pending(std::string id, double maxScore, std::vector<std::string> path = {})
{
    GradeEntry entry;
    entry.assessmentId = AssessmentId(std::move(id));
    entry.title = entry.assessmentId.value();
    entry.maxScore = maxScore;
    entry.status = ScoreStatus::Ungraded;
    entry.categoryPath = std::move(path);
    return entry;
}

CategoryNode category(std::string name, double weight, std::vector<CategoryNode> children = {})
{
    CategoryNode node;
    node.name = std::move(name);
    node.weight = core::Weight(weight);
    node.children = std::move(children);
    return node;
}

CourseGradebook book(GradingPolicy policy, std::vector<GradeEntry> entries)
{
    CourseGradebook gradebook;
    gradebook.courseId = CourseId("course");
    gradebook.policy = std::move(policy);
    gradebook.entries = std::move(entries);
    return gradebook;
}

double percentOf(const std::optional<double>& value)
{
    return value.value_or(-1.0);
}

} // namespace

TEST(totalPointsGrading)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    const CourseGradebook gradebook = book(policy, {graded("exam", 80, 100), graded("homework", 40, 50)});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.hasValue());
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
    EXPECT_EQ(evaluation.value().gradedCount, std::size_t{2});
}

TEST(totalPointsExtraCredit)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    GradeEntry extra = graded("bonus", 10, 10);
    extra.extraCredit = true;
    const CourseGradebook gradebook = book(policy, {graded("exam", 80, 100), extra});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.hasValue());
    // 90 earned out of 100 possible.
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 90.0, Tolerance);
}

TEST(equalWeightGrading)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;
    const CourseGradebook gradebook = book(policy, {graded("a", 90, 100), graded("b", 70, 100)});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
}

TEST(individuallyWeightedGrading)
{
    GradingPolicy policy;
    policy.kind = GradingKind::IndividuallyWeighted;
    GradeEntry first = graded("a", 90, 100);
    first.weight = core::Weight(1.0);
    GradeEntry second = graded("b", 70, 100);
    second.weight = core::Weight(3.0);
    const CourseGradebook gradebook = book(policy, {first, second});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 75.0, Tolerance);
}

TEST(weightedCategoriesWithNesting)
{
    GradingPolicy policy;
    policy.kind = GradingKind::WeightedCategories;
    policy.entryAggregation = EntryAggregation::EqualWeight;
    policy.categories = {category("Exams", 60,
                                 {category("Midterm", 1), category("Final", 1)}),
                         category("Homework", 40)};
    const CourseGradebook gradebook = book(
        policy, {graded("midterm", 80, 100, {"Exams", "Midterm"}),
                 graded("final", 90, 100, {"Exams", "Final"}),
                 graded("hw", 100, 100, {"Homework"})});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.hasValue());
    // Exams = 85, Homework = 100 -> 0.6 * 85 + 0.4 * 100 = 91.
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 91.0, Tolerance);
}

TEST(majorMinorWeighting)
{
    GradingPolicy policy;
    policy.kind = GradingKind::MajorMinor;
    policy.majorWeight = 0.7;
    policy.minorWeight = 0.3;
    GradeEntry majorOne = graded("major-1", 80, 100);
    majorOne.classification = AssessmentClassification::Major;
    GradeEntry majorTwo = graded("major-2", 90, 100);
    majorTwo.classification = AssessmentClassification::Major;
    GradeEntry minor = graded("minor", 100, 100);
    minor.classification = AssessmentClassification::Minor;
    const CourseGradebook gradebook = book(policy, {majorOne, majorTwo, minor});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 89.5, Tolerance);
}

TEST(standardsBasedRepresentation)
{
    GradingPolicy policy;
    policy.kind = GradingKind::StandardsBased;
    policy.standards.standards = {StandardDefinition{"Algebra", core::Weight(2.0)},
                                  StandardDefinition{"Writing", core::Weight(1.0)}};
    policy.standards.proficiencyLevels = {ProficiencyLevel{"Proficient", 75.0},
                                          ProficiencyLevel{"Advanced", 90.0}};
    GradeEntry algebraOne = graded("algebra-1", 90, 100);
    algebraOne.standard = "Algebra";
    GradeEntry algebraTwo = graded("algebra-2", 80, 100);
    algebraTwo.standard = "Algebra";
    GradeEntry writing = graded("writing", 70, 100);
    writing.standard = "Writing";
    const CourseGradebook gradebook = book(policy, {algebraOne, algebraTwo, writing});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.hasValue());
    EXPECT_TRUE(evaluation.value().standards.has_value());
    EXPECT_NEAR(evaluation.value().standards->overallPercent, 80.0, Tolerance);
    EXPECT_TRUE(evaluation.value().standards->proficiencyLevel == std::optional<std::string>("Proficient"));
    // Algebra averages 85, Writing 70, weights 2:1 -> 80.
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
}

TEST(customFormulaGrading)
{
    GradingPolicy policy;
    policy.kind = GradingKind::CustomFormula;
    policy.categories = {category("Exams", 1), category("Homework", 1)};
    policy.formulaComponents = {FormulaComponent{"E", {"Exams"}}, FormulaComponent{"H", {"Homework"}}};
    policy.formula = "E * 0.6 + H * 0.4";
    const CourseGradebook gradebook =
        book(policy, {graded("exam-1", 80, 100, {"Exams"}), graded("exam-2", 90, 100, {"Exams"}),
                      graded("hw", 100, 100, {"Homework"})});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.hasValue());
    // E = 85, H = 100 -> 91.
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 91.0, Tolerance);
}

TEST(customFormulaRejectsUnsafeInput)
{
    GradingPolicy policy;
    policy.kind = GradingKind::CustomFormula;
    policy.categories = {category("Exams", 1)};
    policy.formulaComponents = {FormulaComponent{"E", {"Exams"}}};
    policy.formula = "E + system(\"rm\")";
    const CourseGradebook gradebook = book(policy, {graded("exam", 80, 100, {"Exams"})});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_FALSE(evaluation.hasValue());
}

TEST(droppedLowestGlobal)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;
    policy.dropLowestGlobal = 1;
    const CourseGradebook gradebook = book(policy, {graded("a", 70, 100), graded("b", 80, 100), graded("c", 90, 100)});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 85.0, Tolerance);
}

TEST(droppedLowestPerCategory)
{
    GradingPolicy policy;
    policy.kind = GradingKind::WeightedCategories;
    CategoryNode homework = category("Homework", 1);
    homework.dropLowest = 1;
    CategoryNode quiz = category("Quiz", 1);
    quiz.dropLowest = 1;
    policy.categories = {homework, quiz};
    const CourseGradebook gradebook =
        book(policy, {graded("hw-1", 70, 100, {"Homework"}), graded("hw-2", 80, 100, {"Homework"}),
                      graded("hw-3", 90, 100, {"Homework"}), graded("quiz", 60, 100, {"Quiz"})});
    const auto evaluation = evaluateGradebook(gradebook);
    // Homework drops 70 -> 85; Quiz drops its only entry -> 60. Equal category weights -> 72.5.
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 72.5, Tolerance);
}

TEST(extraCreditInWeightedCategory)
{
    GradingPolicy policy;
    policy.kind = GradingKind::WeightedCategories;
    policy.categories = {category("Homework", 30), category("Other", 70)};
    GradeEntry extra = graded("bonus", 20, 20, {"Homework"});
    extra.extraCredit = true;
    const CourseGradebook gradebook =
        book(policy, {graded("hw-1", 100, 100, {"Homework"}), extra, graded("other", 50, 100, {"Other"})});
    const auto evaluation = evaluateGradebook(gradebook);
    // Homework base = 100; the extra counts like one more homework, so
    // 0.3 * 100 (base) + 0.3 * (1/1) * 100 (bonus) + 0.7 * 50 = 95.
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 95.0, Tolerance);
}

TEST(exemptionIsNotZero)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    GradeEntry exempt = graded("exempt", 0, 100);
    exempt.status = ScoreStatus::Exempt;
    const CourseGradebook gradebook = book(policy, {graded("exam", 80, 100), exempt});
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
    EXPECT_EQ(evaluation.value().exemptCount, std::size_t{1});
}

TEST(missingVersusZeroVersusUngraded)
{
    GradeEntry missing = graded("missing", 0, 100);
    missing.status = ScoreStatus::Missing;

    GradingPolicy exclude;
    exclude.kind = GradingKind::TotalPoints;
    exclude.missingPolicy = MissingPolicy::Exclude;
    auto evaluation = evaluateGradebook(book(exclude, {graded("exam", 80, 100), missing}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
    EXPECT_EQ(evaluation.value().missingCount, std::size_t{1});

    GradingPolicy zero;
    zero.kind = GradingKind::TotalPoints;
    zero.missingPolicy = MissingPolicy::CountAsZero;
    evaluation = evaluateGradebook(book(zero, {graded("exam", 80, 100), missing}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 40.0, Tolerance);

    GradingPolicy ungradedPolicy;
    ungradedPolicy.kind = GradingKind::TotalPoints;
    evaluation = evaluateGradebook(book(ungradedPolicy, {graded("exam", 80, 100), pending("later", 100)}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
    EXPECT_EQ(evaluation.value().ungradedCount, std::size_t{1});
}

TEST(notYetDueIsDistinctFromUngraded)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    GradeEntry future = pending("future", 100);
    future.dueAt = core::Instant(std::chrono::seconds(7200));
    const auto evaluation =
        evaluateGradebook(book(policy, {graded("exam", 80, 100), future}), core::Instant(std::chrono::seconds(3600)));
    EXPECT_EQ(evaluation.value().notYetDueCount, std::size_t{1});
    EXPECT_EQ(evaluation.value().ungradedCount, std::size_t{0});
}

TEST(projectedStatusAndUngradedPolicies)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;

    GradeEntry projected = pending("projected", 100);
    projected.status = ScoreStatus::Projected;
    projected.score = 60;
    auto evaluation = evaluateGradebook(book(policy, {graded("a", 90, 100), projected}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 90.0, Tolerance);
    EXPECT_NEAR(percentOf(evaluation.value().projected.value()), 75.0, Tolerance);

    // No expected-score model: expected stays unavailable instead of
    // re-using the projected value.
    evaluation = evaluateGradebook(book(policy, {graded("a", 90, 100), pending("later", 100)}));
    EXPECT_FALSE(evaluation.value().expected.available());

    GradingPolicy fromAverage = policy;
    fromAverage.ungradedPolicy = UngradedPolicy::ProjectFromAverage;
    evaluation = evaluateGradebook(book(fromAverage, {graded("a", 90, 100), pending("later", 100)}));
    EXPECT_NEAR(percentOf(evaluation.value().projected.value()), 90.0, Tolerance);

    GradingPolicy fromExpected = policy;
    fromExpected.ungradedPolicy = UngradedPolicy::ProjectFromExpected;
    GradeEntry withExpected = pending("later", 100);
    withExpected.expectedPercent = 60;
    evaluation = evaluateGradebook(book(fromExpected, {graded("a", 90, 100), withExpected}));
    EXPECT_TRUE(evaluation.value().expected.available());
    EXPECT_NEAR(percentOf(evaluation.value().expected.value()), 75.0, Tolerance);
}

TEST(requiredScoreUnattainable)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    CourseGradebook gradebook = book(policy, {graded("a", 50, 100), pending("b", 100)});
    gradebook.targetPercent = 95;
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.value().requiredScore.has_value());
    EXPECT_FALSE(evaluation.value().requiredScore->attainable);
    EXPECT_FALSE(evaluation.value().requiredScore->neededPercent.has_value());
}

TEST(unpopulatedCategoryFollowsPolicy)
{
    GradingPolicy ignore;
    ignore.kind = GradingKind::WeightedCategories;
    ignore.unpopulatedPolicy = UnpopulatedCategoryPolicy::Ignore;
    ignore.categories = {category("Graded", 50), category("Empty", 50)};
    auto evaluation = evaluateGradebook(book(ignore, {graded("a", 80, 100, {"Graded"})}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);

    GradingPolicy zero = ignore;
    zero.unpopulatedPolicy = UnpopulatedCategoryPolicy::CountAsZero;
    evaluation = evaluateGradebook(book(zero, {graded("a", 80, 100, {"Graded"})}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 40.0, Tolerance);
}

TEST(scoreReplacementAndRetakeCap)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;

    GradeEntry replaced = graded("replaced", 70, 100);
    replaced.replacedPercent = 85;
    auto evaluation = evaluateGradebook(book(policy, {replaced}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 85.0, Tolerance);

    GradeEntry capped = graded("capped", 95, 100);
    capped.capPercent = 80;
    evaluation = evaluateGradebook(book(policy, {capped}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
}

TEST(roundingPolicy)
{
    EXPECT_NEAR(applyRounding(86.25, RoundingPolicy{RoundingMode::HalfUp, 0.5}), 86.5, Tolerance);
    EXPECT_NEAR(applyRounding(86.25, RoundingPolicy{RoundingMode::HalfEven, 0.5}), 86.0, Tolerance);
    EXPECT_NEAR(applyRounding(86.25, RoundingPolicy{RoundingMode::Floor, 0.5}), 86.0, Tolerance);
    EXPECT_NEAR(applyRounding(86.25, RoundingPolicy{RoundingMode::Ceiling, 0.5}), 86.5, Tolerance);
    EXPECT_NEAR(applyRounding(86.25, RoundingPolicy{RoundingMode::TowardZero, 0.5}), 86.0, Tolerance);
    EXPECT_NEAR(applyRounding(86.25, RoundingPolicy{RoundingMode::None, 0.5}), 86.25, Tolerance);

    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    policy.rounding = RoundingPolicy{RoundingMode::HalfEven, 0.5};
    const auto evaluation = evaluateGradebook(book(policy, {graded("exam", 69, 80)}));
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 86.0, Tolerance);
}

TEST(sensitivityLinearPolicy)
{
    GradingPolicy policy;
    policy.kind = GradingKind::WeightedCategories;
    policy.categories = {category("Exams", 60), category("Homework", 40)};
    const CourseGradebook gradebook =
        book(policy, {graded("exam", 80, 100, {"Exams"}), graded("hw", 90, 100, {"Homework"})});
    const auto sensitivity = evaluateSensitivity(gradebook, 0);
    EXPECT_TRUE(sensitivity.hasValue());
    EXPECT_FALSE(sensitivity.value().nonlinear);
    EXPECT_TRUE(sensitivity.value().effectiveWeight.has_value());
    EXPECT_NEAR(*sensitivity.value().effectiveWeight, 0.6, Tolerance);
}

TEST(sensitivityNonlinearDrops)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;
    policy.dropLowestGlobal = 1;
    const CourseGradebook gradebook = book(policy, {graded("a", 70, 100), graded("b", 80, 100), graded("c", 90, 100)});

    // The lowest score is dropped, so a small improvement of it changes nothing.
    auto sensitivity = evaluateSensitivity(gradebook, 0, 1.0);
    EXPECT_TRUE(sensitivity.value().nonlinear);
    EXPECT_FALSE(sensitivity.value().effectiveWeight.has_value());
    EXPECT_NEAR(sensitivity.value().deltaPercent, 0.0, Tolerance);

    // Improving the middle score moves the average of the surviving entries.
    sensitivity = evaluateSensitivity(gradebook, 1, 1.0);
    EXPECT_NEAR(sensitivity.value().deltaPercent, 0.5, Tolerance);
}

TEST(sensitivityStandardsAndFormula)
{
    GradingPolicy standards;
    standards.kind = GradingKind::StandardsBased;
    standards.standards.standards = {StandardDefinition{"S", core::Weight(1.0)}};
    GradeEntry entry = graded("a", 80, 100);
    entry.standard = "S";
    auto sensitivity = evaluateSensitivity(book(standards, {entry}), 0, 1.0);
    EXPECT_TRUE(sensitivity.value().nonlinear);
    EXPECT_FALSE(sensitivity.value().effectiveWeight.has_value());
    EXPECT_NEAR(sensitivity.value().deltaPercent, 1.0, Tolerance);

    GradingPolicy formula;
    formula.kind = GradingKind::CustomFormula;
    formula.categories = {category("Exams", 1)};
    formula.formulaComponents = {FormulaComponent{"E", {"Exams"}}};
    formula.formula = "E";
    sensitivity = evaluateSensitivity(book(formula, {graded("e", 80, 100, {"Exams"})}), 0, 1.0);
    EXPECT_TRUE(sensitivity.value().nonlinear);
    EXPECT_NEAR(sensitivity.value().deltaPercent, 1.0, Tolerance);
}

TEST(sensitivityCapAndReplacement)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    GradeEntry capped = graded("capped", 95, 100);
    capped.capPercent = 80;
    auto sensitivity = evaluateSensitivity(book(policy, {capped}), 0, 1.0);
    EXPECT_TRUE(sensitivity.value().nonlinear);
    EXPECT_NEAR(sensitivity.value().deltaPercent, 0.0, Tolerance);

    GradeEntry replaced = graded("replaced", 70, 100);
    replaced.replacedPercent = 85;
    sensitivity = evaluateSensitivity(book(policy, {replaced}), 0, 1.0);
    EXPECT_TRUE(sensitivity.value().nonlinear);
    EXPECT_NEAR(sensitivity.value().deltaPercent, 0.0, Tolerance);
}

// The 150-minute final exam from the specification, at the grading level.
TEST(fullySpecifiedFixture150MinuteFinal)
{
    GradingPolicy policy;
    policy.kind = GradingKind::WeightedCategories;
    policy.categories = {category("Homework", 30), category("Quizzes", 10), category("Midterm", 25),
                         category("Final", 35)};

    std::vector<GradeEntry> entries;
    const double homeworkScores[] = {18, 20, 16, 14, 19};
    for (int i = 0; i < 5; ++i) {
        entries.push_back(graded("hw-" + std::to_string(i), homeworkScores[i], 20, {"Homework"}));
    }
    const double quizScores[] = {8, 9, 7};
    for (int i = 0; i < 3; ++i) {
        entries.push_back(graded("quiz-" + std::to_string(i), quizScores[i], 10, {"Quizzes"}));
    }
    entries.push_back(graded("midterm", 82, 100, {"Midterm"}));

    // The 150-minute final: duration is an assessment property, not a grading
    // input, so it lives on Assessment (covered by EntitiesTests) while the
    // grading fixture declares its score inputs.
    GradeEntry final = pending("final", 200, {"Final"});
    final.expectedPercent = 80;
    final.ceilingPercent = 90;
    entries.push_back(final);

    CourseGradebook gradebook = book(policy, entries);
    gradebook.targetPercent = 85;

    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.hasValue());
    const GradeEvaluation& value = evaluation.value();

    // Homework 87, Quizzes 80, Midterm 82, Final not yet graded. The empty
    // Final category is ignored, so the current grade normalises over 65%.
    const double gradedPart = 0.30 * 87.0 + 0.10 * 80.0 + 0.25 * 82.0;
    EXPECT_NEAR(percentOf(value.current.value()), gradedPart / 0.65, 1e-9);
    EXPECT_NEAR(percentOf(value.current.value()), 84.0, 1e-9);

    EXPECT_NEAR(percentOf(value.projected.value()), gradedPart + 0.35 * 80.0, 1e-9);
    EXPECT_NEAR(percentOf(value.expected.value()), gradedPart + 0.35 * 80.0, 1e-9);
    EXPECT_NEAR(percentOf(value.potential.value()), gradedPart + 0.35 * 90.0, 1e-9);
    EXPECT_NEAR(percentOf(value.maximumAttainable.value()), gradedPart + 0.35 * 100.0, 1e-9);

    EXPECT_TRUE(value.target.has_value());
    EXPECT_TRUE(value.requiredScore.has_value());
    EXPECT_TRUE(value.requiredScore->attainable);
    EXPECT_NEAR(*value.requiredScore->neededPercent, (85.0 - gradedPart) / 0.35, 1e-6);

    // The midterm carries 25 of 65 currently counted points.
    const auto sensitivity = evaluateSensitivity(gradebook, entries.size() - 2, 1.0);
    EXPECT_TRUE(sensitivity.hasValue());
    EXPECT_FALSE(sensitivity.value().nonlinear);
    EXPECT_NEAR(*sensitivity.value().effectiveWeight, 0.25 / 0.65, 1e-9);
}
