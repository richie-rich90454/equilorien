#include "Academics/Goals.h"

#include "TestHarness.h"

#include <string>
#include <vector>

using namespace equilorien::academics;

namespace {

std::vector<CourseOutlook> outlooks()
{
    return {
        {"math", 93.0, 95.0, std::nullopt, 4.0},
        {"history", 86.0, 88.0, std::nullopt, 3.0},
        {"chemistry", 90.0, 91.0, 97.0, 4.0},
    };
}

CourseGoal goal(const std::string& course, CourseGoalType type, std::optional<double> threshold = std::nullopt)
{
    CourseGoal result;
    result.courseId = course;
    result.type = type;
    result.threshold = threshold;
    return result;
}

const GoalEvaluation& findEvaluation(const std::vector<GoalEvaluation>& evaluations,
                                     const std::string& courseId, CourseGoalType type)
{
    static const GoalEvaluation missing{};
    for (const GoalEvaluation& evaluation : evaluations) {
        if (evaluation.courseId == courseId && evaluation.type == type) {
            return evaluation;
        }
    }
    return missing;
}

} // namespace

TEST(GoalsMaintainAndAvoidDiffer)
{
    AcademicGoalSet set;
    set.goals = {goal("math", CourseGoalType::MaintainAtLeast, 93.0),
        goal("history", CourseGoalType::AvoidBelow, 90.0)};
    const auto evaluations = evaluateGoals(set, outlooks());
    EXPECT_EQ(evaluations.size(), std::size_t{2});

    const GoalEvaluation& maintained = findEvaluation(evaluations, "math", CourseGoalType::MaintainAtLeast);
    EXPECT_TRUE(maintained.satisfied);
    EXPECT_NEAR(maintained.margin, 2.0, 1e-12);
    EXPECT_NEAR(maintained.shortfall, 0.0, 1e-12);

    const GoalEvaluation& avoided = findEvaluation(evaluations, "history", CourseGoalType::AvoidBelow);
    EXPECT_FALSE(avoided.satisfied);
    EXPECT_NEAR(avoided.margin, -2.0, 1e-12);
    // AvoidBelow penalizes being below twice as strongly as MaintainAtLeast.
    EXPECT_NEAR(avoided.score, -4.0, 1e-12);
    EXPECT_NEAR(avoided.shortfall, 2.0, 1e-12);
}

TEST(GoalsMarginMaximizeAndPriority)
{
    AcademicGoalSet set;
    CourseGoal margin = goal("chemistry", CourseGoalType::MarginAboveThreshold, 90.0);
    margin.margin = 3.0;
    CourseGoal priority = goal("math", CourseGoalType::Prioritize);
    priority.importance = 2.0;
    set.goals = {margin, priority, goal("history", CourseGoalType::Maximize)};
    const auto evaluations = evaluateGoals(set, outlooks());

    const GoalEvaluation& margined = findEvaluation(evaluations, "chemistry", CourseGoalType::MarginAboveThreshold);
    EXPECT_FALSE(margined.satisfied); // 91 < 93
    EXPECT_NEAR(margined.shortfall, 2.0, 1e-12);

    const GoalEvaluation& prioritized = findEvaluation(evaluations, "math", CourseGoalType::Prioritize);
    EXPECT_NEAR(prioritized.score, 190.0, 1e-12);

    const GoalEvaluation& maximized = findEvaluation(evaluations, "history", CourseGoalType::Maximize);
    EXPECT_NEAR(maximized.score, 88.0, 1e-12);
}

TEST(GoalsBalanceAcrossCourses)
{
    AcademicGoalSet set;
    CourseGoal balanced = goal("chemistry", CourseGoalType::Balance);
    balanced.margin = 2.0;
    set.goals = {balanced};
    const auto evaluations = evaluateGoals(set, outlooks());
    // Mean projection is 91.33; chemistry is 0.33 away, inside the 2 point tolerance.
    EXPECT_TRUE(evaluations.front().satisfied);
    EXPECT_NEAR(evaluations.front().margin, 2.0 - (91.333333 - 91.0), 1e-5);

    CourseGoal math = goal("math", CourseGoalType::Balance);
    math.margin = 2.0;
    set.goals = {math};
    const auto mathEvaluations = evaluateGoals(set, outlooks());
    EXPECT_FALSE(mathEvaluations.front().satisfied); // 95 is 3.67 from the mean
}

TEST(GoalsCourseImportanceAndCredits)
{
    AcademicGoalSet set;
    set.creditWeighted = true;
    set.defaultImportance = 1.0;
    set.goals = {goal("history", CourseGoalType::Maximize)};
    const auto evaluations = evaluateGoals(set, outlooks());
    EXPECT_NEAR(evaluations.front().importance, 3.0, 1e-12); // history credit hours

    set.creditWeighted = false;
    const auto fallback = evaluateGoals(set, outlooks());
    EXPECT_NEAR(fallback.front().importance, 1.0, 1e-12);

    set.goals.front().importance = 2.5;
    const auto explicitImportance = evaluateGoals(set, outlooks());
    EXPECT_NEAR(explicitImportance.front().importance, 2.5, 1e-12);
}

TEST(GoalsTargetIsNeverGuaranteed)
{
    AcademicGoalSet set;
    set.goals = {goal("chemistry", CourseGoalType::Maximize)};
    const auto evaluations = evaluateGoals(set, outlooks());
    EXPECT_FALSE(evaluations.front().guaranteed);
    EXPECT_TRUE(evaluations.front().rationale.find("not a guarantee") != std::string::npos);
}

TEST(GoalsMissingOutlookIsNotAssumed)
{
    AcademicGoalSet set;
    set.goals = {goal("physics", CourseGoalType::MaintainAtLeast, 90.0)};
    const auto evaluations = evaluateGoals(set, outlooks());
    EXPECT_FALSE(evaluations.front().satisfied);
    EXPECT_TRUE(evaluations.front().rationale.find("no grade outlook") != std::string::npos);
}

TEST(GoalsLexicographicOrdering)
{
    std::vector<GoalEvaluation> candidate(2);
    candidate[0].score = 90.0;
    candidate[0].priorityRank = 2;
    candidate[1].score = 95.0;
    candidate[1].priorityRank = 1;

    std::vector<GoalEvaluation> incumbent(2);
    incumbent[0].score = 95.0;
    incumbent[0].priorityRank = 2;
    incumbent[1].score = 90.0;
    incumbent[1].priorityRank = 1;

    EXPECT_TRUE(lexicographicGoalOrder(candidate, incumbent));
    EXPECT_FALSE(lexicographicGoalOrder(incumbent, candidate));
    EXPECT_FALSE(lexicographicGoalOrder(candidate, candidate));
}

TEST(GoalsWeightedScore)
{
    std::vector<GoalEvaluation> evaluations(2);
    evaluations[0].importance = 1.0;
    evaluations[0].score = 10.0;
    evaluations[1].importance = 3.0;
    evaluations[1].score = 20.0;
    EXPECT_NEAR(weightedGoalScore(evaluations), (10.0 + 60.0) / 4.0, 1e-12);
    EXPECT_NEAR(weightedGoalScore({}), 0.0, 1e-12);
}
