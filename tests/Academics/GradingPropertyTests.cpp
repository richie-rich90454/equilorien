// Property-based and adversarial checks for grade evaluation.
//
// The properties are about invariants that must hold for every policy shape:
// weight normalisation, agreement between independent strategies, monotonicity,
// drop rules, replacement chains and exact rounding boundaries. Inputs are
// generated from a fixed seed so any failure is reproducible.

#include "Academics/Grading.h"

#include "TestHarness.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

constexpr double Tolerance = 1e-9;

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_;
    }

    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<std::uint64_t>(high - low + 1)); }

    double uniform() { return static_cast<double>(next() % 1'000'000) / 1'000'000.0; }

private:
    std::uint64_t state_;
};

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

double current(const CourseGradebook& gradebook)
{
    const auto evaluation = evaluateGradebook(gradebook);
    EXPECT_TRUE(evaluation.hasValue());
    return evaluation.hasValue() ? evaluation.value().current.percentOr(-1.0) : -1.0;
}

// Independent reference for the total-points kind: sum(score) / sum(maxScore).
double totalPointsReference(const std::vector<GradeEntry>& entries)
{
    double earned = 0.0;
    double possible = 0.0;
    for (const GradeEntry& entry : entries) {
        if (entry.status != ScoreStatus::Graded) {
            continue;
        }
        earned += entry.score;
        possible += entry.maxScore;
    }
    return possible > 0.0 ? earned / possible * 100.0 : -1.0;
}

} // namespace

TEST(total_points_matches_independent_ratio)
{
    Rng rng{0x6EAD};
    for (int instance = 0; instance < 200; ++instance) {
        GradingPolicy policy;
        policy.kind = GradingKind::TotalPoints;
        std::vector<GradeEntry> entries;
        for (int i = 0; i < rng.range(1, 6); ++i) {
            const double maxScore = static_cast<double>(rng.range(1, 200));
            const double score = static_cast<double>(rng.range(0, static_cast<int>(maxScore)));
            entries.push_back(graded("e" + std::to_string(i), score, maxScore));
        }
        EXPECT_NEAR(current(book(policy, entries)), totalPointsReference(entries), Tolerance);
    }
}

TEST(weighted_categories_are_invariant_under_weight_scaling)
{
    Rng rng{0x5CA1E};
    for (int instance = 0; instance < 100; ++instance) {
        const double first = static_cast<double>(rng.range(1, 50));
        const double second = static_cast<double>(rng.range(1, 50));
        const double factor = static_cast<double>(rng.range(1, 1000)) / 7.0;

        std::vector<GradeEntry> entries;
        for (int i = 0; i < rng.range(1, 3); ++i) {
            entries.push_back(graded("a" + std::to_string(i), static_cast<double>(rng.range(0, 100)), 100.0, {"A"}));
        }
        for (int i = 0; i < rng.range(1, 3); ++i) {
            entries.push_back(graded("b" + std::to_string(i), static_cast<double>(rng.range(0, 100)), 100.0, {"B"}));
        }

        auto makeBook = [&](double a, double b) {
            GradingPolicy policy;
            policy.kind = GradingKind::WeightedCategories;
            policy.entryAggregation = EntryAggregation::EqualWeight;
            policy.categories = {category("A", a), category("B", b)};
            return book(policy, entries);
        };

        EXPECT_NEAR(current(makeBook(first, second)), current(makeBook(first * factor, second * factor)), 1e-7);
    }
}

TEST(single_root_category_agrees_with_equal_weight)
{
    GradingPolicy flat;
    flat.kind = GradingKind::EqualWeight;
    GradingPolicy nested;
    nested.kind = GradingKind::WeightedCategories;
    nested.entryAggregation = EntryAggregation::EqualWeight;
    nested.categories = {category("Everything", 1.0)};

    std::vector<GradeEntry> flatEntries = {graded("a", 90, 100), graded("b", 60, 100), graded("c", 75, 100)};
    std::vector<GradeEntry> nestedEntries = {graded("a", 90, 100, {"Everything"}),
                                             graded("b", 60, 100, {"Everything"}),
                                             graded("c", 75, 100, {"Everything"})};
    EXPECT_NEAR(current(book(flat, flatEntries)), current(book(nested, nestedEntries)), Tolerance);
    EXPECT_NEAR(current(book(flat, flatEntries)), 75.0, Tolerance);
}

