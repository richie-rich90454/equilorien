#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"

#include "Core/Uuid.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <chrono>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

core::Instant at(std::int64_t seconds)
{
    return core::Instant{std::chrono::seconds{seconds}};
}

} // namespace

TEST(academicTermsRoundTripAndValidateRange)
{
    testing::PersistenceFixture fixture;
    AcademicTermRepository terms(fixture.connection());

    AcademicTermRecord autumn;
    autumn.name = "Autumn";
    autumn.startsOn = at(1000);
    autumn.endsOn = at(2000);
    auto stored = terms.insert(autumn);
    EXPECT_TRUE(stored.hasValue());

    AcademicTermRecord spring;
    spring.name = "Spring";
    spring.startsOn = at(500);
    spring.endsOn = at(900);
    EXPECT_TRUE(terms.insert(spring).hasValue());

    AcademicTermRecord inverted;
    inverted.name = "Inverted";
    inverted.startsOn = at(2000);
    inverted.endsOn = at(1000);
    EXPECT_FALSE(terms.insert(inverted).hasValue());

    auto listed = terms.list();
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value().size(), std::size_t{2});
    EXPECT_EQ(listed.value()[0].name, std::string("Spring")); // ordered by starts_on

    stored.value().endsOn = at(2500);
    EXPECT_TRUE(terms.update(stored.value()).ok());
    EXPECT_FALSE(terms.update(AcademicTermRecord{}).ok());
    EXPECT_TRUE(terms.remove(stored.value().id).ok());
    EXPECT_FALSE(terms.remove(stored.value().id).ok());
}

TEST(gradingPolicyAggregateUpsertsAndCascades)
{
    testing::PersistenceFixture fixture;
    CourseRepository courses(fixture.connection());
    GradingPolicyRepository policies(fixture.connection());

    CourseRecord course;
    course.code = "CS101";
    course.title = "Programming";
    auto storedCourse = courses.insert(course);
    EXPECT_TRUE(storedCourse.hasValue());

    GradingPolicyRecord policy;
    policy.courseId = storedCourse.value().id;
    policy.name = "Default";
    auto storedPolicy = policies.insert(policy);
    EXPECT_TRUE(storedPolicy.hasValue());
    // (course_id, name) is unique.
    EXPECT_FALSE(policies.insert(policy).hasValue());

    GradingCategoryRecord homework;
    homework.policyId = storedPolicy.value().id;
    homework.name = "Homework";
    homework.weight = 0.4;
    auto storedHomework = policies.upsertCategory(homework);
    EXPECT_TRUE(storedHomework.hasValue());
    GradingCategoryRecord homeworkAgain = homework;
    homeworkAgain.weight = 0.5;
    auto updatedHomework = policies.upsertCategory(homeworkAgain);
    EXPECT_TRUE(updatedHomework.hasValue());
    EXPECT_EQ(updatedHomework.value().id, storedHomework.value().id);

    auto categories = policies.listCategories(storedPolicy.value().id);
    EXPECT_TRUE(categories.hasValue());
    EXPECT_EQ(categories.value().size(), std::size_t{1});
    EXPECT_EQ(categories.value()[0].weight, 0.5);

    GradingComponentRecord essay;
    essay.categoryId = storedHomework.value().id;
    essay.name = "Essay";
    essay.maxPoints = 100.0;
    auto storedEssay = policies.upsertComponent(essay);
    EXPECT_TRUE(storedEssay.hasValue());
    GradingComponentRecord essayAgain = essay;
    essayAgain.maxPoints.reset(); // NULL is distinct from a value
    auto updatedEssay = policies.upsertComponent(essayAgain);
    EXPECT_TRUE(updatedEssay.hasValue());
    EXPECT_FALSE(updatedEssay.value().maxPoints.has_value());

    GradingComponentRecord invalid = essay;
    invalid.name = "Invalid";
    invalid.maxPoints = 0.0;
    EXPECT_FALSE(policies.upsertComponent(invalid).hasValue());

    auto components = policies.listComponents(storedHomework.value().id);
    EXPECT_TRUE(components.hasValue());
    EXPECT_EQ(components.value().size(), std::size_t{1});

    // Removing the category cascades to its components.
    EXPECT_TRUE(policies.removeCategory(storedHomework.value().id).ok());
    auto componentsAfter = policies.listComponents(storedHomework.value().id);
    EXPECT_TRUE(componentsAfter.hasValue());
    EXPECT_EQ(componentsAfter.value().size(), std::size_t{0});

    // Removing the course cascades to the policy.
    EXPECT_TRUE(courses.remove(storedCourse.value().id).ok());
    auto policyAfter = policies.get(storedPolicy.value().id);
    EXPECT_TRUE(policyAfter.hasValue());
    EXPECT_FALSE(policyAfter.value().has_value());
}

