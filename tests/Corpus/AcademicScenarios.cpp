// Academic allocation, grading, preparation and recovery scenarios.
//
// The specification's two permanent reference fixtures (150 minutes -> 4.85,
// 195 minutes -> 5.56 with a 0.18 next block) live here as well.

#include "CorpusHelpers.h"
#include "CorpusManifest.h"

#include "Academics/Grading.h"
#include "Academics/Preparation.h"
#include "Academics/Recovery.h"
#include "Academics/Topics.h"
#include "Allocation/Allocator.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::corpus;
namespace academics = equilorien::academics;
namespace allocation = equilorien::allocation;
namespace core = equilorien::core;

namespace {

// --- the specification's reference allocation example ----------------------

const std::vector<std::string>& referenceOrder()
{
    static const std::vector<std::string> order{"chemistry", "calculus", "english", "history"};
    return order;
}

const std::vector<int>& referenceBlockMaxima()
{
    static const std::vector<int> maxima{6, 3, 2, 8};
    return maxima;
}

const std::map<std::string, std::vector<double>>& referenceBlocks()
{
    static const std::map<std::string, std::vector<double>> blocks{
        {"chemistry", {0.72, 0.54, 0.45, 0.36, 0.27, 0.18}},
        {"calculus", {0.24, 0.12, 0.06}},
        {"english", {0.48, 0.16}},
        {"history", {0.60, 0.60, 0.40, 0.40, 0.30, 0.20, 0.10, 0.10}},
    };
    return blocks;
}

allocation::AllocationProblem referenceProblem(int minutes)
{
    allocation::AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(minutes);
    problem.objectiveId = "combined-course-grade-improvement";
    problem.candidates.push_back(makeCandidate("chemistry", 6));
    problem.candidates.push_back(makeCandidate("calculus", 3));
    problem.candidates.push_back(makeCandidate("english", 2));
    problem.candidates.push_back(makeCandidate("history", 8));
    return problem;
}

allocation::BenefitFunction referenceBenefit()
{
    return tableBenefit(referenceBlocks());
}

// Independent reference: exhaustive enumeration of every 15-minute block
// combination that fits the budget. No solver code is reused.
double bruteForceReference(int minutes)
{
    const auto& blocks = referenceBlocks();
    const auto& order = referenceOrder();
    const auto& maxima = referenceBlockMaxima();
    double best = 0.0;
    for (int a = 0; a <= maxima[0]; ++a) {
        for (int b = 0; b <= maxima[1]; ++b) {
            for (int c = 0; c <= maxima[2]; ++c) {
                for (int d = 0; d <= maxima[3]; ++d) {
                    const int counts[4] = {a, b, c, d};
                    if ((a + b + c + d) * 15 > minutes) {
                        continue;
                    }
                    double total = 0.0;
                    for (std::size_t i = 0; i < order.size(); ++i) {
                        const std::vector<double>& values = blocks.at(order[i]);
                        for (int k = 0; k < counts[i] && k < static_cast<int>(values.size()); ++k) {
                            total += values[static_cast<std::size_t>(k)];
                        }
                    }
                    best = std::max(best, total);
                }
            }
        }
    }
    return best;
}

// --- recovery fixtures ------------------------------------------------------

academics::RecoveryAttempt attempt(double score, int minute, bool approved = true)
{
    academics::RecoveryAttempt result;
    result.score = score;
    result.maxScore = 100.0;
    result.recordedAt = core::Instant(std::chrono::seconds(minute * 60));
    result.approved = approved;
    return result;
}

academics::RecoveryPolicy recoveryPolicy(academics::RecoveryKind kind)
{
    academics::RecoveryPolicy policy;
    policy.kind = kind;
    policy.eligible = true;
    return policy;
}

double effectivePercent(const core::Result<academics::RecoveryOutcome>& outcome)
{
    return outcome.hasValue() ? outcome.value().effectivePercent.value_or(-1.0) : -1.0;
}

// --- preparation fixtures ---------------------------------------------------

academics::Topic topic(const char* id, double mastery)
{
    academics::Topic result;
    result.id = academics::TopicId(id);
    result.name = id;
    result.mastery = core::Metric<double>::estimated(mastery);
    return result;
}

const academics::AssessmentImpact* findImpact(const academics::TopicMasteryChange& change, const char* id)
{
    for (const academics::AssessmentImpact& impact : change.assessmentImpacts) {
        if (impact.assessment == academics::AssessmentId(id)) {
            return &impact;
        }
    }
    return nullptr;
}

} // namespace

