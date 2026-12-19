#include "Academics/Entities.h"

#include "TestHarness.h"

#include <chrono>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

core::Instant at(int seconds) { return core::Instant(std::chrono::seconds(seconds)); }

} // namespace

TEST(academicTermContainment)
{
    AcademicTerm term;
    term.id = AcademicTermId("fall");
    term.name = "Fall 2026";
    term.starts = core::LocalDate{2026, 9, 1};
    term.ends = core::LocalDate{2026, 12, 20};
    EXPECT_TRUE(term.contains(core::LocalDate{2026, 9, 1}));
    EXPECT_TRUE(term.contains(core::LocalDate{2026, 10, 15}));
    EXPECT_TRUE(term.contains(core::LocalDate{2026, 12, 20}));
    EXPECT_FALSE(term.contains(core::LocalDate{2026, 8, 31}));
    EXPECT_FALSE(term.contains(core::LocalDate{2026, 12, 21}));

    AcademicTerm openTerm;
    openTerm.starts = core::LocalDate{2026, 9, 1};
    EXPECT_TRUE(openTerm.contains(core::LocalDate{2030, 1, 1}));

    AcademicTerm emptyTerm;
    EXPECT_FALSE(emptyTerm.contains(core::LocalDate{2026, 9, 1}));
}

TEST(assessmentCarriesEveryDeclaredInput)
{
    Assessment assessment;
    assessment.id = AssessmentId("final");
    assessment.courseId = CourseId("calculus");
    assessment.title = "Final exam";
    assessment.classification = AssessmentClassification::Major;
    assessment.kind = AssessmentKind::Final;
    assessment.category = "Final";
    assessment.availableFrom = at(0);
    assessment.dueAt = at(7200);
    assessment.duration = core::Duration::fromMinutes(150);
    assessment.maxScore = core::Metric<double>::known(200);
    assessment.weight = core::Metric<core::Weight>::known(core::Weight(35));
    assessment.preparedness = core::Metric<core::Percentage>::estimated(core::Percentage(60));
    assessment.expectedPercent = core::Metric<double>::estimated(80);
    assessment.targetPercent = core::Metric<double>::known(85);
    assessment.attainableCeilingPercent = core::Metric<double>::estimated(90);
    assessment.estimatedPreparation = core::Metric<core::Duration>::estimated(core::Duration::fromMinutes(180));
    assessment.remainingPreparation = core::Duration::fromMinutes(120);
    assessment.minimumViablePreparation = core::Duration::fromMinutes(60);
    assessment.easeOfImprovement = core::Metric<core::Ordinal>::estimated(core::Ordinal::High);
    assessment.difficulty = core::Metric<core::Ordinal>::estimated(core::Ordinal::Medium);
    assessment.topics = {TopicWeight{TopicId("integrals"), core::Weight(2)}};
    assessment.topicMastery = core::Metric<double>::estimated(0.7);
    assessment.retake = RecoveryPolicy{RecoveryKind::Capped, true, 2, std::nullopt, std::nullopt, 0.5, 85.0, false,
                                       core::Duration::fromMinutes(45), core::Metric<double>::estimated(75)};
    assessment.recoveryCost = core::Metric<core::Duration>::known(core::Duration::fromMinutes(45));
    assessment.alternativeWindows = {core::Interval{}};
    assessment.uncertainty.low = core::Metric<double>::estimated(70);
    assessment.uncertainty.typical = core::Metric<double>::estimated(80);
    assessment.uncertainty.high = core::Metric<double>::estimated(90);
    assessment.extraCredit = false;
    assessment.recordedScore = 160;
    assessment.scoredAt = at(8000);

    EXPECT_EQ(assessment.duration.minutes(), 150.0);
    EXPECT_TRUE(assessment.maxScore.hasValue());
    EXPECT_EQ(assessment.maxScore.value(), 200.0);
    EXPECT_TRUE(assessment.preparedness.availability() == core::Availability::Estimated);
    EXPECT_TRUE(assessment.retake.has_value());
    EXPECT_TRUE(assessment.retake->kind == RecoveryKind::Capped);
    EXPECT_EQ(assessment.topics.size(), std::size_t{1});
    EXPECT_TRUE(assessment.uncertainty.high.hasValue());
    EXPECT_TRUE(assessment.isDue(at(8000)));
    EXPECT_FALSE(assessment.isOverdue(at(8000)));
    EXPECT_TRUE(assessment.recordedPercent().has_value());
    EXPECT_NEAR(*assessment.recordedPercent(), 80.0, 1e-12);
}

TEST(assessmentWithoutScoreStaysUnknown)
{
    Assessment assessment;
    assessment.dueAt = at(100);
    EXPECT_FALSE(assessment.isDue(at(50)));
    EXPECT_TRUE(assessment.isDue(at(100)));
    EXPECT_TRUE(assessment.isOverdue(at(100)));
    EXPECT_FALSE(assessment.recordedPercent().has_value());

    // A known score with an unknown maximum cannot produce a percentage.
    assessment.recordedScore = 80;
    EXPECT_FALSE(assessment.recordedPercent().has_value());
}
