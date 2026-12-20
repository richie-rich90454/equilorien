#include "Academics/GradingPolicyForms.h"

#include "TestHarness.h"

#include <map>
#include <string>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

AcademicTermId term(const std::string& id)
{
    return AcademicTermId(id);
}

} // namespace

TEST(GradingFormsCombineTermGrades)
{
    WeightedAcademicTerms terms;
    terms.terms = {{term("fall"), core::Weight(1.0)}, {term("spring"), core::Weight(2.0)}};
    EXPECT_TRUE(terms.validate().ok());

    const std::map<AcademicTermId, double> grades = {{term("fall"), 80.0}, {term("spring"), 90.0}};
    const auto combined = combineTermGrades(terms, grades);
    EXPECT_TRUE(combined.hasValue());
    if (combined.hasValue()) {
        EXPECT_NEAR(combined.value(), (80.0 + 2.0 * 90.0) / 3.0, 1e-9);
    }

    terms.creditWeighted = true;
    const std::map<AcademicTermId, double> credits = {{term("fall"), 2.0}, {term("spring"), 1.0}};
    const auto creditCombined = combineTermGrades(terms, grades, credits);
    EXPECT_TRUE(creditCombined.hasValue());
    if (creditCombined.hasValue()) {
        // Declared weight multiplied by credit hours: (1*2*80 + 2*1*90) / 4.
        EXPECT_NEAR(creditCombined.value(), (2.0 * 80.0 + 2.0 * 90.0) / 4.0, 1e-9);
    }
}

TEST(GradingFormsValidateTerms)
{
    WeightedAcademicTerms duplicate;
    duplicate.terms = {{term("fall"), core::Weight(1.0)}, {term("fall"), core::Weight(1.0)}};
    EXPECT_FALSE(duplicate.validate().ok());

    WeightedAcademicTerms negative;
    negative.terms = {{term("fall"), core::Weight(-1.0)}};
    EXPECT_FALSE(negative.validate().ok());

    WeightedAcademicTerms empty;
    EXPECT_TRUE(empty.validate().ok());
    EXPECT_FALSE(combineTermGrades(empty, {}).hasValue());
}

TEST(GradingFormsMissingTermGradeIsAnError)
{
    WeightedAcademicTerms terms;
    terms.terms = {{term("fall"), core::Weight(1.0)}};
    EXPECT_FALSE(combineTermGrades(terms, {}).hasValue());
}

TEST(GradingFormsAverageScores)
{
    const std::vector<double> scores = {70.0, 80.0, 90.0};

    ScoreAveragingPolicy policy;
    policy.mode = ScoreAveragingPolicy::Mode::ArithmeticMean;
    EXPECT_NEAR(averageScores(scores, policy).value(), 80.0, 1e-12);

    policy.mode = ScoreAveragingPolicy::Mode::BestOf;
    policy.bestOfCount = 2;
    EXPECT_NEAR(averageScores(scores, policy).value(), 85.0, 1e-12);

    policy.mode = ScoreAveragingPolicy::Mode::HighestAttempt;
    EXPECT_NEAR(averageScores(scores, policy).value(), 90.0, 1e-12);

    policy.mode = ScoreAveragingPolicy::Mode::LatestAttempt;
    EXPECT_NEAR(averageScores(scores, policy).value(), 90.0, 1e-12);

    policy.mode = ScoreAveragingPolicy::Mode::WeightedMean;
    policy.attemptWeights = {1.0, 3.0};
    EXPECT_NEAR(averageScores({100.0, 50.0}, policy).value(), 62.5, 1e-12);

    policy.mode = ScoreAveragingPolicy::Mode::Replacement;
    policy.replacementUsesLatest = false;
    EXPECT_NEAR(averageScores({80.0, 70.0}, policy).value(), 80.0, 1e-12);

    policy.mode = ScoreAveragingPolicy::Mode::HighestAttempt;
    policy.retakeCapPercent = 75.0;
    EXPECT_NEAR(averageScores(scores, policy).value(), 75.0, 1e-12);

    EXPECT_FALSE(averageScores({}, policy).hasValue());
}

TEST(GradingFormsPolicyIdentityIsCanonical)
{
    GradingPolicy policy;
    policy.kind = GradingKind::WeightedCategories;
    policy.categories = {{"Homework", core::Weight(20.0), {}, 1}, {"Exam", core::Weight(80.0), {}, std::nullopt}};
    const std::string identity = describeGradingPolicy(policy);
    EXPECT_TRUE(identity.find("kind=weighted-categories") != std::string::npos);
    EXPECT_TRUE(identity.find("[Homework:20.000000:drop=1]") != std::string::npos);
    EXPECT_EQ(identity, describeGradingPolicy(policy));

    GradingPolicy changed = policy;
    changed.rounding.mode = RoundingMode::HalfUp;
    EXPECT_TRUE(identity != describeGradingPolicy(changed));

    CompositeGradingPolicy composite;
    composite.coursePolicy = policy;
    composite.terms.terms = {{term("spring"), core::Weight(2.0)}, {term("fall"), core::Weight(1.0)}};
    CompositeGradingPolicy reordered = composite;
    reordered.terms.terms = {{term("fall"), core::Weight(1.0)}, {term("spring"), core::Weight(2.0)}};
    // Term order does not change identity.
    EXPECT_EQ(describePolicyIdentity(composite), describePolicyIdentity(reordered));
}