// ---------------------------------------------------------------------------
// Reference fixtures
// ---------------------------------------------------------------------------

CORPUS_SCENARIO(academics_reference_150_minutes, "academics",
                "Four assessments with effective course weights 18% Chemistry, 6% Calculus, 8% English and 20% "
                "History; 15-minute effort blocks; marginal score improvements per block as in the specification.",
                "Both solvers report a proven optimum; the objective equals the specification reference 4.85; "
                "the allocation is Chemistry 60, History 75, English 15, Calculus 0; independent brute-force "
                "enumeration of all block combinations finds the same optimum.",
                "4.85 combined grade points (Chemistry 60, History 75, English 15, Calculus 0)", {
                    const allocation::AllocationProblem problem = referenceProblem(150);
                    const allocation::BenefitFunction benefit = referenceBenefit();

                    const allocation::AllocationResult greedy = allocation::solveMarginal(problem, benefit);
                    const allocation::AllocationResult optimal = allocation::solveDynamicProgram(problem, benefit);

                    EXPECT_TRUE(greedy.status == core::SolverStatus::ProvenOptimal);
                    EXPECT_TRUE(optimal.status == core::SolverStatus::ProvenOptimal);
                    EXPECT_NEAR(greedy.objectiveValue, 4.85, 1e-9);
                    EXPECT_NEAR(optimal.objectiveValue, 4.85, 1e-9);

                    EXPECT_NEAR(allocatedMinutes(optimal, "chemistry"), 60.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(optimal, "history"), 75.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(optimal, "english"), 15.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(optimal, "calculus"), 0.0, 1e-9);

                    // Independent reference: exhaustive enumeration.
                    const double reference = bruteForceReference(150);
                    EXPECT_NEAR(reference, 4.85, 1e-9);
                    EXPECT_NEAR(optimal.objectiveValue, reference, 1e-9);

                    core::Duration spent;
                    for (const allocation::AllocationEntry& entry : optimal.entries) {
                        spent += entry.allocated;
                    }
                    EXPECT_TRUE(spent <= problem.budget);
                })

CORPUS_SCENARIO(academics_reference_195_minutes_and_next_block, "academics",
                "Same reference allocation problem with a 195-minute budget, then the same problem at 210 minutes.",
                "The optimum is 5.56; the next 15-minute block after 195 minutes is worth exactly 0.18; "
                "the value function never decreases as the budget grows.",
                "5.56 combined grade points; next block 0.18", {
                    const allocation::BenefitFunction benefit = referenceBenefit();
                    const allocation::AllocationResult optimal =
                        allocation::solveDynamicProgram(referenceProblem(195), benefit);
                    EXPECT_TRUE(optimal.status == core::SolverStatus::ProvenOptimal);
                    EXPECT_NEAR(optimal.objectiveValue, 5.56, 1e-9);
                    EXPECT_NEAR(optimal.objectiveValue, bruteForceReference(195), 1e-9);

                    EXPECT_NEAR(allocatedMinutes(optimal, "chemistry"), 75.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(optimal, "calculus"), 15.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(optimal, "english"), 15.0, 1e-9);
                    EXPECT_NEAR(allocatedMinutes(optimal, "history"), 90.0, 1e-9);

                    const allocation::AllocationResult extended =
                        allocation::solveDynamicProgram(referenceProblem(210), benefit);
                    EXPECT_NEAR(extended.objectiveValue - optimal.objectiveValue, 0.18, 1e-9);
                    EXPECT_NEAR(extended.objectiveValue, bruteForceReference(210), 1e-9);

                    // The value function is non-decreasing by construction.
                    for (std::size_t i = 1; i < extended.valueFunction.size(); ++i) {
                        EXPECT_TRUE(extended.valueFunction[i].second
                                    >= extended.valueFunction[i - 1].second - 1e-9);
                    }
                })

