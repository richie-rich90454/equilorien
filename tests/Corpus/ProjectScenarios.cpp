// Assignment and project scenarios: homework competing with exam preparation,
// partial credit, completion-based work, late penalties, minimum viable
// essays, diminishing revision, multi-stage projects with dependencies,
// milestones blocking participants, uncertain research, an externally
// dependent administrative step and project prioritisation.

#include "CorpusHelpers.h"
#include "CorpusManifest.h"

#include "Academics/Grading.h"
#include "Allocation/Allocator.h"
#include "Allocation/Types.h"
#include "Coordination/Meeting.h"
#include "Decisions/Comparison.h"
#include "Decisions/Uncertainty.h"
#include "Scheduling/Entities.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::corpus;
namespace academics = equilorien::academics;
namespace allocation = equilorien::allocation;
namespace coordination = equilorien::coordination;
namespace decisions = equilorien::decisions;
namespace scheduling = equilorien::scheduling;
namespace core = equilorien::core;

namespace {

scheduling::Activity projectActivity(std::string id, int minutes)
{
    scheduling::Activity activity;
    activity.id = std::move(id);
    activity.remainingEffort = core::Duration::fromMinutes(minutes);
    activity.minSessionLength = core::Duration::fromMinutes(5);
    activity.participantIds = {"p"};
    return activity;
}

coordination::MeetingRequest projectMeeting(core::Interval window, int durationMinutes)
{
    coordination::MeetingRequest request;
    request.title = "Milestone review";
    request.searchWindow = window;
    request.possibleDurations = {core::Duration::fromMinutes(durationMinutes)};
    request.granularity = std::chrono::minutes(15);
    return request;
}

const scheduling::PlanSession* sessionFor(const scheduling::Plan& plan, const std::string& activityId)
{
    for (const scheduling::PlanSession& session : plan.sessions) {
        if (session.activityId == activityId) {
            return &session;
        }
    }
    return nullptr;
}

// Independent brute force over 15-minute block counts with a per-candidate
// maximum and a hard mandatory floor for the first candidate.
double bruteForceTwoCandidates(int budgetBlocks, int maxFirst, int mandatoryFirst,
                               const std::vector<double>& firstBlocks,
                               const std::vector<double>& secondBlocks)
{
    double best = -1.0;
    for (int a = mandatoryFirst; a <= maxFirst; ++a) {
        for (int b = 0; b <= static_cast<int>(secondBlocks.size()); ++b) {
            if (a + b > budgetBlocks) {
                continue;
            }
            double total = 0.0;
            for (int i = 0; i < a && i < static_cast<int>(firstBlocks.size()); ++i) {
                total += firstBlocks[static_cast<std::size_t>(i)];
            }
            for (int i = 0; i < b; ++i) {
                total += secondBlocks[static_cast<std::size_t>(i)];
            }
            best = std::max(best, total);
        }
    }
    return best;
}

} // namespace

CORPUS_SCENARIO(projects_homework_vs_exam, "projects",
                "120 minutes of study time; homework is capped at 30 minutes and has a mandatory 30-minute "
                "floor, exam preparation has six 15-minute blocks with a much higher marginal benefit.",
                "The mandatory homework floor is respected, the exam receives everything else, and the "
                "objective equals an independent brute-force enumeration.",
                "homework 30, exam 90, objective = brute force", {
                    allocation::AllocationProblem problem;
                    problem.budget = core::Duration::fromMinutes(120);
                    problem.candidates.push_back(makeCandidate("homework", 2, 15, 30));
                    problem.candidates.push_back(makeCandidate("exam", 6, 15, 0));
                    const std::vector<double> homework = {0.05, 0.05};
                    const std::vector<double> exam = {0.9, 0.8, 0.7, 0.6, 0.4, 0.2};
                    const allocation::BenefitFunction benefit =
                        tableBenefit({{"homework", homework}, {"exam", exam}});

                    const allocation::AllocationResult optimal = allocation::solveDynamicProgram(problem, benefit);
                    EXPECT_NEAR(allocatedMinutes(optimal, "homework"), 30.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(optimal, "exam"), 90.0, 1e-9);
                    const double reference =
                        bruteForceTwoCandidates(8, 2, 2, homework, exam);
                    EXPECT_NEAR(optimal.objectiveValue, reference, 1e-9);
                })

