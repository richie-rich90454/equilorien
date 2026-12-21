#include "Application/AcademicConfiguration.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <sstream>

namespace equilorien::application {

namespace {

constexpr char kFieldSeparator = ';';
constexpr char kEscape = '\\';

std::string escape(std::string_view text)
{
    std::string result;
    result.reserve(text.size());
    for (const char c : text) {
        if (c == kFieldSeparator || c == kEscape) {
            result.push_back(kEscape);
        }
        result.push_back(c);
    }
    return result;
}

std::vector<std::string> splitFields(std::string_view text)
{
    std::vector<std::string> fields;
    std::string current;
    bool escaped = false;
    for (const char c : text) {
        if (escaped) {
            current.push_back(c);
            escaped = false;
        } else if (c == kEscape) {
            escaped = true;
        } else if (c == kFieldSeparator) {
            fields.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    fields.push_back(current);
    return fields;
}

std::optional<double> parseDouble(const std::string& text)
{
    if (text.empty()) {
        return std::nullopt;
    }
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

double clamp01(double value) { return std::clamp(value, 0.0, 1.0); }

} // namespace

const char* toString(CourseGoalMode mode) noexcept
{
    switch (mode) {
    case CourseGoalMode::Target: return "target";
    case CourseGoalMode::Minimum: return "minimum";
    case CourseGoalMode::Lexicographic: return "lexicographic";
    }
    return "target";
}

CourseGoalMode courseGoalModeFromString(std::string_view text) noexcept
{
    if (text == "minimum") {
        return CourseGoalMode::Minimum;
    }
    if (text == "lexicographic") {
        return CourseGoalMode::Lexicographic;
    }
    return CourseGoalMode::Target;
}

std::string encodeCourseGoal(const CourseGoal& goal)
{
    std::ostringstream stream;
    stream << escape(goal.courseId) << kFieldSeparator << "target=" << goal.targetPercent << kFieldSeparator
           << "minimum=" << goal.minimumPercent << kFieldSeparator << "mode=" << toString(goal.mode)
           << kFieldSeparator << "importance=" << goal.importance;
    return stream.str();
}

core::Result<CourseGoal> decodeCourseGoal(std::string_view text)
{
    const std::vector<std::string> fields = splitFields(text);
    if (fields.empty() || fields.front().empty()) {
        return core::makeError(core::ErrorCode::Validation, "a course goal needs a course id");
    }
    CourseGoal goal;
    goal.courseId = fields.front();
    for (std::size_t index = 1; index < fields.size(); ++index) {
        const std::string& field = fields[index];
        const std::size_t equals = field.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string key = field.substr(0, equals);
        const std::string value = field.substr(equals + 1);
        if (key == "target") {
            if (const auto parsed = parseDouble(value)) {
                goal.targetPercent = *parsed;
            }
        } else if (key == "minimum") {
            if (const auto parsed = parseDouble(value)) {
                goal.minimumPercent = *parsed;
            }
        } else if (key == "mode") {
            goal.mode = courseGoalModeFromString(value);
        } else if (key == "importance") {
            if (const auto parsed = parseDouble(value)) {
                goal.importance = *parsed;
            }
        }
    }
    return goal;
}

void applyCourseGoals(PreparationRequest& request, const std::vector<CourseGoal>& goals,
                      const std::map<std::string, std::string>& courseOfAssessment)
{
    for (auto& assessment : request.assessments) {
        const auto course = courseOfAssessment.find(assessment.id);
        if (course == courseOfAssessment.end()) {
            continue;
        }
        const auto goal = std::find_if(goals.begin(), goals.end(), [&course](const CourseGoal& candidate) {
            return candidate.courseId == course->second;
        });
        if (goal == goals.end()) {
            continue;
        }
        if (!assessment.targetGradeFraction.has_value()) {
            assessment.targetGradeFraction = clamp01(goal->targetPercent / 100.0);
        }
        assessment.importance = clamp01(goal->importance);
        if (goal->mode == CourseGoalMode::Minimum && !assessment.minimumGradeFraction.has_value()) {
            assessment.minimumGradeFraction = clamp01(goal->minimumPercent / 100.0);
        } else if (goal->mode == CourseGoalMode::Lexicographic &&
                   !assessment.minimumGradeFraction.has_value()) {
            // A lexicographic goal is satisfied before anything else by making
            // its target a floor, then optimizing the rest.
            assessment.minimumGradeFraction = clamp01(goal->targetPercent / 100.0);
        }
    }
}

std::string encodeTopicMastery(const TopicMasteryObservation& observation)
{
    std::ostringstream stream;
    stream << escape(observation.courseId) << kFieldSeparator << escape(observation.topic) << kFieldSeparator
           << observation.mastery << kFieldSeparator << escape(observation.observedAt);
    return stream.str();
}

core::Result<TopicMasteryObservation> decodeTopicMastery(std::string_view text)
{
    const std::vector<std::string> fields = splitFields(text);
    if (fields.size() < 3 || fields[0].empty() || fields[1].empty()) {
        return core::makeError(core::ErrorCode::Validation, "a topic mastery record needs a course, a topic and a value");
    }
    TopicMasteryObservation observation;
    observation.courseId = fields[0];
    observation.topic = fields[1];
    const auto mastery = parseDouble(fields[2]);
    if (!mastery) {
        return core::makeError(core::ErrorCode::Validation, "the topic mastery value is not a number");
    }
    observation.mastery = clamp01(*mastery);
    observation.observedAt = fields.size() > 3 ? fields[3] : std::string();
    return observation;
}

std::vector<SharedTopic> groupSharedTopics(const std::vector<TopicMasteryObservation>& observations)
{
    std::map<std::string, SharedTopic> grouped;
    for (const auto& observation : observations) {
        SharedTopic& topic = grouped[observation.topic];
        topic.topic = observation.topic;
        if (topic.courseIds.empty()) {
            topic.lowestMastery = observation.mastery;
        } else {
            topic.lowestMastery = std::min(topic.lowestMastery, observation.mastery);
        }
        if (std::find(topic.courseIds.begin(), topic.courseIds.end(), observation.courseId) ==
            topic.courseIds.end()) {
            topic.courseIds.push_back(observation.courseId);
        }
    }
    std::vector<SharedTopic> result;
    for (auto& [name, topic] : grouped) {
        std::sort(topic.courseIds.begin(), topic.courseIds.end());
        result.push_back(std::move(topic));
    }
    return result;
}

std::vector<PreparationBlock> distributePreparation(core::Duration total, const SpacingPreference& preference,
                                                    int daysAvailable)
{
    std::vector<PreparationBlock> blocks;
    if (total.isNegative() || total.isZero() || daysAvailable <= 0) {
        return blocks;
    }
    const double minimum = std::max(1.0, preference.minimumSessionMinutes);
    const double maximum = std::max(minimum, preference.maximumSessionMinutes);
    const int perDay = std::max(1, preference.maximumSessionsPerDay);

    double remaining = total.minutes();
    for (int day = 0; day < daysAvailable && remaining > 1e-9; ++day) {
        double startsAfter = 0.0;
        for (int session = 0; session < perDay && remaining > 1e-9; ++session) {
            double minutes = std::min(maximum, remaining);
            // A leftover shorter than the minimum is merged into the last block
            // of the day instead of creating a fragment nobody asked for.
            if (minutes < minimum) {
                if (!blocks.empty() && blocks.back().dayIndex == day) {
                    blocks.back().minutes += minutes;
                    remaining = 0.0;
                    break;
                }
                minutes = std::min(minimum, remaining);
            }
            blocks.push_back(PreparationBlock{day, minutes, startsAfter});
            startsAfter += minutes + std::max(0.0, preference.minimumGapMinutes);
            remaining -= minutes;
        }
    }
    return blocks;
}

const char* toString(PreferenceKind kind) noexcept
{
    switch (kind) {
    case PreferenceKind::PairwiseChoice: return "pairwise";
    case PreferenceKind::MinimumAcceptableOutcome: return "minimum";
    case PreferenceKind::ProtectedAllocation: return "protected";
    }
    return "pairwise";
}

namespace {

PreferenceKind preferenceKindFromString(const std::string& text)
{
    if (text == "minimum") {
        return PreferenceKind::MinimumAcceptableOutcome;
    }
    if (text == "protected") {
        return PreferenceKind::ProtectedAllocation;
    }
    return PreferenceKind::PairwiseChoice;
}

} // namespace

std::string encodePreference(const PreferenceStatement& statement)
{
    std::ostringstream stream;
    stream << toString(statement.kind) << kFieldSeparator << escape(statement.leftOption) << kFieldSeparator
           << escape(statement.rightOption) << kFieldSeparator << escape(statement.chosenOption)
           << kFieldSeparator << escape(statement.subject) << kFieldSeparator << statement.value
           << kFieldSeparator << escape(statement.scope);
    return stream.str();
}

core::Result<PreferenceStatement> decodePreference(std::string_view text)
{
    const std::vector<std::string> fields = splitFields(text);
    if (fields.size() < 7) {
        return core::makeError(core::ErrorCode::Validation, "a preference record is incomplete");
    }
    PreferenceStatement statement;
    statement.kind = preferenceKindFromString(fields[0]);
    statement.leftOption = fields[1];
    statement.rightOption = fields[2];
    statement.chosenOption = fields[3];
    statement.subject = fields[4];
    statement.value = parseDouble(fields[5]).value_or(0.0);
    statement.scope = fields[6];
    return statement;
}

std::vector<PairwiseQuestion> generatePairwiseQuestions(const std::vector<std::string>& options,
                                                        const std::vector<std::string>& consequences)
{
    std::vector<PairwiseQuestion> questions;
    if (options.size() < 2) {
        return questions;
    }
    for (std::size_t index = 0; index + 1 < options.size(); ++index) {
        PairwiseQuestion question;
        question.leftOption = options[index];
        question.rightOption = options[index + 1];
        if (index < consequences.size()) {
            question.consequence = consequences[index];
        }
        if (!question.consequence.empty() || question.leftOption != question.rightOption) {
            questions.push_back(std::move(question));
        }
    }
    return questions;
}

void applyPreferences(PreparationRequest& request, const std::vector<PreferenceStatement>& preferences)
{
    for (const auto& statement : preferences) {
        const auto assessment = std::find_if(request.assessments.begin(), request.assessments.end(),
                                             [&statement](const PreparationAssessment& candidate) {
                                                 return candidate.id == statement.subject;
                                             });
        if (assessment == request.assessments.end()) {
            continue;
        }
        if (statement.kind == PreferenceKind::ProtectedAllocation) {
            const core::Duration protectedTime = core::Duration::fromMinutes(std::max(0.0, statement.value));
            if (protectedTime > assessment->protectedPreparation) {
                assessment->protectedPreparation = protectedTime;
            }
        } else if (statement.kind == PreferenceKind::MinimumAcceptableOutcome) {
            assessment->minimumGradeFraction = clamp01(statement.value);
        }
    }
}

std::vector<PairwiseQuestion> preferenceQuestionsForObjectives()
{
    std::vector<std::string> options;
    for (const PreparationObjective objective : allPreparationObjectives()) {
        options.push_back(toString(objective));
    }
    std::vector<std::string> consequences;
    consequences.push_back("One protects the weakest course; the other maximizes the expected sum.");
    consequences.push_back("One protects grade thresholds; the other minimizes expected shortfall.");
    consequences.push_back("One prepares for what cannot be redone; the other avoids depending on a retake.");
    return generatePairwiseQuestions(options, consequences);
}

} // namespace equilorien::application