// ---------------------------------------------------------------------------
// Major / minor weighting
// ---------------------------------------------------------------------------

CORPUS_SCENARIO(academics_major_minor_effective_weights, "academics",
                "Major/minor policy 70/30 with one graded major (90%) and one graded minor (80%).",
                "Current grade is 0.7*90 + 0.3*80 = 87; the exact effective weight of the major is 0.7 and "
                "of the minor 0.3; the policy is reported as linear.",
                "87.0 with effective weights 0.7 and 0.3", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::MajorMinor;
                    policy.majorWeight = 0.7;
                    policy.minorWeight = 0.3;
                    academics::GradeEntry major = graded("major", 90, 100);
                    major.classification = academics::AssessmentClassification::Major;
                    academics::GradeEntry minor = graded("minor", 80, 100);
                    minor.classification = academics::AssessmentClassification::Minor;
                    const academics::CourseGradebook gradebook = book(policy, {major, minor});

                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 87.0, 1e-9);
                    EXPECT_TRUE(academics::isLinearPolicy(policy));

                    const auto majorSensitivity = academics::evaluateSensitivity(gradebook, 0, 1.0);
                    const auto minorSensitivity = academics::evaluateSensitivity(gradebook, 1, 1.0);
                    EXPECT_TRUE(majorSensitivity.hasValue());
                    EXPECT_TRUE(minorSensitivity.hasValue());
                    EXPECT_FALSE(majorSensitivity.value().nonlinear);
                    EXPECT_NEAR(*majorSensitivity.value().effectiveWeight, 0.7, 1e-9);
                    EXPECT_NEAR(*minorSensitivity.value().effectiveWeight, 0.3, 1e-9);
                })

CORPUS_SCENARIO(academics_minor_with_unusually_high_impact, "academics",
                "Major/minor policy 70/30 but no major has been graded; two graded minors (100% and 50%).",
                "An absent group is ignored rather than counted as zero, so the minor group carries the full "
                "grade: current is 75 and each minor has effective weight 0.5, not 0.15.",
                "75.0 with minor effective weights 0.5 each", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::MajorMinor;
                    policy.majorWeight = 0.7;
                    policy.minorWeight = 0.3;
                    academics::GradeEntry first = graded("minor-1", 100, 100);
                    first.classification = academics::AssessmentClassification::Minor;
                    academics::GradeEntry second = graded("minor-2", 50, 100);
                    second.classification = academics::AssessmentClassification::Minor;
                    const academics::CourseGradebook gradebook = book(policy, {first, second});

                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 75.0, 1e-9);

                    const auto sensitivity = academics::evaluateSensitivity(gradebook, 0, 1.0);
                    EXPECT_TRUE(sensitivity.hasValue());
                    EXPECT_NEAR(*sensitivity.value().effectiveWeight, 0.5, 1e-9);
                })

CORPUS_SCENARIO(academics_major_with_low_impact, "academics",
                "Major/minor 70/30; major A is 10/10 (100%), major B is 45/90 (50%), minor is 100/100.",
                "Within the major group, the group weight is shared in proportion to maximum score, so the "
                "small major has effective weight 0.07 and the large one 0.63; current is 0.7*55 + 0.3*100.",
                "68.5 with major effective weights 0.07 and 0.63", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::MajorMinor;
                    policy.majorWeight = 0.7;
                    policy.minorWeight = 0.3;
                    academics::GradeEntry small = graded("major-small", 10, 10);
                    small.classification = academics::AssessmentClassification::Major;
                    academics::GradeEntry large = graded("major-large", 45, 90);
                    large.classification = academics::AssessmentClassification::Major;
                    academics::GradeEntry minor = graded("minor", 100, 100);
                    minor.classification = academics::AssessmentClassification::Minor;
                    const academics::CourseGradebook gradebook = book(policy, {small, large, minor});

                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 68.5, 1e-9);

                    const auto smallSensitivity = academics::evaluateSensitivity(gradebook, 0, 1.0);
                    const auto largeSensitivity = academics::evaluateSensitivity(gradebook, 1, 1.0);
                    EXPECT_NEAR(*smallSensitivity.value().effectiveWeight, 0.07, 1e-9);
                    EXPECT_NEAR(*largeSensitivity.value().effectiveWeight, 0.63, 1e-9);
                    EXPECT_TRUE(*smallSensitivity.value().effectiveWeight
                                < *largeSensitivity.value().effectiveWeight);
                })

