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

} // namespace equilorien::academics