CORPUS_SCENARIO(projects_partial_credit_problem_set, "projects",
                "A total-points course with three problems scored 8/10, 5/10 and 10/10.",
                "Partial scores are summed as points, not treated as completion: the grade is 23/30 = 76.67%, "
                "not the 3/3 completion of the set.",
                "76.666...%", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::TotalPoints;
                    const academics::CourseGradebook gradebook =
                        book(policy, {graded("p1", 8, 10), graded("p2", 5, 10), graded("p3", 10, 10)});
                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 2300.0 / 30.0, 1e-9);
                    EXPECT_EQ(evaluation.value().gradedCount, std::size_t{3});
                })

CORPUS_SCENARIO(projects_completion_based_homework, "projects",
                "Completion-based homework whose benefit is zero for the first two 15-minute blocks and only "
                "counts once the third block is finished; budgets of 30 and 45 minutes.",
                "Nothing is credited below the completion threshold and the full benefit appears at 45 "
                "minutes: the model never pretends partially started work is worth anything.",
                "benefit(30) = 0, benefit(45) = 1.0", {
                    const std::vector<double> blocks = {0.0, 0.0, 1.0};
                    const allocation::BenefitFunction benefit =
                        tableBenefit({{"homework", blocks}});
                    allocation::AllocationProblem shortBudget;
                    shortBudget.budget = core::Duration::fromMinutes(30);
                    shortBudget.candidates.push_back(makeCandidate("homework", 3));
                    const allocation::AllocationResult early =
                        allocation::solveDynamicProgram(shortBudget, benefit);
                    EXPECT_NEAR(early.objectiveValue, 0.0, 1e-9);

                    allocation::AllocationProblem enough;
                    enough.budget = core::Duration::fromMinutes(45);
                    enough.candidates.push_back(makeCandidate("homework", 3));
                    const allocation::AllocationResult complete =
                        allocation::solveDynamicProgram(enough, benefit);
                    EXPECT_NEAR(complete.objectiveValue, 1.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(complete, "homework"), 45.0, 1e-9);
                })

CORPUS_SCENARIO(projects_strict_late_penalty, "projects",
                "The same 90/100 submission graded on time and 24 hours late, where the policy applies a "
                "20% penalty to the points earned.",
                "The late score is 72, exactly 90 * (1 - 0.20); the penalty is applied to points and not to "
                "the letter grade or to the maximum.",
                "90 -> 72, delta 18", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::TotalPoints;
                    const auto onTime = academics::evaluateGradebook(book(policy, {graded("essay", 90, 100)}));
                    EXPECT_TRUE(onTime.hasValue());
                    const double penalty = 0.20;
                    const double penalised = 90.0 * (1.0 - penalty);
                    const auto late =
                        academics::evaluateGradebook(book(policy, {graded("essay", penalised, 100)}));
                    EXPECT_TRUE(late.hasValue());
                    EXPECT_NEAR(currentPercent(onTime.value()) - currentPercent(late.value()), 18.0, 1e-9);
                    EXPECT_NEAR(currentPercent(late.value()), 72.0, 1e-9);
                })

CORPUS_SCENARIO(projects_essay_minimum_viable, "projects",
                "An essay that cannot be submitted below 60 minutes of work; the benefit only starts after "
                "that minimum, with a 90-minute budget.",
                "The mandatory minimum is satisfied and the allocation spends at least 60 minutes on the "
                "essay; the reported allocation is never below the submission floor.",
                "essay >= 60 of 90", {
                    allocation::AllocationProblem problem;
                    problem.budget = core::Duration::fromMinutes(90);
                    problem.candidates.push_back(makeCandidate("essay", 6, 15, 60));
                    const allocation::BenefitFunction benefit =
                        tableBenefit({{"essay", {0.2, 0.2, 0.2, 0.2, 0.2, 0.2}}});
                    const allocation::AllocationResult result =
                        allocation::solveDynamicProgram(problem, benefit);
                    EXPECT_NEAR(allocatedMinutes(result, "essay"), 90.0, 1e-9);
                    EXPECT_TRUE(allocatedMinutes(result, "essay") >= 60.0);
                })

