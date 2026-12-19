#include "Academics/Topics.h"

#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace equilorien::academics {
namespace {

core::Error topicError(core::ErrorCode code, std::string message)
{
    return core::makeError(code, std::move(message), "topics");
}

bool hasCycleFrom(const TopicId& current, const std::unordered_map<std::string, std::vector<TopicId>>& prerequisites,
                  std::unordered_set<std::string>& visiting, std::unordered_set<std::string>& done)
{
    const std::string key = current.value();
    if (done.count(key) != 0) {
        return false;
    }
    if (visiting.count(key) != 0) {
        return true;
    }
    visiting.insert(key);
    const auto found = prerequisites.find(key);
    if (found != prerequisites.end()) {
        for (const TopicId& prerequisite : found->second) {
            if (hasCycleFrom(prerequisite, prerequisites, visiting, done)) {
                return true;
            }
        }
    }
    visiting.erase(key);
    done.insert(key);
    return false;
}

} // namespace

const Topic* findTopic(const std::vector<Topic>& topics, const TopicId& id)
{
    for (const Topic& topic : topics) {
        if (topic.id == id) {
            return &topic;
        }
    }
    return nullptr;
}

std::optional<double> topicMastery(const std::vector<Topic>& topics, const TopicId& id)
{
    const Topic* topic = findTopic(topics, id);
    if (topic == nullptr || !topic->mastery.hasValue()) {
        return std::nullopt;
    }
    return topic->mastery.value();
}

core::Status validateTopics(const std::vector<Topic>& topics)
{
    std::unordered_set<std::string> ids;
    for (const Topic& topic : topics) {
        if (!ids.insert(topic.id.value()).second) {
            return topicError(core::ErrorCode::Conflict, "duplicate topic id '" + topic.id.value() + "'");
        }
        if (topic.mastery.hasValue() && (topic.mastery.value() < 0.0 || topic.mastery.value() > 1.0)) {
            return topicError(core::ErrorCode::Validation, "topic mastery must be within 0..1");
        }
    }
    std::unordered_map<std::string, std::vector<TopicId>> prerequisites;
    for (const Topic& topic : topics) {
        for (const TopicId& prerequisite : topic.prerequisites) {
            if (ids.count(prerequisite.value()) == 0) {
                return topicError(core::ErrorCode::NotFound, "unknown prerequisite '" + prerequisite.value()
                                                                 + "' of topic '" + topic.id.value() + "'");
            }
        }
        prerequisites.emplace(topic.id.value(), topic.prerequisites);
    }
    std::unordered_set<std::string> visiting;
    std::unordered_set<std::string> done;
    for (const Topic& topic : topics) {
        if (hasCycleFrom(topic.id, prerequisites, visiting, done)) {
            return topicError(core::ErrorCode::Validation, "prerequisite cycle involving topic '"
                                                               + topic.id.value() + "'");
        }
    }
    return {};
}

core::Result<double> assessmentPercentFromTopics(const Assessment& assessment, const std::vector<Topic>& topics)
{
    double weightSum = 0.0;
    double masterySum = 0.0;
    for (const TopicWeight& topicWeight : assessment.topics) {
        const std::optional<double> mastery = topicMastery(topics, topicWeight.topic);
        if (!mastery.has_value()) {
            return topicError(core::ErrorCode::NotFound,
                              "mastery of topic '" + topicWeight.topic.value() + "' is unknown");
        }
        const double weight = topicWeight.weight.value();
        if (weight < 0.0) {
            return topicError(core::ErrorCode::Validation, "topic weight must not be negative");
        }
        weightSum += weight;
        masterySum += weight * *mastery;
    }
    if (weightSum <= 0.0) {
        return topicError(core::ErrorCode::InvalidArgument, "assessment has no positively weighted topics");
    }
    return masterySum / weightSum * 100.0;
}

core::Result<TopicMasteryChange> applyPreparationSession(std::vector<Topic>& topics,
                                                          const std::vector<Assessment>& assessments,
                                                          const PreparationSession& session)
{
    Topic* target = nullptr;
    for (Topic& topic : topics) {
        if (topic.id == session.topic) {
            target = &topic;
            break;
        }
    }
    if (target == nullptr) {
        return topicError(core::ErrorCode::NotFound, "unknown topic '" + session.topic.value() + "'");
    }
    if (!target->mastery.hasValue()) {
        return topicError(core::ErrorCode::InvalidArgument,
                          "cannot update an unknown mastery; provide an initial mastery estimate");
    }
    if (session.duration.isNegative()) {
        return topicError(core::ErrorCode::InvalidArgument, "preparation duration must not be negative");
    }
    if (session.effectivenessPerHour < 0.0) {
        return topicError(core::ErrorCode::InvalidArgument, "effectiveness must not be negative");
    }

    const double before = target->mastery.value();
    const double hours = session.duration.minutes() / 60.0;
    const double gain = (1.0 - before) * (1.0 - std::exp(-session.effectivenessPerHour * hours));
    const double after = before + gain;
    target->mastery = core::Metric<double>::estimated(after, target->mastery.provenance());

    TopicMasteryChange change;
    change.topic = session.topic;
    change.before = before;
    change.after = after;

    for (const Assessment& assessment : assessments) {
        double weightSum = 0.0;
        double weightOfTarget = 0.0;
        for (const TopicWeight& topicWeight : assessment.topics) {
            if (!topicMastery(topics, topicWeight.topic).has_value()) {
                continue;
            }
            weightSum += topicWeight.weight.value();
            if (topicWeight.topic == session.topic) {
                weightOfTarget += topicWeight.weight.value();
            }
        }
        if (weightSum <= 0.0 || weightOfTarget <= 0.0) {
            continue;
        }
        change.assessmentImpacts.push_back(
            AssessmentImpact{assessment.id, gain / weightSum * weightOfTarget * 100.0});
    }
    return change;
}

} // namespace equilorien::academics