CORPUS_SCENARIO(academics_several_majors_in_two_days, "academics",
                "Two major assessments due two days apart plus one minor; all graded; major/minor 70/30.",
                "Several majors share the major group instead of each taking 70%: each equal-sized major has "
                "effective weight 0.35 and their sum is exactly 0.7; current is 89.5.",
                "89.5 with major effective weights 0.35 + 0.35", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::MajorMinor;
                    policy.majorWeight = 0.7;
                    policy.minorWeight = 0.3;
                    academics::GradeEntry first = graded("major-1", 90, 100);
                    first.classification = academics::AssessmentClassification::Major;
                    first.dueAt = utc(2026, 5, 4, 9);
                    academics::GradeEntry second = graded("major-2", 80, 100);
                    second.classification = academics::AssessmentClassification::Major;
                    second.dueAt = utc(2026, 5, 6, 9);
                    academics::GradeEntry minor = graded("minor", 100, 100);
                    minor.classification = academics::AssessmentClassification::Minor;
                    const academics::CourseGradebook gradebook = book(policy, {first, second, minor});

                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 89.5, 1e-9);

                    const auto firstSensitivity = academics::evaluateSensitivity(gradebook, 0, 1.0);
                    const auto secondSensitivity = academics::evaluateSensitivity(gradebook, 1, 1.0);
                    EXPECT_NEAR(*firstSensitivity.value().effectiveWeight, 0.35, 1e-9);
                    EXPECT_NEAR(*secondSensitivity.value().effectiveWeight, 0.35, 1e-9);
                    EXPECT_NEAR(*firstSensitivity.value().effectiveWeight
                                    + *secondSensitivity.value().effectiveWeight,
                                0.7, 1e-12);
                    EXPECT_TRUE(*first.dueAt < *second.dueAt);
                })

// ---------------------------------------------------------------------------
// Categories, points, drops, extra credit, unpopulated categories
// ---------------------------------------------------------------------------

CORPUS_SCENARIO(academics_weighted_categories_nested, "academics",
                "Categories Exams 60 (Midterm 1, Final 1) and Homework 40; Midterm 80, Final 90, Homework 100.",
                "Nested category averages combine bottom-up: Exams = 85, total = 0.6*85 + 0.4*100 = 91.",
                "91.0", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::WeightedCategories;
                    policy.entryAggregation = academics::EntryAggregation::EqualWeight;
                    policy.categories = {category("Exams", 60, {category("Midterm", 1), category("Final", 1)}),
                                         category("Homework", 40)};
                    const academics::CourseGradebook gradebook =
                        book(policy, {graded("midterm", 80, 100, {"Exams", "Midterm"}),
                                      graded("final", 90, 100, {"Exams", "Final"}),
                                      graded("hw", 100, 100, {"Homework"})});
                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 91.0, 1e-9);
                })

CORPUS_SCENARIO(academics_total_points, "academics",
                "Total-points policy with an 80/100 exam and a 40/50 homework.",
                "Each entry contributes its raw points, so the grade is (80+40)/(100+50) = 80%, not the "
                "average of the two percentages (90%).",
                "80.0", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::TotalPoints;
                    const academics::CourseGradebook gradebook =
                        book(policy, {graded("exam", 80, 100), graded("homework", 40, 50)});
                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 80.0, 1e-9);
                    EXPECT_EQ(evaluation.value().gradedCount, std::size_t{2});
                })

