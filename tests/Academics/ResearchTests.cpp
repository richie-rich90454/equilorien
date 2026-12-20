#include "Academics/Research.h"

#include "TestHarness.h"

#include <string>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

ResearchApproach approach(const std::string& id, double hours, bool feasible = true,
                          InformationValueLevel ordinal = InformationValueLevel::Moderate)
{
    ResearchApproach result;
    result.id = id;
    result.name = id;
    result.expectedTime = core::Duration::fromMinutes(hours * 60.0);
    result.feasible = feasible;
    result.ordinal = ordinal;
    return result;
}

ResearchHypothesis discriminativeHypothesis()
{
    ResearchHypothesis hypothesis;
    hypothesis.id = "h1";
    hypothesis.priorProbability = 0.5;
    hypothesis.probabilityIfSupported = 0.9;
    hypothesis.probabilityIfRefuted = 0.1;
    return hypothesis;
}

} // namespace

TEST(ResearchBinaryEntropy)
{
    EXPECT_NEAR(binaryEntropy(0.5), 1.0, 1e-12);
    EXPECT_NEAR(binaryEntropy(0.0), 0.0, 1e-12);
    EXPECT_NEAR(binaryEntropy(1.0), 0.0, 1e-12);
    EXPECT_TRUE(binaryEntropy(0.9) < binaryEntropy(0.5));
}

TEST(ResearchInformationGainFromLikelihoods)
{
    const auto gain = expectedInformationGain(discriminativeHypothesis());
    EXPECT_TRUE(gain.has_value());
    if (gain) {
        // H(0.5) - H(0.9) = 1 - 0.4690...
        EXPECT_NEAR(*gain, 1.0 - binaryEntropy(0.9), 1e-9);
        EXPECT_TRUE(*gain > 0.5);
    }

    ResearchHypothesis uninformative = discriminativeHypothesis();
    uninformative.probabilityIfSupported = 0.5;
    uninformative.probabilityIfRefuted = 0.5;
    EXPECT_NEAR(expectedInformationGain(uninformative).value(), 0.0, 1e-12);

    ResearchHypothesis missing = discriminativeHypothesis();
    missing.probabilityIfSupported = std::nullopt;
    EXPECT_FALSE(expectedInformationGain(missing).has_value());

    ResearchHypothesis invalid = discriminativeHypothesis();
    invalid.probabilityIfRefuted = 1.5;
    EXPECT_FALSE(expectedInformationGain(invalid).has_value());
}

TEST(ResearchAssessmentQuantifiesWhenDefensible)
{
    const auto assessment = assessResearchApproach(approach("experiment", 2.0),
                                                   {discriminativeHypothesis()});
    EXPECT_TRUE(assessment.quantified);
    EXPECT_TRUE(assessment.informationGain.has_value());
    EXPECT_NEAR(assessment.uncertaintyReduction, assessment.informationGain.value(), 1e-9);
    EXPECT_TRUE(assessment.valuePerHour.has_value());
    if (assessment.valuePerHour) {
        EXPECT_NEAR(*assessment.valuePerHour, assessment.informationGain.value() / 2.0, 1e-9);
    }
    // A refutation is still information.
    EXPECT_TRUE(assessment.rationale.find("refuted") != std::string::npos);
}

TEST(ResearchAssessmentFallsBackToOrdinal)
{
    ResearchHypothesis vague = discriminativeHypothesis();
    vague.probabilityIfRefuted = std::nullopt;
    ResearchApproach declared = approach("survey", 3.0, true, InformationValueLevel::High);
    const auto assessment = assessResearchApproach(declared, {vague});
    EXPECT_FALSE(assessment.quantified);
    EXPECT_FALSE(assessment.informationGain.has_value());
    EXPECT_EQ(assessment.ordinal, InformationValueLevel::High);
    EXPECT_TRUE(assessment.rationale.find("ordinal") != std::string::npos);
}

TEST(ResearchRankingIsDeterministicAndFeasibilityFirst)
{
    std::vector<ResearchApproach> approaches = {
        approach("b", 1.0, true, InformationValueLevel::Moderate),
        approach("a", 1.0, true, InformationValueLevel::Moderate),
        approach("c", 1.0, false, InformationValueLevel::Decisive),
        approach("d", 1.0, true, InformationValueLevel::High),
    };
    const auto ranked = rankResearchApproaches(approaches, {discriminativeHypothesis()});
    EXPECT_EQ(ranked.size(), std::size_t{4});
    EXPECT_EQ(ranked.front().approachId, "d");
    EXPECT_EQ(ranked.back().approachId, "c"); // infeasible last despite decisive ordinal

    const auto again = rankResearchApproaches(approaches, {discriminativeHypothesis()});
    for (std::size_t i = 0; i < ranked.size(); ++i) {
        EXPECT_EQ(ranked[i].approachId, again[i].approachId);
    }
}

TEST(ResearchOrdinalNames)
{
    EXPECT_EQ(std::string(toString(InformationValueLevel::None)), "none");
    EXPECT_EQ(std::string(toString(InformationValueLevel::Decisive)), "decisive");
}
