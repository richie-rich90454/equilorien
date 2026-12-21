#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Statement.h"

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

TEST(responsibilityStructureRoundTripsWithConstraintEnforcement)
{
    testing::PersistenceFixture fixture;
    ResponsibilityRepository repository(fixture.connection());

    ResponsibilityRecord prerequisite;
    prerequisite.title = "Prerequisite";
    auto storedPrerequisite = repository.insert(prerequisite);
    EXPECT_TRUE(storedPrerequisite.hasValue());
    ResponsibilityRecord dependent;
    dependent.title = "Dependent";
    auto storedDependent = repository.insert(dependent);
    EXPECT_TRUE(storedDependent.hasValue());

    ResponsibilityDependencyRecord dependency;
    dependency.prerequisiteId = storedPrerequisite.value().id;
    dependency.dependentId = storedDependent.value().id;
    dependency.minimumLagSeconds = 3600;
    auto storedDependency = repository.addDependency(dependency);
    EXPECT_TRUE(storedDependency.hasValue());
    EXPECT_FALSE(storedDependency.value().maximumLagSeconds.has_value());

    // Visible from both ends of the edge.
    auto fromPrerequisite = repository.listDependencies(storedPrerequisite.value().id);
    EXPECT_TRUE(fromPrerequisite.hasValue());
    EXPECT_EQ(fromPrerequisite.value().size(), std::size_t{1});
    auto fromDependent = repository.listDependencies(storedDependent.value().id);
    EXPECT_TRUE(fromDependent.hasValue());
    EXPECT_EQ(fromDependent.value().size(), std::size_t{1});

    // Self-dependency is rejected by the CHECK and by the repository.
    ResponsibilityDependencyRecord self;
    self.prerequisiteId = storedDependent.value().id;
    self.dependentId = storedDependent.value().id;
    EXPECT_FALSE(repository.addDependency(self).hasValue());
    // Duplicate edge (same type) violates UNIQUE.
    EXPECT_FALSE(repository.addDependency(dependency).hasValue());
    // Unknown prerequisite violates the foreign key.
    ResponsibilityDependencyRecord orphan;
    orphan.prerequisiteId = core::generateUuidV4();
    orphan.dependentId = storedDependent.value().id;
    EXPECT_FALSE(repository.addDependency(orphan).hasValue());

    EXPECT_TRUE(repository.removeDependency(storedDependency.value().id).ok());
    EXPECT_FALSE(repository.removeDependency(storedDependency.value().id).ok());

    ResponsibilityComponentRecord component;
    component.responsibilityId = storedDependent.value().id;
    component.name = "Writing";
    component.weight = 1.0;
    auto storedComponent = repository.upsertComponent(component);
    EXPECT_TRUE(storedComponent.hasValue());
    ResponsibilityComponentRecord sameName = component;
    sameName.weight = 2.5;
    auto updatedComponent = repository.upsertComponent(sameName);
    EXPECT_TRUE(updatedComponent.hasValue());
    EXPECT_EQ(updatedComponent.value().id, storedComponent.value().id); // same row
    auto components = repository.listComponents(storedDependent.value().id);
    EXPECT_TRUE(components.hasValue());
    EXPECT_EQ(components.value().size(), std::size_t{1});
    EXPECT_EQ(components.value()[0].weight, 2.5);
    ResponsibilityComponentRecord negative = component;
    negative.name = "Negative";
    negative.weight = -1.0;
    EXPECT_FALSE(repository.upsertComponent(negative).hasValue());

    ResponsibilityNoteRecord note;
    note.responsibilityId = storedDependent.value().id;
    note.body = "Erste Fassung – κεφάλαιο";
    auto storedNote = repository.addNote(note);
    EXPECT_TRUE(storedNote.hasValue());
    storedNote.value().body = "Revised";
    EXPECT_TRUE(repository.updateNote(storedNote.value()).ok());
    EXPECT_TRUE(repository.removeNote(storedNote.value().id).ok());
    EXPECT_FALSE(repository.removeNote(storedNote.value().id).ok());
    auto notes = repository.listNotes(storedDependent.value().id);
    EXPECT_TRUE(notes.hasValue());
    EXPECT_EQ(notes.value().size(), std::size_t{0});
    // Soft delete keeps the row for history.
    auto keptNote = fixture.connection().prepare("SELECT COUNT(*) FROM responsibility_notes WHERE id = ?");
    EXPECT_TRUE(keptNote.hasValue());
    EXPECT_TRUE(keptNote.value().bind(1, storedNote.value().id).ok());
    auto keptRow = keptNote.value().step();
    EXPECT_TRUE(keptRow.hasValue());
    EXPECT_TRUE(keptRow.value() == StepResult::Row);
    EXPECT_EQ(keptNote.value().columnInt64(0), std::int64_t{1});

    ResponsibilityProfileRecord profile;
    profile.responsibilityId = storedDependent.value().id;
    profile.name = "Default";
    auto storedProfile = repository.upsertProfile(profile);
    EXPECT_TRUE(storedProfile.hasValue());

    ResponsibilityProfileVersionRecord version;
    version.profileId = storedProfile.value().id;
    version.payload = R"({"weight":1})";
    auto firstVersion = repository.addProfileVersion(version);
    EXPECT_TRUE(firstVersion.hasValue());
    EXPECT_EQ(firstVersion.value().version, std::int64_t{1});
    ResponsibilityProfileVersionRecord next;
    next.profileId = storedProfile.value().id;
    next.version = 0; // next version
    next.payload = R"({"weight":2})";
    auto secondVersion = repository.addProfileVersion(next);
    EXPECT_TRUE(secondVersion.hasValue());
    EXPECT_EQ(secondVersion.value().version, std::int64_t{2});
    ResponsibilityProfileVersionRecord duplicate;
    duplicate.profileId = storedProfile.value().id;
    duplicate.version = 1;
    duplicate.payload = "dup";
    EXPECT_FALSE(repository.addProfileVersion(duplicate).hasValue());

    auto versions = repository.listProfileVersions(storedProfile.value().id);
    EXPECT_TRUE(versions.hasValue());
    EXPECT_EQ(versions.value().size(), std::size_t{2});
    EXPECT_EQ(versions.value()[1].version, std::int64_t{2});

    EXPECT_TRUE(repository.removeProfile(storedProfile.value().id).ok());
    auto versionsAfter = repository.listProfileVersions(storedProfile.value().id);
    EXPECT_TRUE(versionsAfter.hasValue());
    EXPECT_EQ(versionsAfter.value().size(), std::size_t{0}); // cascade
}

