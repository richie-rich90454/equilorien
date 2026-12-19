#include "Academics/Topics.h"

#include "TestHarness.h"

#include <cmath>
#include <vector>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

Topic topic(const char* id, double mastery)
{
    Topic result;
    result.id = TopicId(id);
    result.name = id;
    result.mastery = core::Metric<double>::estimated(mastery);
    return result;
}

const AssessmentImpact* findImpact(const TopicMasteryChange& change, const char* id)
{
    for (const AssessmentImpact& impact : change.assessmentImpacts) {
        if (impact.assessment == AssessmentId(id)) {
            return &impact;
        }
    }
    return nullptr;
}

} // namespace

TEST(topicValidation)
{
    std::vector<Topic> topics{topic("math", 0.8), topic("algebra", 0.6)};
    topics[1].prerequisites = {TopicId("math")};
    EXPECT_TRUE(validateTopics(topics).ok());

    std::vector<Topic> unknown = topics;
    unknown[1].prerequisites = {TopicId("missing")};
    EXPECT_FALSE(validateTopics(unknown).ok());

    std::vector<Topic> cyclic = topics;
    cyclic[0].prerequisites = {TopicId("algebra")};
    EXPECT_FALSE(validateTopics(cyclic).ok());

    std::vector<Topic> duplicate = topics;
    duplicate.push_back(topic("math", 0.5));
    EXPECT_FALSE(validateTopics(duplicate).ok());
}

TEST(topicWeightedAssessmentScore)
{
    const std::vector<Topic> topics{topic("math", 0.8), topic("geometry", 0.5)};
    Assessment assessment;
    assessment.topics = {TopicWeight{TopicId("math"), core::Weight(2)}, TopicWeight{TopicId("geometry"), core::Weight(1)}};
    const auto percent = assessmentPercentFromTopics(assessment, topics);
    EXPECT_TRUE(percent.hasValue());
    EXPECT_NEAR(percent.value(), (0.8 * 2 + 0.5) / 3.0 * 100.0, 1e-9);

    std::vector<Topic> unknown = topics;
    unknown.push_back(Topic{});
    unknown.back().id = TopicId("unknown");
    Assessment withUnknown;
    withUnknown.topics = {TopicWeight{TopicId("unknown"), core::Weight(1)}};
    EXPECT_FALSE(assessmentPercentFromTopics(withUnknown, unknown).hasValue());
}

TEST(preparationSessionUpdatesMasteryAndAssessments)
{
    std::vector<Topic> topics{topic("math", 0.8), topic("geometry", 0.5)};

    Assessment first;
    first.id = AssessmentId("first");
    first.topics = {TopicWeight{TopicId("geometry"), core::Weight(1)}, TopicWeight{TopicId("math"), core::Weight(1)}};
    Assessment second;
    second.id = AssessmentId("second");
    second.topics = {TopicWeight{TopicId("geometry"), core::Weight(2)}};
    Assessment unrelated;
    unrelated.id = AssessmentId("unrelated");
    unrelated.topics = {TopicWeight{TopicId("math"), core::Weight(1)}};

    PreparationSession session{TopicId("geometry"), core::Duration::fromMinutes(60), 1.0};
    const auto change = applyPreparationSession(topics, {first, second, unrelated}, session);
    EXPECT_TRUE(change.hasValue());

    const double gain = 0.5 * (1.0 - std::exp(-1.0));
    EXPECT_NEAR(change.value().before, 0.5, 1e-12);
    EXPECT_NEAR(change.value().after, 0.5 + gain, 1e-12);
    EXPECT_NEAR(topicMastery(topics, TopicId("geometry")).value_or(-1), 0.5 + gain, 1e-12);

    const AssessmentImpact* firstImpact = findImpact(change.value(), "first");
    const AssessmentImpact* secondImpact = findImpact(change.value(), "second");
    EXPECT_TRUE(firstImpact != nullptr);
    EXPECT_TRUE(secondImpact != nullptr);
    EXPECT_TRUE(findImpact(change.value(), "unrelated") == nullptr);
    EXPECT_NEAR(firstImpact->percentDelta, gain / 2.0 * 100.0, 1e-9);
    EXPECT_NEAR(secondImpact->percentDelta, gain * 100.0, 1e-9);
}

TEST(preparationSessionRejectsUnknownMastery)
{
    std::vector<Topic> topics;
    Topic unknown;
    unknown.id = TopicId("unknown");
    topics.push_back(unknown);
    const auto change =
        applyPreparationSession(topics, {}, PreparationSession{TopicId("unknown"), core::Duration::fromMinutes(30), 1.0});
    EXPECT_FALSE(change.hasValue());
}