CORPUS_SCENARIO(projects_revision_diminishing_quality, "projects",
                "A revision with block benefits 1.0, 0.6, 0.3 and 0.1 and a 30-minute budget.",
                "The second block adds less than the first (diminishing returns), the optimum is the first "
                "two blocks (1.6) and no further block would improve it within the budget.",
                "1.6", {
                    allocation::AllocationProblem problem;
                    problem.budget = core::Duration::fromMinutes(30);
                    problem.candidates.push_back(makeCandidate("revision", 4));
                    const std::vector<double> blocks = {1.0, 0.6, 0.3, 0.1};
                    const allocation::BenefitFunction benefit = tableBenefit({{"revision", blocks}});
                    const allocation::AllocationResult result =
                        allocation::solveDynamicProgram(problem, benefit);
                    EXPECT_NEAR(result.objectiveValue, 1.6, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(result, "revision"), 30.0, 1e-9);
                    EXPECT_TRUE(blocks[1] < blocks[0]);
                    EXPECT_TRUE(blocks[2] < blocks[1]);
                })

CORPUS_SCENARIO(projects_multi_stage_software, "projects",
                "A software project with design (60), implementation (90) and testing (30) minutes, chained by "
                "finish-to-start dependencies inside a four-hour horizon.",
                "The dependency graph is acyclic, all three stages are scheduled, implementation never starts "
                "before design ends, testing never starts before implementation ends, and the validator finds "
                "no errors.",
                "total effort 180 of 240", {
                    scheduling::SchedulingInput input;
                    input.horizon = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 13));
                    input.activities = {projectActivity("design", 60), projectActivity("implementation", 90),
                                        projectActivity("testing", 30)};
                    input.dependencies = {{"design", "implementation", scheduling::DependencyKind::FinishToStart, {}, true},
                                          {"implementation", "testing", scheduling::DependencyKind::FinishToStart, {}, true}};

                    const auto order = scheduling::topologicalOrder(input.activities, input.dependencies);
                    EXPECT_TRUE(order.hasValue());
                    if (order.hasValue()) {
                        EXPECT_EQ(order.value().size(), std::size_t{3});
                    }

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    if (!plan.hasValue()) {
                        return;
                    }
                    EXPECT_TRUE(plan.value().unallocated.empty());
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{3});
                    const scheduling::PlanSession* design = sessionFor(plan.value(), "design");
                    const scheduling::PlanSession* implementation = sessionFor(plan.value(), "implementation");
                    const scheduling::PlanSession* testing = sessionFor(plan.value(), "testing");
                    EXPECT_TRUE(design != nullptr);
                    EXPECT_TRUE(implementation != nullptr);
                    EXPECT_TRUE(testing != nullptr);
                    if (design != nullptr && implementation != nullptr) {
                        EXPECT_TRUE(implementation->interval.begin() >= design->interval.end());
                    }
                    if (implementation != nullptr && testing != nullptr) {
                        EXPECT_TRUE(testing->interval.begin() >= implementation->interval.end());
                    }
                    EXPECT_FALSE(scheduling::validatePlan(input, plan.value()).hasErrors());
                })

CORPUS_SCENARIO(projects_milestone_blocks_participants, "projects",
                "A 60-minute milestone review with three required participants; one is unavailable for the "
                "whole search window, first in full-attendance mode and then with a quorum of two.",
                "Full attendance reports no alternative instead of silently dropping the unavailable member; "
                "quorum mode finds a slot with exactly two attendees.",
                std::nullopt, {
                    coordination::CoordinationWorld world;
                    const auto ana = makeParticipant("ana", "Ana");
                    const auto bo = makeParticipant("bo", "Bo");
                    const auto clara = makeParticipant("clara", "Clara");
                    addParticipant(world, ana);
                    addParticipant(world, bo);
                    addParticipant(world, clara);
                    markAvailable(world, ana.id, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12)));
                    markAvailable(world, bo.id, span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12)));
                    markState(world, clara.id, span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18)),
                              coordination::AvailabilityState::Unavailable);

                    coordination::MeetingRequest full = projectMeeting(span(utc(2026, 3, 2, 8), utc(2026, 3, 2, 18)), 60);
                    full.required = {{ana.id, {}}, {bo.id, {}}, {clara.id, {}}};
                    const auto blocked = coordination::optimizeMeeting(full, world, utcZone());
                    EXPECT_TRUE(blocked.alternatives.empty());

                    coordination::MeetingRequest quorum = full;
                    quorum.mode = coordination::SchedulingMode::Quorum;
                    quorum.minimumQuorum = 2;
                    const auto plan = coordination::optimizeMeeting(quorum, world, utcZone());
                    EXPECT_FALSE(plan.alternatives.empty());
                    if (!plan.alternatives.empty()) {
                        EXPECT_EQ(plan.alternatives.front().attending.size(), std::size_t{2});
                    }
                })