TEST(major_minor_with_equal_group_weights_agrees_with_equal_weight)
{
    GradingPolicy majorMinor;
    majorMinor.kind = GradingKind::MajorMinor;
    majorMinor.majorWeight = 1.0;
    majorMinor.minorWeight = 1.0;

    GradeEntry first = graded("a", 90, 100);
    first.classification = AssessmentClassification::Major;
    GradeEntry second = graded("b", 70, 100);
    second.classification = AssessmentClassification::Minor;

    GradingPolicy equal;
    equal.kind = GradingKind::EqualWeight;
    EXPECT_NEAR(current(book(majorMinor, {first, second})),
                current(book(equal, {graded("a", 90, 100), graded("b", 70, 100)})), Tolerance);
}

TEST(empty_and_zero_weight_categories_do_not_change_the_grade)
{
    GradingPolicy withEmpty;
    withEmpty.kind = GradingKind::WeightedCategories;
    withEmpty.categories = {category("Empty", 5.0), category("Real", 1.0)};
    GradingPolicy without;
    without.kind = GradingKind::WeightedCategories;
    without.categories = {category("Real", 1.0)};
    const std::vector<GradeEntry> entries = {graded("a", 80, 100, {"Real"}), graded("b", 60, 100, {"Real"})};
    EXPECT_NEAR(current(book(withEmpty, entries)), current(book(without, entries)), Tolerance);

    GradingPolicy zeroWeight;
    zeroWeight.kind = GradingKind::WeightedCategories;
    zeroWeight.categories = {category("Zero", 0.0), category("Real", 1.0)};
    std::vector<GradeEntry> withZero = entries;
    withZero.push_back(graded("z", 0, 100, {"Zero"}));
    EXPECT_NEAR(current(book(zeroWeight, withZero)), current(book(without, entries)), Tolerance);
}

TEST(drop_lowest_never_drops_the_last_entry)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;
    policy.dropLowestGlobal = 100;
    const std::vector<GradeEntry> entries = {graded("low", 10, 100), graded("mid", 50, 100), graded("high", 90, 100)};
    EXPECT_NEAR(current(book(policy, entries)), 90.0, Tolerance);
}

TEST(replacement_then_cap_is_a_chain)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;
    GradeEntry entry = graded("retake", 20, 100);
    entry.replacedPercent = 80.0;
    EXPECT_NEAR(current(book(policy, {entry})), 80.0, Tolerance);

    entry.capPercent = 60.0;
    EXPECT_NEAR(current(book(policy, {entry})), 60.0, Tolerance);

    entry.capPercent = 95.0; // a cap above the replacement does not raise it
    EXPECT_NEAR(current(book(policy, {entry})), 80.0, Tolerance);
}

TEST(non_finite_and_negative_inputs_are_rejected)
{
    GradingPolicy policy;
    policy.kind = GradingKind::EqualWeight;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    EXPECT_FALSE(evaluateGradebook(book(policy, {graded("a", nan, 100)})).hasValue());
    EXPECT_FALSE(evaluateGradebook(book(policy, {graded("a", 80, inf)})).hasValue());
    EXPECT_FALSE(evaluateGradebook(book(policy, {graded("a", 80, 0)})).hasValue());
    EXPECT_FALSE(evaluateGradebook(book(policy, {graded("a", 80, -10)})).hasValue());

    GradingPolicy negativeCategory;
    negativeCategory.kind = GradingKind::WeightedCategories;
    negativeCategory.categories = {category("Bad", -1.0)};
    EXPECT_FALSE(evaluateGradebook(book(negativeCategory, {graded("a", 80, 100, {"Bad"})})).hasValue());
}

TEST(enormous_weights_do_not_destroy_the_grade)
{
    GradingPolicy policy;
    policy.kind = GradingKind::WeightedCategories;
    policy.entryAggregation = EntryAggregation::EqualWeight;
    policy.categories = {category("A", 1e308), category("B", 1e308)};
    const std::vector<GradeEntry> entries = {graded("a", 90, 100, {"A"}), graded("b", 70, 100, {"B"})};
    EXPECT_NEAR(current(book(policy, entries)), 80.0, 1e-6);
}

