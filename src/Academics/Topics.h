#pragma once

#include "Academics/Entities.h"
#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <utility>
#include <vector>

namespace equilorien::academics {

// A knowledge or skill area. Mastery is a fraction in 0..1 and keeps its
// availability: an unknown mastery is not zero.
struct Topic {
    TopicId id;
    std::string name;
    core::Metric<double> mastery;
    std::vector<TopicId> prerequisites;
};

[[nodiscard]] const Topic* findTopic(const std::vector<Topic>& topics, const TopicId& id);
[[nodiscard]] std::optional<double> topicMastery(const std::vector<Topic>& topics, const TopicId& id);

// Rejects duplicate ids, unknown prerequisites and prerequisite cycles.
[[nodiscard]] core::Status validateTopics(const std::vector<Topic>& topics);

// Weighted topic mastery as a percentage of the assessment's maximum.
// Fails when a referenced topic or its mastery is unknown.
[[nodiscard]] core::Result<double> assessmentPercentFromTopics(const Assessment& assessment,
                                                               const std::vector<Topic>& topics);

struct PreparationSession {
    TopicId topic;
    core::Duration duration;
    // Mastery gained per hour, applied with diminishing returns.
    double effectivenessPerHour{0.5};
};

struct AssessmentImpact {
    AssessmentId assessment;
    double percentDelta{0.0};
};

// The result of studying one topic: the mastery change plus how it moves every
// assessment that uses the topic.
struct TopicMasteryChange {
    TopicId topic;
    double before{0.0};
    double after{0.0};
    std::vector<AssessmentImpact> assessmentImpacts;
};

// Updates the topic's mastery in place and reports the effect on all supplied
// assessments. Deterministic: the same session on the same state gives the
// same result.
[[nodiscard]] core::Result<TopicMasteryChange> applyPreparationSession(std::vector<Topic>& topics,
                                                                       const std::vector<Assessment>& assessments,
                                                                       const PreparationSession& session);

// A topic shared by several assessments. The mastery state is one investment
// that every listed assessment evaluates, so overlapping preparation is never
// counted as separate duplicated investments (PLAN 21).
struct SharedTopicGroup {
    TopicId topic;
    std::vector<AssessmentId> assessmentIds;
    // Sum of the assessments' topic weights; a relative measure of how much
    // the group matters, not a probability.
    double totalWeight{0.0};
};

[[nodiscard]] std::vector<SharedTopicGroup> sharedTopicGroups(const std::vector<Assessment>& assessments);

// The result of studying one shared topic: mastery changes once, and every
// assessment that references the topic reports its own score change.
struct SharedPreparationBenefit {
    TopicId topic;
    double masteryBefore{0.0};
    double masteryAfter{0.0};
    // Sum of the per-assessment percent changes; each assessment contributes
    // only its own score model's evaluation of the same mastery state.
    double totalPercentGain{0.0};
    std::vector<AssessmentImpact> impacts;
};

// Applies one preparation session to the shared mastery state and evaluates
// every assessment that references the topic through its own score model.
// Assessments whose topic mastery is unknown are skipped, never scored as
// zero.
[[nodiscard]] core::Result<SharedPreparationBenefit> sharedPreparationBenefit(
    std::vector<Topic>& topics, const std::vector<Assessment>& assessments, const PreparationSession& session);

} // namespace equilorien::academics