CORPUS_SCENARIO(academics_dropped_lowest, "academics",
                "Equal-weight policy with scores 70, 80 and 90 and one global drop.",
                "The worst score is removed: (80+90)/2 = 85; the policy is reported as non-linear because "
                "dropping breaks linearity.",
                "85.0", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::EqualWeight;
                    policy.dropLowestGlobal = 1;
                    const academics::CourseGradebook gradebook =
                        book(policy, {graded("a", 70, 100), graded("b", 80, 100), graded("c", 90, 100)});
                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 85.0, 1e-9);
                    EXPECT_FALSE(academics::isLinearPolicy(policy));

                    // Improving the dropped entry changes nothing.
                    const auto droppedSensitivity = academics::evaluateSensitivity(gradebook, 0, 1.0);
                    EXPECT_TRUE(droppedSensitivity.value().nonlinear);
                    EXPECT_NEAR(droppedSensitivity.value().deltaPercent, 0.0, 1e-9);
                })

CORPUS_SCENARIO(academics_unpopulated_category_ignored, "academics",
                "Weighted categories 50/50 where only the first category has a graded entry (80%).",
                "An unpopulated category under the Ignore policy is removed from the normalisation instead of "
                "becoming a zero: the grade stays 80, not 40.",
                "80.0", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::WeightedCategories;
                    policy.unpopulatedPolicy = academics::UnpopulatedCategoryPolicy::Ignore;
                    policy.categories = {category("Graded", 50), category("Empty", 50)};
                    const academics::CourseGradebook gradebook =
                        book(policy, {graded("a", 80, 100, {"Graded"})});
                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 80.0, 1e-9);
                })

CORPUS_SCENARIO(academics_unpopulated_category_counted_as_zero, "academics",
                "Same gradebook as the ignored-empty case, but the policy explicitly counts an unpopulated "
                "category as zero.",
                "The declared zero is applied: 0.5*80 + 0.5*0 = 40. The difference from the Ignore case is the "
                "policy, never a silent default.",
                "40.0", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::WeightedCategories;
                    policy.unpopulatedPolicy = academics::UnpopulatedCategoryPolicy::CountAsZero;
                    policy.categories = {category("Graded", 50), category("Empty", 50)};
                    const academics::CourseGradebook gradebook =
                        book(policy, {graded("a", 80, 100, {"Graded"})});
                    const auto evaluation = academics::evaluateGradebook(gradebook);
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 40.0, 1e-9);
                })

CORPUS_SCENARIO(academics_extra_credit_never_dropped, "academics",
                "Total-points policy with scores 70/100, 80/100, a 10/10 extra-credit entry and one global drop.",
                "The drop removes the 70, never the extra credit; the extra credit adds 100*10/100 on top of "
                "80, so the grade is 90 and strictly greater than without it.",
                "90.0 = 80 + 100*10/100", {
                    academics::GradingPolicy policy;
                    policy.kind = academics::GradingKind::TotalPoints;
                    policy.dropLowestGlobal = 1;
                    academics::GradeEntry extra = graded("bonus", 10, 10);
                    extra.extraCredit = true;
                    const academics::CourseGradebook withExtra =
                        book(policy, {graded("a", 70, 100), graded("b", 80, 100), extra});
                    const academics::CourseGradebook withoutExtra =
                        book(policy, {graded("a", 70, 100), graded("b", 80, 100)});

                    const auto withExtraEvaluation = academics::evaluateGradebook(withExtra);
                    const auto withoutExtraEvaluation = academics::evaluateGradebook(withoutExtra);
                    EXPECT_TRUE(withExtraEvaluation.hasValue());
                    EXPECT_TRUE(withoutExtraEvaluation.hasValue());
                    EXPECT_NEAR(currentPercent(withoutExtraEvaluation.value()), 80.0, 1e-9);
                    EXPECT_NEAR(currentPercent(withExtraEvaluation.value()), 90.0, 1e-9);
                    EXPECT_TRUE(currentPercent(withExtraEvaluation.value())
                                > currentPercent(withoutExtraEvaluation.value()));
                })

