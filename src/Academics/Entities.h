#pragma once

#include "Academics/Recovery.h"
#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

using CourseId = core::StrongId<struct CourseTag>;
using AcademicTermId = core::StrongId<struct AcademicTermTag>;
using AssessmentId = core::StrongId<struct AssessmentTag>;
using TopicId = core::StrongId<struct TopicTag>;

// A teaching period. Dates are optional because a term may be known only by
// name when it is first created.
struct AcademicTerm {
    AcademicTermId id;
    std::string name;
    std::optional<core::LocalDate> starts;
    std::optional<core::LocalDate> ends;

    [[nodiscard]] bool contains(core::LocalDate date) const;
};

struct Course {
    CourseId id;
    AcademicTermId termId;
    std::string code;
    std::string title;
    core::Metric<double> creditHours;
};

// What an assessment is, independent of how it is graded.
enum class AssessmentKind {
    Homework,
    Quiz,
    Exam,
    Midterm,
    Final,
    Project,
    Paper,
    Presentation,
    Participation,
    Lab,
    Reading,
    StandardCheck,
    ExtraCredit,
    Other
};

// How much an assessment counts. The grading policy decides how these map to
// weights; the classification is a property of the assessment itself.
enum class AssessmentClassification {
    Major,
    Minor,
    Formative,
    Summative,
    Participation,
    Diagnostic
};

// A topic contributes to an assessment with a relative weight.
struct TopicWeight {
    TopicId topic;
    core::Weight weight;
};

// Three declared values, each with its own availability. They are not a
// probability distribution.
struct UncertaintyRange {
    core::Metric<double> low;
    core::Metric<double> typical;
    core::Metric<double> high;
};

// Everything the specification lists as assessment input. Only identity,
// course and title are mandatory; the rest is enriched over time and keeps
// its provenance or its unknown state.
struct Assessment {
    AssessmentId id;
    CourseId courseId;
    std::string title;

    AssessmentClassification classification{AssessmentClassification::Major};
    AssessmentKind kind{AssessmentKind::Other};
    std::string category;

    std::optional<core::Instant> availableFrom;
    std::optional<core::Instant> dueAt;
    core::Duration duration;

    core::Metric<double> maxScore;
    core::Metric<core::Weight> weight;
    core::Metric<core::Percentage> preparedness;
    core::Metric<double> expectedPercent;
    core::Metric<double> targetPercent;
    core::Metric<double> attainableCeilingPercent;
    core::Metric<core::Duration> estimatedPreparation;
    core::Duration remainingPreparation;
    core::Duration minimumViablePreparation;
    core::Metric<core::Ordinal> easeOfImprovement;
    core::Metric<core::Ordinal> difficulty;

    std::vector<TopicWeight> topics;
    // Cached aggregate of per-topic mastery. Per-topic values live in Topic.
    core::Metric<double> topicMastery;

    std::optional<RecoveryPolicy> retake;
    core::Metric<core::Duration> recoveryCost;
    std::vector<core::Interval> alternativeWindows;
    UncertaintyRange uncertainty;

    bool extraCredit{false};

    std::optional<core::Instant> submittedAt;
    std::optional<double> recordedScore;
    std::optional<core::Instant> scoredAt;

    [[nodiscard]] bool isDue(core::Instant now) const;
    [[nodiscard]] bool isOverdue(core::Instant now) const;
    [[nodiscard]] std::optional<double> recordedPercent() const;
    [[nodiscard]] bool isExtraCredit() const { return extraCredit || kind == AssessmentKind::ExtraCredit; }
};

} // namespace equilorien::academics