TEST(calendarRecurrenceRulesAndExceptionsCascade)
{
    testing::PersistenceFixture fixture;
    CalendarEventRepository events(fixture.connection());

    auto calendar = defaultCalendarId(fixture.connection());
    EXPECT_TRUE(calendar.hasValue());

    CalendarEventRecord event;
    event.calendarId = calendar.value();
    event.title = "Weekly seminar";
    event.startsAt = at(1000);
    event.endsAt = at(2000);
    auto storedEvent = events.insert(event);
    EXPECT_TRUE(storedEvent.hasValue());

    RecurrenceRuleRecord rule;
    rule.eventId = storedEvent.value().id;
    rule.frequency = "weekly";
    rule.byDay = "MO,WE";
    rule.untilAt = at(100000);
    auto storedRule = events.addRecurrenceRule(rule);
    EXPECT_TRUE(storedRule.hasValue());

    RecurrenceRuleRecord invalid = rule;
    invalid.frequency = "fortnightly";
    EXPECT_FALSE(events.addRecurrenceRule(invalid).hasValue());

    auto rules = events.listRecurrenceRules(storedEvent.value().id);
    EXPECT_TRUE(rules.hasValue());
    EXPECT_EQ(rules.value().size(), std::size_t{1});
    EXPECT_TRUE(rules.value()[0].untilAt.has_value());

    RecurrenceExceptionRecord cancelled;
    cancelled.ruleId = storedRule.value().id;
    cancelled.originalStart = at(1000);
    cancelled.action = "cancelled";
    auto storedCancelled = events.addRecurrenceException(cancelled);
    EXPECT_TRUE(storedCancelled.hasValue());

    RecurrenceExceptionRecord moved;
    moved.ruleId = storedRule.value().id;
    moved.originalStart = at(2000);
    moved.action = "moved";
    moved.newStart = at(2500);
    moved.newEnd = at(3500);
    EXPECT_TRUE(events.addRecurrenceException(moved).hasValue());

    RecurrenceExceptionRecord movedWithoutStart = moved;
    movedWithoutStart.originalStart = at(3000);
    movedWithoutStart.newStart.reset();
    EXPECT_FALSE(events.addRecurrenceException(movedWithoutStart).hasValue());

    // (rule_id, original_start) is unique.
    EXPECT_FALSE(events.addRecurrenceException(cancelled).hasValue());

    auto exceptions = events.listRecurrenceExceptions(storedRule.value().id);
    EXPECT_TRUE(exceptions.hasValue());
    EXPECT_EQ(exceptions.value().size(), std::size_t{2});
    EXPECT_EQ(exceptions.value()[0].originalStart, at(1000)); // ordered

    EXPECT_TRUE(events.removeRecurrenceRule(storedRule.value().id).ok());
    auto exceptionsAfter = events.listRecurrenceExceptions(storedRule.value().id);
    EXPECT_TRUE(exceptionsAfter.hasValue());
    EXPECT_EQ(exceptionsAfter.value().size(), std::size_t{0});
}