CORPUS_SCENARIO(academics_missing_information_is_not_zero, "academics",
                "Total-points policy with a graded 80/100 and one Missing entry (max 100) whose score is unknown.",
                "Exclude (the default) leaves the grade at 80 and counts the missing entry; CountAsZero is an "
                "explicit decision that yields 40; Project without an expected score leaves it out rather than "
                "inventing a value; missingCount is 1 in every case.",
                "80.0 default, 40.0 when the policy explicitly counts missing as zero", {
                    academics::GradeEntry missing = graded("missing", 0, 100);
                    missing.status = academics::ScoreStatus::Missing;

                    academics::GradingPolicy exclude;
                    exclude.kind = academics::GradingKind::TotalPoints;
                    exclude.missingPolicy = academics::MissingPolicy::Exclude;
                    auto evaluation =
                        academics::evaluateGradebook(book(exclude, {graded("exam", 80, 100), missing}));
                    EXPECT_TRUE(evaluation.hasValue());
                    EXPECT_NEAR(currentPercent(evaluation.value()), 80.0, 1e-9);
                    EXPECT_EQ(evaluation.value().missingCount, std::size_t{1});

                    academics::GradingPolicy zero = exclude;
                    zero.missingPolicy = academics::MissingPolicy::CountAsZero;
                    evaluation = academics::evaluateGradebook(book(zero, {graded("exam", 80, 100), missing}));
                    EXPECT_NEAR(currentPercent(evaluation.value()), 40.0, 1e-9);

                    academics::GradingPolicy project = exclude;
                    project.missingPolicy = academics::MissingPolicy::Project;
                    evaluation =
                        academics::evaluateGradebook(book(project, {graded("exam", 80, 100), missing}));
                    EXPECT_NEAR(currentPercent(evaluation.value()), 80.0, 1e-9);
                    EXPECT_EQ(evaluation.value().missingCount, std::size_t{1});
                })

// ---------------------------------------------------------------------------
// Preparation and topics
// ---------------------------------------------------------------------------

CORPUS_SCENARIO(academics_shared_preparation_topics, "academics",
                "Two assessments share a geometry topic (weights 1 and 2); a third uses an unrelated math "
                "topic; one 60-minute session on geometry with effectiveness 1.0/hour.",
                "Mastery changes once (0.5 -> 0.5 + 0.5(1-e^-1)); both sharing assessments report an impact "
                "proportional to their topic weight (gain/2 and gain), and the unrelated assessment reports "
                "none. Shared preparation is never counted twice on the mastery itself.",
                "gain = 0.5*(1-e^-1) = 0.316060...", {
                    std::vector<academics::Topic> topics{topic("math", 0.8), topic("geometry", 0.5)};
                    academics::Assessment first;
                    first.id = academics::AssessmentId("first");
                    first.topics = {academics::TopicWeight{academics::TopicId("geometry"), core::Weight(1)},
                                    academics::TopicWeight{academics::TopicId("math"), core::Weight(1)}};
                    academics::Assessment second;
                    second.id = academics::AssessmentId("second");
                    second.topics = {academics::TopicWeight{academics::TopicId("geometry"), core::Weight(2)}};
                    academics::Assessment unrelated;
                    unrelated.id = academics::AssessmentId("unrelated");
                    unrelated.topics = {academics::TopicWeight{academics::TopicId("math"), core::Weight(1)}};

                    const academics::PreparationSession session{academics::TopicId("geometry"),
                                                                 core::Duration::fromMinutes(60), 1.0};
                    const auto change = academics::applyPreparationSession(topics, {first, second, unrelated}, session);
                    EXPECT_TRUE(change.hasValue());
                    const double gain = 0.5 * (1.0 - std::exp(-1.0));
                    EXPECT_NEAR(change.value().before, 0.5, 1e-12);
                    EXPECT_NEAR(change.value().after, 0.5 + gain, 1e-12);
                    EXPECT_NEAR(academics::topicMastery(topics, academics::TopicId("geometry")).value_or(-1),
                                0.5 + gain, 1e-12);

                    const academics::AssessmentImpact* firstImpact = findImpact(change.value(), "first");
                    const academics::AssessmentImpact* secondImpact = findImpact(change.value(), "second");
                    EXPECT_TRUE(firstImpact != nullptr);
                    EXPECT_TRUE(secondImpact != nullptr);
                    EXPECT_TRUE(findImpact(change.value(), "unrelated") == nullptr);
                    if (firstImpact != nullptr) {
                        EXPECT_NEAR(firstImpact->percentDelta, gain / 2.0 * 100.0, 1e-9);
                    }
                    if (secondImpact != nullptr) {
                        EXPECT_NEAR(secondImpact->percentDelta, gain * 100.0, 1e-9);
                    }
                })