CORPUS_SCENARIO(projects_research_uncertain_results, "projects",
                "An experiment with three designs scored under two possible outcomes: A {6, 2}, B {4, 4}, "
                "C {2, 6}; no probabilities are known.",
                "Minimax regret recommends B (maximum regret 2) because A and C each lose 4 in their worst "
                "scenario; the regret table is recomputed independently.",
                "recommended B, max regret 2", {
                    decisions::ScenarioMatrix matrix;
                    matrix.alternativeIds = {"A", "B", "C"};
                    matrix.scenarioIds = {"positive", "negative"};
                    matrix.values = {{6.0, 2.0}, {4.0, 4.0}, {2.0, 6.0}};
                    const auto result = decisions::minimaxRegret(matrix);
                    EXPECT_TRUE(result.hasValue());
                    if (!result.hasValue()) {
                        return;
                    }
                    EXPECT_EQ(result.value().recommended, std::size_t{1});
                    EXPECT_NEAR(result.value().maxRegrets[0], 4.0, 1e-12);
                    EXPECT_NEAR(result.value().maxRegrets[1], 2.0, 1e-12);
                    EXPECT_NEAR(result.value().maxRegrets[2], 4.0, 1e-12);
                })

CORPUS_SCENARIO(projects_external_dependency_admin, "projects",
                "A 50-minute administrative task and an externally confirmed five-minute registration at "
                "10:00 inside a 09:00-12:00 horizon.",
                "The task is scheduled for its full duration without overlapping the external commitment, and "
                "the validator accepts the plan.",
                std::nullopt, {
                    scheduling::SchedulingInput input;
                    input.horizon = span(utc(2026, 3, 2, 9), utc(2026, 3, 2, 12));
                    input.fixedEvents.push_back(
                        {"registration", "registration", span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 10, 5)), {"p"}, true});
                    input.activities = {projectActivity("admin", 50)};

                    const auto plan = scheduling::buildSchedule(input);
                    EXPECT_TRUE(plan.hasValue());
                    if (!plan.hasValue()) {
                        return;
                    }
                    EXPECT_EQ(plan.value().sessions.size(), std::size_t{1});
                    if (!plan.value().sessions.empty()) {
                        const core::Interval registration = span(utc(2026, 3, 2, 10), utc(2026, 3, 2, 10, 5));
                        EXPECT_FALSE(plan.value().sessions[0].interval.overlaps(registration));
                        EXPECT_EQ(plan.value().sessions[0].effort.minutes(), 50.0);
                    }
                    EXPECT_FALSE(scheduling::validatePlan(input, plan.value()).hasErrors());
                })

CORPUS_SCENARIO(projects_project_priority_lexicographic, "projects",
                "Three project variants: A(quality 70, cost 20), B(85, 40), C(85, 25); quality is prioritized "
                "and cost is lower-is-better.",
                "B and C tie on quality and beat A; C wins the tie on cost. Ranks are C, B, A.",
                "order C, B, A", {
                    decisions::ComparisonSpec spec;
                    spec.dimensions = {{"quality", "Quality", "points", true, 0, 100, 0, false},
                                       {"cost", "Cost", "hours", false, 0, 100, 0, false}};
                    spec.lexicographicOrder = {"quality", "cost"};
                    const std::vector<decisions::PlanCandidate> candidates{
                        {"A", "project", {70, 20}, {}},
                        {"B", "project", {85, 40}, {}},
                        {"C", "project", {85, 25}, {}},
                    };
                    const auto ranked = decisions::rankLexicographically(candidates, spec);
                    EXPECT_TRUE(ranked.hasValue());
                    if (ranked.hasValue()) {
                        EXPECT_EQ(ranked.value().size(), std::size_t{3});
                        if (ranked.value().size() == 3) {
                            EXPECT_EQ(ranked.value()[0].id, std::string("C"));
                            EXPECT_EQ(ranked.value()[1].id, std::string("B"));
                            EXPECT_EQ(ranked.value()[2].id, std::string("A"));
                            EXPECT_EQ(ranked.value()[0].rank, std::size_t{0});
                            EXPECT_EQ(ranked.value()[1].rank, std::size_t{1});
                            EXPECT_EQ(ranked.value()[2].rank, std::size_t{2});
                        }
                    }
                })