TEST(recoveryPoliciesAndAcademicGoalsKeepNullDistinct)
{
    testing::PersistenceFixture fixture;
    CourseRepository courses(fixture.connection());
    RecoveryPolicyRepository recovery(fixture.connection());
    AcademicGoalRepository goals(fixture.connection());
    AcademicTermRepository terms(fixture.connection());

    CourseRecord course;
    course.code = "BIO";
    course.title = "Biology";
    auto storedCourse = courses.insert(course);
    EXPECT_TRUE(storedCourse.hasValue());

    RecoveryPolicyRecord policy;
    policy.courseId = storedCourse.value().id;
    policy.name = "Retake";
    policy.maxRecoveryFraction = 0.5;
    EXPECT_TRUE(recovery.insert(policy).hasValue());
    EXPECT_FALSE(recovery.insert(policy).hasValue()); // UNIQUE(course_id, name)
    RecoveryPolicyRecord tooMuch = policy;
    tooMuch.name = "Too much";
    tooMuch.maxRecoveryFraction = 1.5;
    EXPECT_FALSE(recovery.insert(tooMuch).hasValue());

    auto byCourse = recovery.listByCourse(storedCourse.value().id);
    EXPECT_TRUE(byCourse.hasValue());
    EXPECT_EQ(byCourse.value().size(), std::size_t{1});

    AcademicGoalRecord goal;
    goal.name = "Reach an A";
    goal.targetValue = 90.0;
    EXPECT_FALSE(goals.insert(goal).hasValue()); // needs a course or a term
    goal.courseId = storedCourse.value().id;
    auto storedGoal = goals.insert(goal);
    EXPECT_TRUE(storedGoal.hasValue());
    EXPECT_FALSE(storedGoal.value().currentValue.has_value());

    storedGoal.value().currentValue = 0.0;
    EXPECT_TRUE(goals.update(storedGoal.value()).ok());
    auto reread = goals.get(storedGoal.value().id);
    EXPECT_TRUE(reread.hasValue());
    EXPECT_TRUE(reread.value()->currentValue.has_value());

    AcademicTermRecord term;
    term.name = "Term";
    term.startsOn = at(0);
    term.endsOn = at(100);
    auto storedTerm = terms.insert(term);
    EXPECT_TRUE(storedTerm.hasValue());
    AcademicGoalRecord termGoal;
    termGoal.name = "Term GPA";
    termGoal.targetValue = 3.5;
    termGoal.termId = storedTerm.value().id;
    EXPECT_TRUE(goals.insert(termGoal).hasValue());
}