TEST(rounding_boundaries_are_exact_decimals)
{
    EXPECT_NEAR(applyRounding(1.005, RoundingPolicy{RoundingMode::HalfUp, 0.01}), 1.01, Tolerance);
    EXPECT_NEAR(applyRounding(2.675, RoundingPolicy{RoundingMode::HalfUp, 0.01}), 2.68, Tolerance);
    EXPECT_NEAR(applyRounding(-1.005, RoundingPolicy{RoundingMode::HalfUp, 0.01}), -1.01, Tolerance);

    EXPECT_NEAR(applyRounding(1.005, RoundingPolicy{RoundingMode::HalfEven, 0.01}), 1.00, Tolerance);
    EXPECT_NEAR(applyRounding(1.015, RoundingPolicy{RoundingMode::HalfEven, 0.01}), 1.02, Tolerance);
    EXPECT_NEAR(applyRounding(2.25, RoundingPolicy{RoundingMode::HalfEven, 0.5}), 2.0, Tolerance);
    EXPECT_NEAR(applyRounding(2.25, RoundingPolicy{RoundingMode::HalfUp, 0.5}), 2.5, Tolerance);

    // Directional modes are exact around the grid point.
    EXPECT_NEAR(applyRounding(1.009, RoundingPolicy{RoundingMode::Floor, 0.01}), 1.00, Tolerance);
    EXPECT_NEAR(applyRounding(1.001, RoundingPolicy{RoundingMode::Ceiling, 0.01}), 1.01, Tolerance);
    EXPECT_NEAR(applyRounding(-1.009, RoundingPolicy{RoundingMode::TowardZero, 0.01}), -1.00, Tolerance);
    EXPECT_NEAR(applyRounding(1.019, RoundingPolicy{RoundingMode::None, 0.01}), 1.019, Tolerance);
}

TEST(current_grade_is_monotone_in_each_score)
{
    Rng rng{0x0DE};
    for (int instance = 0; instance < 100; ++instance) {
        GradingPolicy policy;
        policy.kind = GradingKind::WeightedCategories;
        policy.entryAggregation = EntryAggregation::EqualWeight;
        policy.categories = {category("A", 3.0), category("B", 2.0)};
        std::vector<GradeEntry> entries;
        for (int i = 0; i < 4; ++i) {
            const int maxScore = rng.range(10, 100);
            const int score = rng.range(0, maxScore);
            entries.push_back(graded("e" + std::to_string(i), score, maxScore, {i % 2 == 0 ? "A" : "B"}));
        }
        const double before = current(book(policy, entries));
        const std::size_t index = static_cast<std::size_t>(rng.range(0, 3));
        entries[index].score = std::min(entries[index].maxScore, entries[index].score + rng.range(1, 10));
        const double after = current(book(policy, entries));
        EXPECT_TRUE(after >= before - Tolerance);
    }
}

TEST(potential_is_never_below_current_without_ceiling_reductions)
{
    Rng rng{0x907};
    for (int instance = 0; instance < 100; ++instance) {
        GradingPolicy policy;
        policy.kind = GradingKind::EqualWeight;
        std::vector<GradeEntry> entries;
        for (int i = 0; i < 3; ++i) {
            const int maxScore = rng.range(10, 100);
            entries.push_back(graded("e" + std::to_string(i), rng.range(0, maxScore), maxScore));
        }
        const auto evaluation = evaluateGradebook(book(policy, entries));
        EXPECT_TRUE(evaluation.hasValue());
        if (evaluation.hasValue()) {
            EXPECT_TRUE(evaluation.value().potential.percentOr(0.0) + Tolerance
                        >= evaluation.value().current.percentOr(0.0));
            EXPECT_TRUE(evaluation.value().maximumAttainable.percentOr(0.0) + Tolerance
                        >= evaluation.value().potential.percentOr(0.0));
        }
    }
}

TEST(extra_credit_never_lowers_the_grade)
{
    GradingPolicy policy;
    policy.kind = GradingKind::TotalPoints;
    const std::vector<GradeEntry> base = {graded("exam", 80, 100)};
    GradeEntry bonus = graded("bonus", 10, 10);
    bonus.extraCredit = true;
    std::vector<GradeEntry> withBonus = base;
    withBonus.push_back(bonus);
    EXPECT_TRUE(current(book(policy, withBonus)) >= current(book(policy, base)) - Tolerance);
}