TEST(assessmentComponentsAndAttemptsBelongToOneAssessment)
{
    testing::PersistenceFixture fixture;
    CourseRepository courses(fixture.connection());
    AssessmentRepository assessments(fixture.connection());

    CourseRecord course;
    course.code = "MATH101";
    course.title = "Analysis";
    auto storedCourse = courses.insert(course);
    EXPECT_TRUE(storedCourse.hasValue());

    AssessmentRecord assessment;
    assessment.courseId = storedCourse.value().id;
    assessment.title = "Midterm";
    auto storedAssessment = assessments.insert(assessment);
    EXPECT_TRUE(storedAssessment.hasValue());

    AssessmentComponentRecord written;
    written.assessmentId = storedAssessment.value().id;
    written.name = "Written";
    written.pointsPossible = 80.0;
    auto storedWritten = assessments.addComponent(written).value();
    AssessmentComponentRecord oral;
    oral.assessmentId = storedAssessment.value().id;
    oral.name = "Oral";
    oral.pointsPossible = 20.0;
    EXPECT_TRUE(assessments.addComponent(oral).hasValue());
    AssessmentComponentRecord negative = written;
    negative.name = "Negative";
    negative.pointsPossible = -1.0;
    EXPECT_FALSE(assessments.addComponent(negative).hasValue());

    auto components = assessments.listComponents(storedAssessment.value().id);
    EXPECT_TRUE(components.hasValue());
    EXPECT_EQ(components.value().size(), std::size_t{2});
    EXPECT_EQ(components.value()[0].name, std::string("Oral")); // stable by name

    AssessmentAttemptRecord first;
    first.assessmentId = storedAssessment.value().id;
    first.attemptNumber = 1;
    first.startedAt = at(100);
    auto storedAttempt = assessments.addAttempt(first);
    EXPECT_TRUE(storedAttempt.hasValue());
    EXPECT_FALSE(storedAttempt.value().score.has_value()); // NULL, not 0

    AssessmentAttemptRecord duplicate = first;
    EXPECT_FALSE(assessments.addAttempt(duplicate).hasValue()); // UNIQUE per assessment
    AssessmentAttemptRecord zero = first;
    zero.attemptNumber = 0;
    EXPECT_FALSE(assessments.addAttempt(zero).hasValue());

    storedAttempt.value().completedAt = at(200);
    storedAttempt.value().score = 0.0;
    storedAttempt.value().status = "completed";
    EXPECT_TRUE(assessments.updateAttempt(storedAttempt.value()).ok());
    auto attempts = assessments.listAttempts(storedAssessment.value().id);
    EXPECT_TRUE(attempts.hasValue());
    EXPECT_EQ(attempts.value().size(), std::size_t{1});
    EXPECT_TRUE(attempts.value()[0].score.has_value()); // zero is stored, not NULL
    EXPECT_EQ(*attempts.value()[0].score, 0.0);

    EXPECT_TRUE(assessments.removeAttempt(storedAttempt.value().id).ok());
    EXPECT_TRUE(assessments.removeComponent(storedWritten.id).ok());
    EXPECT_FALSE(assessments.removeComponent(storedWritten.id).ok());
}
