#include "Academics/Grading.h"

#include "TestHarness.h"

#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

constexpr double Tolerance = 1e-9;
constexpr double Infinity = std::numeric_limits<double>::infinity();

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

CourseGradebook book(GradingPolicy policy, std::vector<GradeEntry> entries)
{
    CourseGradebook gradebook;
    gradebook.courseId = CourseId("course");
    gradebook.policy = std::move(policy);
    gradebook.entries = std::move(entries);
    return gradebook;
}

CategoryNode category(std::string name, double weight)
{
    CategoryNode node;
    node.name = std::move(name);
    node.weight = core::Weight(weight);
    return node;
}

double percentOf(const std::optional<double>& value) { return value.value_or(-1.0); }

double nan() { return std::numeric_limits<double>::quiet_NaN(); }

} // namespace

TEST(rounding_is_exact_on_decimal_boundaries)
{
    RoundingPolicy policy;
    policy.mode = RoundingMode::HalfUp;
    policy.increment = 0.01;

    // The binary double of 89.995 is just below the decimal value; a naive
    // floor(x / 0.01 + 0.5) yields 89.99.
    EXPECT_NEAR(applyRounding(89.995, policy), 90.0, Tolerance);
    // 2.675 is the classic double-rounding failure: floor gives 2.67.
    EXPECT_NEAR(applyRounding(2.675, policy), 2.68, Tolerance);
    // Exact decimal ties round away from zero.
    EXPECT_NEAR(applyRounding(2.5, RoundingPolicy{RoundingMode::HalfUp, 1.0}), 3.0, Tolerance);
    EXPECT_NEAR(applyRounding(-2.5, RoundingPolicy{RoundingMode::HalfUp, 1.0}), -3.0, Tolerance);

    EXPECT_NEAR(applyRounding(2.5, RoundingPolicy{RoundingMode::HalfEven, 1.0}), 2.0, Tolerance);
    EXPECT_NEAR(applyRounding(3.5, RoundingPolicy{RoundingMode::HalfEven, 1.0}), 4.0, Tolerance);
    EXPECT_NEAR(applyRounding(-2.5, RoundingPolicy{RoundingMode::HalfEven, 1.0}), -2.0, Tolerance);
    EXPECT_NEAR(applyRounding(-3.5, RoundingPolicy{RoundingMode::HalfEven, 1.0}), -4.0, Tolerance);

    EXPECT_NEAR(applyRounding(-2.1, RoundingPolicy{RoundingMode::Floor, 1.0}), -3.0, Tolerance);
    EXPECT_NEAR(applyRounding(-2.1, RoundingPolicy{RoundingMode::Ceiling, 1.0}), -2.0, Tolerance);
    EXPECT_NEAR(applyRounding(-2.9, RoundingPolicy{RoundingMode::TowardZero, 1.0}), -2.0, Tolerance);

    // A non-positive or non-finite increment leaves the value untouched.
    EXPECT_NEAR(applyRounding(89.995, RoundingPolicy{RoundingMode::HalfUp, 0.0}), 89.995, Tolerance);
    EXPECT_NEAR(applyRounding(89.995, RoundingPolicy{RoundingMode::HalfUp, -1.0}), 89.995, Tolerance);
    EXPECT_TRUE(std::isnan(applyRounding(nan(), policy)));
    EXPECT_FALSE(std::isfinite(applyRounding(Infinity, policy)));
}

TEST(grading_rejects_non_finite_inputs)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;

    {
        const auto evaluation = evaluateGradebook(book(policy, {graded("a", nan(), 100)}));
        EXPECT_FALSE(evaluation.hasValue());
        EXPECT_TRUE(evaluation.error().code == core::ErrorCode::InvalidArgument);
    }
    {
        const auto evaluation = evaluateGradebook(book(policy, {graded("a", 80, Infinity)}));
        EXPECT_FALSE(evaluation.hasValue());
    }
    {
        GradeEntry entry = graded("a", 80, 100);
        entry.weight = core::Weight(nan());
        const auto evaluation = evaluateGradebook(book(policy, {entry}));
        EXPECT_FALSE(evaluation.hasValue());
    }
    {
        GradeEntry entry = graded("a", 80, 100);
        entry.expectedPercent = nan();
        const auto evaluation = evaluateGradebook(book(policy, {entry}));
        EXPECT_FALSE(evaluation.hasValue());
    }
    {
        GradingPolicy rounding = policy;
        rounding.rounding.mode = RoundingMode::HalfUp;
        rounding.rounding.increment = 0.0;
        const auto evaluation = evaluateGradebook(book(rounding, {graded("a", 80, 100)}));
        EXPECT_FALSE(evaluation.hasValue());
    }
    {
        CourseGradebook gradebook = book(policy, {graded("a", 80, 100)});
        gradebook.targetPercent = Infinity;
        const auto evaluation = evaluateGradebook(gradebook);
        EXPECT_FALSE(evaluation.hasValue());
    }
}

