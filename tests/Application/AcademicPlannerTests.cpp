#include "Application/AcademicPlanner.h"
#include "Application/PlanningPipeline.h"
#include "Academics/Topics.h"
#include "TestHarness.h"

#include <chrono>
#include <cmath>
#include <vector>

using namespace equilorien;
using namespace equilorien::application;

namespace {

PreparationRequest oneAssessment()
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(120);
    PreparationAssessment assessment;
    assessment.id = "a";
    assessment.title = "Assessment";
    assessment.courseWeightPercent = 20.0;
    assessment.curve.baseScore = 0.4;
    assessment.curve.maxScore = 1.0;
    assessment.curve.minutesToMax = 120.0;
    assessment.estimatedPreparation = core::Duration::fromMinutes(120);
    request.assessments.push_back(assessment);
    return request;
}

} // namespace

TEST(preparation_frontier_stops_when_cancelled)
{
    int calls = 0;
    const auto points = preparationFrontier(
        oneAssessment(), core::Duration::fromMinutes(300), core::Duration::fromMinutes(30),
        [&calls] {
            ++calls;
            return calls > 2;
        },
        {});
    // Two budgets were solved before the cancellation was observed.
    EXPECT_TRUE(points.size() <= 3);
    EXPECT_TRUE(!points.empty());
}

TEST(preparation_frontier_reports_progress)
{
    double last = 0.0;
    bool monotone = true;
    const auto points = preparationFrontier(
        oneAssessment(), core::Duration::fromMinutes(120), core::Duration::fromMinutes(30), {},
        [&last, &monotone](double fraction) {
            monotone = monotone && fraction >= last;
            last = fraction;
        });
    EXPECT_TRUE(!points.empty());
    EXPECT_TRUE(monotone);
    EXPECT_NEAR(last, 1.0, 1e-9);
}

TEST(shared_topics_allocate_as_one_group)
{
    const auto request = [](bool shared) {
        PreparationRequest result;
        result.availableTime = core::Duration::fromMinutes(120);
        result.increment = core::Duration::fromMinutes(15);
        for (const char* id : {"a", "b"}) {
            PreparationAssessment assessment;
            assessment.id = id;
            assessment.title = id;
            assessment.courseWeightPercent = 20.0;
            assessment.curve.baseScore = 0.4;
            assessment.curve.maxScore = 1.0;
            assessment.curve.minutesToMax = 120.0;
            assessment.estimatedPreparation = core::Duration::fromMinutes(120);
            if (shared) {
                assessment.topics = {{"chemistry", 0.2}};
            }
            result.assessments.push_back(assessment);
        }
        return result;
    };

    const PreparationPlan separate = planPreparation(request(false));
    const PreparationPlan grouped = planPreparation(request(true));
    EXPECT_TRUE(separate.status != core::SolverStatus::InvalidInput);
    EXPECT_TRUE(grouped.status != core::SolverStatus::InvalidInput);
    EXPECT_TRUE(!grouped.entries.empty());
    EXPECT_TRUE(!separate.entries.empty());
    // One shared mastery state evaluated once per group total is worth more
    // than two independent investments, so the objective must differ.
    EXPECT_TRUE(std::fabs(separate.objectiveValue - grouped.objectiveValue) > 1e-6);
    EXPECT_TRUE(grouped.objectiveValue > separate.objectiveValue);
    core::Duration groupedTotal{};
    for (const PreparationAllocation& entry : grouped.entries) {
        groupedTotal += entry.allocated;
    }
    EXPECT_TRUE(groupedTotal == core::Duration::fromMinutes(120));

    bool linked = false;
    for (const LearningTopicLink& topic : grouped.learningTopics) {
        if (topic.topic == "chemistry") {
            linked = topic.assessmentIds.size() == 2;
        }
    }
    EXPECT_TRUE(linked);
}

TEST(shared_preparation_update_propagates_to_every_assessment)
{
    std::vector<academics::Topic> topics;
    academics::Topic chemistry;
    chemistry.id = academics::TopicId("chemistry");
    chemistry.name = "chemistry";
    chemistry.mastery = core::Metric<double>::estimated(0.2);
    topics.push_back(chemistry);

    std::vector<academics::Assessment> assessments(2);
    assessments[0].id = academics::AssessmentId("a");
    assessments[0].topics = {academics::TopicWeight{academics::TopicId("chemistry"), core::Weight(1)}};
    assessments[1].id = academics::AssessmentId("b");
    assessments[1].topics = {academics::TopicWeight{academics::TopicId("chemistry"), core::Weight(2)}};

    const academics::PreparationSession session{academics::TopicId("chemistry"),
                                                core::Duration::fromMinutes(60), 1.0};
    const auto benefit = academics::sharedPreparationBenefit(topics, assessments, session);
    EXPECT_TRUE(benefit.hasValue());
    EXPECT_TRUE(benefit.value().masteryAfter > benefit.value().masteryBefore);
    EXPECT_TRUE(benefit.value().impacts.size() == 2);
    EXPECT_TRUE(benefit.value().totalPercentGain > 0.0);
}

TEST(planning_pipeline_reports_cancellation)
{
    PlanningPipelineRequest request;
    request.preparation = oneAssessment();
    const core::Instant now(std::chrono::seconds(0));
    request.schedule.horizon = core::Interval{now, now + std::chrono::hours(24)};
    request.schedule.availabilityWindows = {request.schedule.horizon};
    request.schedule.minimumWindowLength = core::Duration::fromMinutes(15);
    request.cancelled = [] { return true; };
    const PlanningPipelineResult result = runPlanningPipeline(request);
    EXPECT_TRUE(result.status == core::SolverStatus::Cancelled);
    EXPECT_FALSE(result.executable);
}

TEST(planning_pipeline_reports_stage_progress)
{
    PlanningPipelineRequest request;
    request.preparation = oneAssessment();
    const core::Instant now(std::chrono::seconds(0));
    request.schedule.horizon = core::Interval{now, now + std::chrono::hours(24)};
    request.schedule.availabilityWindows = {request.schedule.horizon};
    request.schedule.minimumWindowLength = core::Duration::fromMinutes(15);
    double last = 0.0;
    bool monotone = true;
    request.progress = [&last, &monotone](double fraction, const std::string&) {
        monotone = monotone && fraction >= last;
        last = fraction;
    };
    const PlanningPipelineResult result = runPlanningPipeline(request);
    EXPECT_TRUE(monotone);
    EXPECT_TRUE(last >= 0.8);
    EXPECT_TRUE(result.status != core::SolverStatus::InvalidInput);
}