CORPUS_SCENARIO(academics_high_preparedness_diminishing, "academics",
                "One 60-minute session with effectiveness 0.5/hour applied to a topic at mastery 0.9 and "
                "to the same topic at mastery 0.5; a fully mastered topic scores 100%.",
                "The gain at 0.9 is smaller than at 0.5 (diminishing returns), mastery never exceeds 1, and "
                "a known topic at mastery 1.0 yields exactly 100% of the assessment.",
                "gain(m) = (1-m)(1-e^-0.5): 0.039347 at 0.9, 0.196735 at 0.5", {
                    const auto gainAt = [](double mastery) {
                        std::vector<academics::Topic> topics{topic("t", mastery)};
                        const auto change = academics::applyPreparationSession(
                            topics, {}, academics::PreparationSession{academics::TopicId("t"),
                                                                      core::Duration::fromMinutes(60), 0.5});
                        return change.hasValue() ? change.value().after - change.value().before : -1.0;
                    };
                    const double high = gainAt(0.9);
                    const double middle = gainAt(0.5);
                    EXPECT_NEAR(high, 0.1 * (1.0 - std::exp(-0.5)), 1e-12);
                    EXPECT_NEAR(middle, 0.5 * (1.0 - std::exp(-0.5)), 1e-12);
                    EXPECT_TRUE(high < middle);

                    const std::vector<academics::Topic> mastered{topic("t", 1.0)};
                    academics::Assessment assessment;
                    assessment.topics = {academics::TopicWeight{academics::TopicId("t"), core::Weight(1)}};
                    const auto percent = academics::assessmentPercentFromTopics(assessment, mastered);
                    EXPECT_TRUE(percent.hasValue());
                    EXPECT_NEAR(percent.value(), 100.0, 1e-9);
                })

CORPUS_SCENARIO(academics_diminishing_returns_curve, "academics",
                "A diminishing-returns preparation curve with base 0, maximum 1 and time constant 60 minutes.",
                "The score is monotone non-decreasing, equals 1-e^-1 at the time constant, and the average "
                "marginal benefit at 10 minutes is strictly greater than at 100 minutes.",
                "score(60) = 1-e^-1 = 0.632121...", {
                    academics::PreparationCurve curve;
                    curve.kind = academics::CurveKind::DiminishingReturns;
                    curve.baseScore = 0.0;
                    curve.maxScore = 1.0;
                    curve.diminishingTauMinutes = 60;
                    EXPECT_NEAR(academics::scoreAt(curve, 60), 1.0 - std::exp(-1.0), 1e-12);
                    EXPECT_NEAR(academics::scoreAt(curve, 0), 0.0, 1e-12);
                    EXPECT_TRUE(academics::marginalBenefit(curve, 10, 10)
                                > academics::marginalBenefit(curve, 100, 10));
                    EXPECT_TRUE(academics::isMonotoneNonDecreasing(curve, 300, 5));
                })

CORPUS_SCENARIO(academics_threshold_preparation, "academics",
                "A threshold curve with base 0.1, maximum 1, 120 minutes to max, threshold at 60 minutes, "
                "pre-threshold 0.4 and post-threshold 0.7.",
                "The jump is visible: score(60) is 0.7 while just below it the score is at most 0.4; the "
                "interval containing the jump has a higher average benefit than the interval after it; "
                "the curve validates and is monotone.",
                "score(30)=0.25, score(60)=0.7, score(90)=0.85", {
                    academics::PreparationCurve curve;
                    curve.kind = academics::CurveKind::Threshold;
                    curve.baseScore = 0.1;
                    curve.maxScore = 1.0;
                    curve.minutesToMax = 120;
                    curve.thresholdMinutes = 60;
                    curve.thresholdPreScore = 0.4;
                    curve.thresholdPostScore = 0.7;
                    EXPECT_NEAR(academics::scoreAt(curve, 30), 0.25, 1e-12);
                    EXPECT_NEAR(academics::scoreAt(curve, 60), 0.7, 1e-12);
                    EXPECT_NEAR(academics::scoreAt(curve, 90), 0.85, 1e-12);
                    EXPECT_TRUE(academics::validateCurve(curve).ok());
                    EXPECT_TRUE(academics::isMonotoneNonDecreasing(curve, 120, 1));
                    EXPECT_TRUE(academics::marginalBenefit(curve, 50, 20)
                                > academics::marginalBenefit(curve, 70, 20));
                })