TEST(grading_survives_huge_but_finite_weights)
{
    // Two weights near 1e308 used to sum to infinity, collapsing every share
    // to zero and making the grade unavailable.
    GradingPolicy policy;
    policy.kind = GradingKind::IndividuallyWeighted;
    GradeEntry first = graded("a", 90, 100);
    first.weight = core::Weight(1e308);
    GradeEntry second = graded("b", 70, 100);
    second.weight = core::Weight(1e308);
    const auto evaluation = evaluateGradebook(book(policy, {first, second}));
    EXPECT_TRUE(evaluation.hasValue());
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 80.0, Tolerance);
}

TEST(grading_survives_huge_category_and_major_minor_weights)
{
    GradingPolicy categories;
    categories.kind = GradingKind::WeightedCategories;
    categories.entryAggregation = EntryAggregation::EqualWeight;
    categories.categories = {category("A", 1e308), category("B", 1e308)};
    const auto categoryEvaluation =
        evaluateGradebook(book(categories, {graded("a", 90, 100, {"A"}), graded("b", 70, 100, {"B"})}));
    EXPECT_TRUE(categoryEvaluation.hasValue());
    EXPECT_NEAR(percentOf(categoryEvaluation.value().current.value()), 80.0, Tolerance);

    GradingPolicy majorMinor;
    majorMinor.kind = GradingKind::MajorMinor;
    majorMinor.majorWeight = 1e308;
    majorMinor.minorWeight = 1e308;
    GradeEntry major = graded("major", 90, 100);
    major.classification = AssessmentClassification::Major;
    GradeEntry minor = graded("minor", 70, 100);
    minor.classification = AssessmentClassification::Minor;
    const auto majorMinorEvaluation = evaluateGradebook(book(majorMinor, {major, minor}));
    EXPECT_TRUE(majorMinorEvaluation.hasValue());
    EXPECT_NEAR(percentOf(majorMinorEvaluation.value().current.value()), 80.0, Tolerance);
}

TEST(grading_handles_extreme_scores_without_overflowing)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    const auto evaluation = evaluateGradebook(book(policy, {graded("a", 1e308, 1e308)}));
    EXPECT_TRUE(evaluation.hasValue());
    EXPECT_NEAR(percentOf(evaluation.value().current.value()), 100.0, Tolerance);

    // A negative score is representable and yields a negative percentage.
    const auto negative = evaluateGradebook(book(policy, {graded("a", -50, 100)}));
    EXPECT_TRUE(negative.hasValue());
    EXPECT_NEAR(percentOf(negative.value().current.value()), -50.0, Tolerance);
}

TEST(extra_credit_can_exceed_one_hundred)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;
    GradeEntry bonus = graded("bonus", 100, 100);
    bonus.extraCredit = true;
    const auto evaluation = evaluateGradebook(book(policy, {graded("a", 100, 100), bonus}));
    EXPECT_TRUE(evaluation.hasValue());
    EXPECT_TRUE(percentOf(evaluation.value().current.value()) > 100.0);
    EXPECT_TRUE(std::isfinite(percentOf(evaluation.value().current.value())));
}

TEST(empty_gradebook_is_unavailable_not_zero)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    const auto evaluation = evaluateGradebook(book(policy, {}));
    EXPECT_TRUE(evaluation.hasValue());
    EXPECT_FALSE(evaluation.value().current.value().has_value());
}

TEST(standards_average_is_exact)
{
    StandardsBasedPolicy policy;
    StandardDefinition standard;
    standard.name = "S";
    standard.weight = core::Weight(1.0);
    policy.standards = {standard};

    std::vector<GradeEntry> entries;
    for (const double percent : {33.33, 33.33, 33.34}) {
        GradeEntry entry = graded("e" + std::to_string(entries.size()), percent, 100);
        entry.standard = "S";
        entries.push_back(entry);
    }
    const auto result = evaluateStandards(policy, entries);
    EXPECT_TRUE(result.hasValue());
    EXPECT_NEAR(result.value().overallPercent, 100.0 / 3.0, Tolerance);
}

TEST(standards_rejects_non_finite_weight)
{
    StandardsBasedPolicy policy;
    StandardDefinition standard;
    standard.name = "S";
    standard.weight = core::Weight(nan());
    policy.standards = {standard};

    GradeEntry entry = graded("e", 80, 100);
    entry.standard = "S";
    const auto result = evaluateStandards(policy, {entry});
    EXPECT_FALSE(result.hasValue());
}

TEST(sensitivity_rejects_invalid_perturbation)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    const CourseGradebook gradebook = book(policy, {graded("a", 80, 100)});

    EXPECT_FALSE(evaluateSensitivity(gradebook, 5, 1.0).hasValue());
    EXPECT_FALSE(evaluateSensitivity(gradebook, 0, 0.0).hasValue());
    EXPECT_FALSE(evaluateSensitivity(gradebook, 0, nan()).hasValue());
    EXPECT_TRUE(evaluateSensitivity(gradebook, 0, 1.0).hasValue());
}
