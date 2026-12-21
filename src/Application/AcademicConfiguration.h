#pragma once

#include "Application/AcademicPlanner.h"
#include "Core/Result.h"
#include "Core/Time.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::application {

// ---------------------------------------------------------------------------
// Course goals (PLAN section 17)
// ---------------------------------------------------------------------------

// A target grade is not a guarantee. The mode records how the goal is used:
// Target optimizes toward it, Minimum is a floor that protects it, and
// Lexicographic is satisfied before any other objective is considered.
enum class CourseGoalMode { Target, Minimum, Lexicographic };

[[nodiscard]] const char* toString(CourseGoalMode mode) noexcept;
[[nodiscard]] CourseGoalMode courseGoalModeFromString(std::string_view text) noexcept;

struct CourseGoal {
    std::string courseId;
    double targetPercent{90.0};
    double minimumPercent{0.0};
    CourseGoalMode mode{CourseGoalMode::Target};
    double importance{1.0};
};

// Stable single-line encoding for the preference store.
[[nodiscard]] std::string encodeCourseGoal(const CourseGoal& goal);
[[nodiscard]] core::Result<CourseGoal> decodeCourseGoal(std::string_view text);

// Applies stored goals to a request. `courseOfAssessment` maps an assessment id
// to its course id; assessments without a goal keep their existing values.
void applyCourseGoals(PreparationRequest& request, const std::vector<CourseGoal>& goals,
                      const std::map<std::string, std::string>& courseOfAssessment);

// ---------------------------------------------------------------------------
// Topic mastery and shared preparation (PLAN section 21)
// ---------------------------------------------------------------------------

struct TopicMasteryObservation {
    std::string courseId;
    std::string topic;
    double mastery{0.0};
    // ISO date of the observation, kept so older estimates stay recognizable.
    std::string observedAt;
};

[[nodiscard]] std::string encodeTopicMastery(const TopicMasteryObservation& observation);
[[nodiscard]] core::Result<TopicMasteryObservation> decodeTopicMastery(std::string_view text);

struct SharedTopic {
    std::string topic;
    std::vector<std::string> courseIds;
    // Lowest mastery across the courses sharing the topic: the topic is only as
    // strong as its weakest use.
    double lowestMastery{0.0};
};

[[nodiscard]] std::vector<SharedTopic> groupSharedTopics(
    const std::vector<TopicMasteryObservation>& observations);

// ---------------------------------------------------------------------------
// Preparation spacing (PLAN section 22)
// ---------------------------------------------------------------------------

struct SpacingPreference {
    double minimumSessionMinutes{25.0};
    double maximumSessionMinutes{50.0};
    double minimumGapMinutes{10.0};
    int maximumSessionsPerDay{2};
};

struct PreparationBlock {
    int dayIndex{0};
    double minutes{0.0};
    // Minutes already placed earlier on the same day, used to enforce the gap.
    double startsAfterMinutes{0.0};
};

// Splits a total preparation demand into spaced blocks. Six 10-minute sessions
// are never assumed equivalent to one 60-minute session: the preference says
// how the time may be split, and the remainder spills to the next day when the
// day's session limit is reached.
[[nodiscard]] std::vector<PreparationBlock> distributePreparation(core::Duration total,
                                                                  const SpacingPreference& preference,
                                                                  int daysAvailable);

// ---------------------------------------------------------------------------
// Preference elicitation (PLAN section 43)
// ---------------------------------------------------------------------------

enum class PreferenceKind { PairwiseChoice, MinimumAcceptableOutcome, ProtectedAllocation };

[[nodiscard]] const char* toString(PreferenceKind kind) noexcept;

struct PreferenceStatement {
    PreferenceKind kind{PreferenceKind::PairwiseChoice};
    // Pairwise choice: the two concrete plans and which one was preferred.
    std::string leftOption;
    std::string rightOption;
    std::string chosenOption;
    // Minimum acceptable outcome and protected allocation: what it concerns.
    std::string subject;
    double value{0.0};
    // permanent, term, week, tonight, project, run
    std::string scope{"permanent"};
};

[[nodiscard]] std::string encodePreference(const PreferenceStatement& statement);
[[nodiscard]] core::Result<PreferenceStatement> decodePreference(std::string_view text);

// A consequential preference question: two concrete options and what actually
// differs between them. No question is generated when the options differ on
// nothing.
struct PairwiseQuestion {
    std::string leftOption;
    std::string rightOption;
    std::string consequence;
};

[[nodiscard]] std::vector<PairwiseQuestion> generatePairwiseQuestions(
    const std::vector<std::string>& options, const std::vector<std::string>& consequences);

// Applies protected allocations (a hard floor for one assessment) and minimum
// acceptable outcomes (a protected target) to an allocation request. Pairwise
// choices do not change the formulation on their own; they are returned by
// preferredObjective() so the caller can select the matching objective.
void applyPreferences(PreparationRequest& request, const std::vector<PreferenceStatement>& preferences);

// Maps a recorded pairwise choice between objective plans to the objective the
// user preferred, or nullopt when the choice is unknown or indifferent.
[[nodiscard]] std::vector<PairwiseQuestion> preferenceQuestionsForObjectives();

} // namespace equilorien::application