// ---------------------------------------------------------------------------
// Recovery
// ---------------------------------------------------------------------------

CORPUS_SCENARIO(academics_no_recovery, "academics",
                "A None recovery policy with an original 80 and a later 90 attempt.",
                "No retake is counted: the effective grade stays 80 and exactly the original attempt is "
                "counted, never both.",
                "80.0 counting one attempt", {
                    const auto outcome =
                        academics::evaluateRecovery(recoveryPolicy(academics::RecoveryKind::None),
                                                    {attempt(80, 0), attempt(90, 10)});
                    EXPECT_TRUE(outcome.hasValue());
                    EXPECT_NEAR(effectivePercent(outcome), 80.0, 1e-9);
                    EXPECT_EQ(outcome.value().countedAttempts.size(), std::size_t{1});
                    EXPECT_EQ(outcome.value().countedAttempts.front(), std::size_t{0});
                })

CORPUS_SCENARIO(academics_full_retake, "academics",
                "A FullRetake policy with attempts 80 then 90.",
                "The retake replaces the original: effective grade 90, and only the retake is counted so no "
                "attempt contributes twice.",
                "90.0 counting one attempt", {
                    const auto outcome =
                        academics::evaluateRecovery(recoveryPolicy(academics::RecoveryKind::FullRetake),
                                                    {attempt(80, 0), attempt(90, 10)});
                    EXPECT_TRUE(outcome.hasValue());
                    EXPECT_NEAR(effectivePercent(outcome), 90.0, 1e-9);
                    EXPECT_EQ(outcome.value().countedAttempts.size(), std::size_t{1});
                    EXPECT_EQ(outcome.value().countedAttempts.front(), std::size_t{1});
                })

CORPUS_SCENARIO(academics_capped_retake, "academics",
                "A Capped policy with a declared cap of 85 and attempts 95 then 80.",
                "The best attempt is bounded by the cap (85, capApplied true); a capped policy without a cap is "
                "rejected instead of silently uncapping.",
                "85.0 with capApplied", {
                    academics::RecoveryPolicy capped = recoveryPolicy(academics::RecoveryKind::Capped);
                    capped.capPercent = 85;
                    const auto outcome = academics::evaluateRecovery(capped, {attempt(95, 0), attempt(80, 10)});
                    EXPECT_TRUE(outcome.hasValue());
                    EXPECT_NEAR(effectivePercent(outcome), 85.0, 1e-9);
                    EXPECT_TRUE(outcome.value().capApplied);

                    capped.capPercent.reset();
                    const auto rejected = academics::evaluateRecovery(capped, {attempt(95, 0)});
                    EXPECT_FALSE(rejected.hasValue());
                    EXPECT_EQ(rejected.error().code, core::ErrorCode::InvalidArgument);
                })

CORPUS_SCENARIO(academics_conditional_retake, "academics",
                "A Conditional policy with attempts 80 then 70, and the same policy with 80 then 90.",
                "A conditional retake only replaces the original when it is better: a worse retake keeps 80, "
                "a better one gives 90. The grade is never lowered by a retake.",
                "80.0 for the worse retake, 90.0 for the better one", {
                    const auto worse =
                        academics::evaluateRecovery(recoveryPolicy(academics::RecoveryKind::Conditional),
                                                    {attempt(80, 0), attempt(70, 10)});
                    EXPECT_TRUE(worse.hasValue());
                    EXPECT_NEAR(effectivePercent(worse), 80.0, 1e-9);

                    const auto better =
                        academics::evaluateRecovery(recoveryPolicy(academics::RecoveryKind::Conditional),
                                                    {attempt(80, 0), attempt(90, 10)});
                    EXPECT_TRUE(better.hasValue());
                    EXPECT_NEAR(effectivePercent(better), 90.0, 1e-9);
                    EXPECT_TRUE(effectivePercent(better) >= effectivePercent(worse));
                })