TEST(topicsOwnPrerequisiteGraphAndAssessmentLinks)
{
    testing::PersistenceFixture fixture;
    CourseRepository courses(fixture.connection());
    AssessmentRepository assessments(fixture.connection());
    TopicRepository topics(fixture.connection());
    MasteryObservationRepository mastery(fixture.connection());
    PreparationObservationRepository preparation(fixture.connection());

    CourseRecord course;
    course.code = "PHY";
    course.title = "Physics";
    auto storedCourse = courses.insert(course);
    EXPECT_TRUE(storedCourse.hasValue());

    TopicRecord mechanics;
    mechanics.courseId = storedCourse.value().id;
    mechanics.name = "Mechanics";
    auto storedMechanics = topics.insert(mechanics);
    EXPECT_TRUE(storedMechanics.hasValue());
    TopicRecord waves;
    waves.courseId = storedCourse.value().id;
    waves.name = "Waves";
    auto storedWaves = topics.insert(waves);
    EXPECT_TRUE(storedWaves.hasValue());
    // (course_id, name) is unique.
    EXPECT_FALSE(topics.insert(waves).hasValue());

    EXPECT_TRUE(topics.addPrerequisite(storedWaves.value().id, storedMechanics.value().id).ok());
    EXPECT_FALSE(topics.addPrerequisite(storedWaves.value().id, storedWaves.value().id).ok());
    EXPECT_FALSE(topics.addPrerequisite(storedWaves.value().id, storedMechanics.value().id).ok());
    auto prerequisites = topics.listPrerequisites(storedWaves.value().id);
    EXPECT_TRUE(prerequisites.hasValue());
    EXPECT_EQ(prerequisites.value().size(), std::size_t{1});
    EXPECT_EQ(prerequisites.value()[0], storedMechanics.value().id);

    AssessmentRecord assessment;
    assessment.courseId = storedCourse.value().id;
    assessment.title = "Final";
    auto storedAssessment = assessments.insert(assessment);
    EXPECT_TRUE(storedAssessment.hasValue());

    EXPECT_TRUE(topics.linkAssessment(storedAssessment.value().id, storedMechanics.value().id, 0.7).ok());
    EXPECT_TRUE(topics.linkAssessment(storedAssessment.value().id, storedMechanics.value().id, 0.9).ok());
    auto links = topics.listTopicsForAssessment(storedAssessment.value().id);
    EXPECT_TRUE(links.hasValue());
    EXPECT_EQ(links.value().size(), std::size_t{1});
    EXPECT_EQ(links.value()[0].second, 0.9);

    MasteryObservationRecord masteryRecord;
    masteryRecord.topicId = storedMechanics.value().id;
    masteryRecord.observedAt = at(200);
    masteryRecord.mastery = 0.6;
    auto storedMastery = mastery.insert(masteryRecord);
    EXPECT_TRUE(storedMastery.hasValue());
    MasteryObservationRecord invalidMastery = masteryRecord;
    invalidMastery.mastery = 1.5;
    EXPECT_FALSE(mastery.insert(invalidMastery).hasValue());
    MasteryObservationRecord earlier = masteryRecord;
    earlier.observedAt = at(100);
    EXPECT_TRUE(mastery.insert(earlier).hasValue());
    auto masteryList = mastery.listForTopic(storedMechanics.value().id);
    EXPECT_TRUE(masteryList.hasValue());
    EXPECT_EQ(masteryList.value()[0].observedAt, at(100)); // ordered by observed_at

    PreparationObservationRecord preparationRecord;
    preparationRecord.topicId = storedMechanics.value().id;
    preparationRecord.observedAt = at(300);
    preparationRecord.preparation = 0.25;
    EXPECT_TRUE(preparation.insert(preparationRecord).hasValue());
    PreparationObservationRecord invalidPreparation = preparationRecord;
    invalidPreparation.preparation = -0.1;
    EXPECT_FALSE(preparation.insert(invalidPreparation).hasValue());

    EXPECT_TRUE(topics.unlinkAssessment(storedAssessment.value().id, storedMechanics.value().id).ok());
    EXPECT_TRUE(topics.removePrerequisite(storedWaves.value().id, storedMechanics.value().id).ok());

    // Deleting a topic cascades to its observations.
    EXPECT_TRUE(topics.remove(storedMechanics.value().id).ok());
    auto masteryAfter = mastery.listForTopic(storedMechanics.value().id);
    EXPECT_TRUE(masteryAfter.hasValue());
    EXPECT_EQ(masteryAfter.value().size(), std::size_t{0});
    auto preparationAfter = preparation.listForTopic(storedMechanics.value().id);
    EXPECT_TRUE(preparationAfter.hasValue());
    EXPECT_EQ(preparationAfter.value().size(), std::size_t{0});
}
