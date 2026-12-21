#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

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

TEST(workspaceRowIsSingularAndMetadataRoundTrips)
{
    testing::PersistenceFixture fixture;
    WorkspaceRepository repository(fixture.connection());

    auto first = repository.ensure("Equilora workspace", "Europe/Oslo");
    EXPECT_TRUE(first.hasValue());
    EXPECT_TRUE(core::isUuid(first.value().id));
    EXPECT_EQ(first.value().name, std::string("Equilora workspace"));

    // A second ensure returns the existing row instead of creating another.
    auto second = repository.ensure("Ignored");
    EXPECT_TRUE(second.hasValue());
    EXPECT_EQ(second.value().id, first.value().id);
    EXPECT_EQ(second.value().name, std::string("Equilora workspace"));
    EXPECT_EQ(fixture.connection().queryInt64("SELECT COUNT(*) FROM workspace").value(), std::int64_t{1});

    WorkspaceRecord renamed = first.value();
    renamed.name = "Renamed";
    renamed.defaultTimeZone = "UTC";
    EXPECT_TRUE(repository.update(renamed).ok());

    EXPECT_TRUE(repository.setMetadata("locale", "nb_NO").ok());
    EXPECT_TRUE(repository.setMetadata("locale", "en_US").ok()); // upsert
    EXPECT_TRUE(repository.setMetadata("unicode", "日本語 / Ω").ok());
    auto metadata = repository.listMetadata();
    EXPECT_TRUE(metadata.hasValue());
    EXPECT_EQ(metadata.value().size(), std::size_t{2});
    EXPECT_EQ(metadata.value()[0].key, std::string("locale")); // stable by key
    EXPECT_EQ(metadata.value()[0].value, std::string("en_US"));

    fixture.reopen();
    auto stored = repository.get();
    EXPECT_TRUE(stored.hasValue());
    EXPECT_TRUE(stored.value().has_value());
    EXPECT_EQ(stored.value()->name, std::string("Renamed"));
    auto unicode = repository.getMetadata("unicode");
    EXPECT_TRUE(unicode.hasValue());
    EXPECT_TRUE(unicode.value().has_value());
    EXPECT_EQ(unicode.value()->value, std::string("日本語 / Ω"));

    EXPECT_TRUE(repository.removeMetadata("locale").ok());
    EXPECT_FALSE(repository.removeMetadata("locale").ok());
    EXPECT_FALSE(repository.update(WorkspaceRecord{}).ok());
}

TEST(responsibilityTaxonomyRoundTripsAndArchives)
{
    testing::PersistenceFixture fixture;
    ResponsibilityTypeRepository types(fixture.connection());
    ResponsibilityCategoryRepository categories(fixture.connection());
    ResponsibilityDomainRepository domains(fixture.connection());

    ResponsibilityTypeRecord type;
    type.name = "Academic";
    type.description = "Course work";
    auto storedType = types.insert(type);
    EXPECT_TRUE(storedType.hasValue());
    EXPECT_TRUE(core::isUuid(storedType.value().id));

    // name is UNIQUE.
    ResponsibilityTypeRecord duplicate = type;
    EXPECT_FALSE(types.insert(duplicate).hasValue());
    // Empty name is rejected before SQL.
    ResponsibilityTypeRecord empty;
    EXPECT_FALSE(types.insert(empty).hasValue());

    storedType.value().description = "Course work and exams";
    EXPECT_TRUE(types.update(storedType.value()).ok());
    EXPECT_TRUE(types.archive(storedType.value().id).ok());
    auto live = types.list();
    EXPECT_TRUE(live.hasValue());
    EXPECT_EQ(live.value().size(), std::size_t{0});
    auto all = types.list(true);
    EXPECT_TRUE(all.hasValue());
    EXPECT_EQ(all.value().size(), std::size_t{1});
    EXPECT_TRUE(all.value()[0].archivedAt.has_value());

    ResponsibilityCategoryRecord parent;
    parent.name = "Science";
    auto storedParent = categories.insert(parent);
    EXPECT_TRUE(storedParent.hasValue());
    ResponsibilityCategoryRecord child;
    child.name = "Physics";
    child.parentId = storedParent.value().id;
    auto storedChild = categories.insert(child);
    EXPECT_TRUE(storedChild.hasValue());
    // Same name under the same parent is rejected by the unique index.
    ResponsibilityCategoryRecord clash = child;
    EXPECT_FALSE(categories.insert(clash).hasValue());
    // The same name under another parent is fine.
    ResponsibilityCategoryRecord other;
    other.name = "Physics";
    EXPECT_TRUE(categories.insert(other).hasValue());

    ResponsibilityDomainRecord domain;
    domain.name = "Studies";
    auto storedDomain = domains.insert(domain);
    EXPECT_TRUE(storedDomain.hasValue());
    storedDomain.value().description = "Everything academic";
    EXPECT_TRUE(domains.update(storedDomain.value()).ok());
    EXPECT_TRUE(domains.remove(storedDomain.value().id).ok());
    EXPECT_FALSE(domains.remove(storedDomain.value().id).ok());
    // Categories still exist and are listed in insertion order.
    auto listed = categories.list();
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value().size(), std::size_t{3});
}

TEST(projectAggregateCoversChildrenAndCascades)
{
    testing::PersistenceFixture fixture;
    ProjectRepository projects(fixture.connection());
    MilestoneRepository milestones(fixture.connection());
    DeliverableRepository deliverables(fixture.connection());
    AcceptanceCriterionRepository criteria(fixture.connection());

    ProjectRecord project;
    project.name = "Thesis";
    project.ownerId = "owner";
    auto storedProject = projects.insert(project);
    EXPECT_TRUE(storedProject.hasValue());
    ProjectRecord unnamed;
    EXPECT_FALSE(projects.insert(unnamed).hasValue());

    ProjectRecord other;
    other.name = "Archive me";
    other.status = "done";
    auto storedOther = projects.insert(other);
    EXPECT_TRUE(storedOther.hasValue());

    auto active = projects.list("active");
    EXPECT_TRUE(active.hasValue());
    EXPECT_EQ(active.value().size(), std::size_t{1});
    auto done = projects.list("done");
    EXPECT_TRUE(done.hasValue());
    EXPECT_EQ(done.value().size(), std::size_t{1});

    MilestoneRecord milestone;
    milestone.projectId = storedProject.value().id;
    milestone.name = "Proposal";
    milestone.dueAt = at(200);
    auto storedMilestone = milestones.insert(milestone);
    EXPECT_TRUE(storedMilestone.hasValue());
    MilestoneRecord later;
    later.projectId = storedProject.value().id;
    later.name = "Defense";
    later.dueAt = at(400);
    EXPECT_TRUE(milestones.insert(later).hasValue());
    MilestoneRecord undated;
    undated.projectId = storedProject.value().id;
    undated.name = "Someday";
    EXPECT_TRUE(milestones.insert(undated).hasValue());

    auto ordered = milestones.listByProject(storedProject.value().id);
    EXPECT_TRUE(ordered.hasValue());
    EXPECT_EQ(ordered.value().size(), std::size_t{3});
    EXPECT_EQ(ordered.value()[0].name, std::string("Proposal"));
    EXPECT_EQ(ordered.value()[2].name, std::string("Someday")); // undated last

    // A milestone for an unknown project violates the foreign key.
    MilestoneRecord orphan;
    orphan.projectId = core::generateUuidV4();
    orphan.name = "Orphan";
    EXPECT_FALSE(milestones.insert(orphan).hasValue());

    DeliverableRecord deliverable;
    deliverable.projectId = storedProject.value().id;
    deliverable.milestoneId = storedMilestone.value().id;
    deliverable.name = "Chapter 1";
    auto storedDeliverable = deliverables.insert(deliverable);
    EXPECT_TRUE(storedDeliverable.hasValue());

    AcceptanceCriterionRecord criterion;
    criterion.deliverableId = storedDeliverable.value().id;
    criterion.description = "Reviewed by advisor";
    auto storedCriterion = criteria.insert(criterion);
    EXPECT_TRUE(storedCriterion.hasValue());
    storedCriterion.value().satisfied = true;
    EXPECT_TRUE(criteria.update(storedCriterion.value()).ok());
    auto listedCriteria = criteria.listForDeliverable(storedDeliverable.value().id);
    EXPECT_TRUE(listedCriteria.hasValue());
    EXPECT_TRUE(listedCriteria.value()[0].satisfied);

    // Deleting the project cascades to milestones, deliverables and criteria.
    EXPECT_TRUE(projects.remove(storedProject.value().id).ok());
    auto remainingMilestones = milestones.listByProject(storedProject.value().id);
    EXPECT_TRUE(remainingMilestones.hasValue());
    EXPECT_EQ(remainingMilestones.value().size(), std::size_t{0});
    auto remainingCriteria = criteria.listForDeliverable(storedDeliverable.value().id);
    EXPECT_TRUE(remainingCriteria.hasValue());
    EXPECT_EQ(remainingCriteria.value().size(), std::size_t{0});

    EXPECT_TRUE(projects.archive(storedOther.value().id).ok());
    auto afterArchive = projects.list();
    EXPECT_TRUE(afterArchive.hasValue());
    EXPECT_EQ(afterArchive.value().size(), std::size_t{0});
    EXPECT_FALSE(milestones.update(MilestoneRecord{}).ok());
}

TEST(planAggregateNumbersRevisionsAndRollsBack)
{
    testing::PersistenceFixture fixture;
    PlanRepository plans(fixture.connection());
    ResponsibilityRepository responsibilities(fixture.connection());

    ResponsibilityRecord responsibility;
    responsibility.title = "Study";
    auto storedResponsibility = responsibilities.insert(responsibility);
    EXPECT_TRUE(storedResponsibility.hasValue());

    PlanRecord plan;
    plan.name = "Week 1";
    auto storedPlan = plans.insert(plan);
    EXPECT_TRUE(storedPlan.hasValue());
    EXPECT_FALSE(storedPlan.value().objectiveValue.has_value()); // NULL, not 0

    PlanEntryRecord second;
    second.planId = storedPlan.value().id;
    second.responsibilityId = storedResponsibility.value().id;
    second.startsAt = at(200);
    second.endsAt = at(400);
    second.sequence = 2;
    EXPECT_TRUE(plans.addEntry(second).hasValue());
    PlanEntryRecord first;
    first.planId = storedPlan.value().id;
    first.responsibilityId = storedResponsibility.value().id;
    first.startsAt = at(100);
    first.endsAt = at(200);
    first.sequence = 1;
    EXPECT_TRUE(plans.addEntry(first).hasValue());

    auto entries = plans.listEntries(storedPlan.value().id);
    EXPECT_TRUE(entries.hasValue());
    EXPECT_EQ(entries.value().size(), std::size_t{2});
    EXPECT_EQ(entries.value()[0].sequence, std::int64_t{1}); // stable by sequence

    PlanEntryRecord invalid;
    invalid.planId = storedPlan.value().id;
    invalid.responsibilityId = storedResponsibility.value().id;
    invalid.startsAt = at(300);
    invalid.endsAt = at(300);
    EXPECT_FALSE(plans.addEntry(invalid).hasValue());

    ScheduleRevisionRecord revision;
    revision.planId = storedPlan.value().id;
    revision.reason = "initial";
    auto firstRevision = plans.addRevision(revision);
    EXPECT_TRUE(firstRevision.hasValue());
    EXPECT_EQ(firstRevision.value().revision, std::int64_t{1});
    ScheduleRevisionRecord next;
    next.planId = storedPlan.value().id;
    next.revision = 0; // next revision
    next.reason = "rebalanced";
    auto secondRevision = plans.addRevision(next);
    EXPECT_TRUE(secondRevision.hasValue());
    EXPECT_EQ(secondRevision.value().revision, std::int64_t{2});

    // An explicit duplicate revision violates UNIQUE(plan_id, revision).
    ScheduleRevisionRecord duplicate;
    duplicate.planId = storedPlan.value().id;
    duplicate.revision = 1;
    EXPECT_FALSE(plans.addRevision(duplicate).hasValue());

    // Rollback leaves no entry behind.
    {
        auto transaction = Transaction::begin(fixture.connection());
        EXPECT_TRUE(transaction.hasValue());
        PlanEntryRecord rolledBack;
        rolledBack.planId = storedPlan.value().id;
        rolledBack.responsibilityId = storedResponsibility.value().id;
        rolledBack.startsAt = at(500);
        rolledBack.endsAt = at(600);
        EXPECT_TRUE(plans.addEntry(rolledBack).hasValue());
        EXPECT_TRUE(transaction.value().rollback().ok());
    }
    auto afterRollback = plans.listEntries(storedPlan.value().id);
    EXPECT_TRUE(afterRollback.hasValue());
    EXPECT_EQ(afterRollback.value().size(), std::size_t{2});

    // Objective value distinguishes NULL from zero.
    storedPlan.value().objectiveValue = 0.0;
    EXPECT_TRUE(plans.update(storedPlan.value()).ok());
    auto reread = plans.get(storedPlan.value().id);
    EXPECT_TRUE(reread.hasValue());
    EXPECT_TRUE(reread.value()->objectiveValue.has_value());
    EXPECT_EQ(*reread.value()->objectiveValue, 0.0);

    // Removing the plan cascades to entries and revisions.
    EXPECT_TRUE(plans.remove(storedPlan.value().id).ok());
    auto entriesAfter = plans.listEntries(storedPlan.value().id);
    EXPECT_TRUE(entriesAfter.hasValue());
    EXPECT_EQ(entriesAfter.value().size(), std::size_t{0});
    auto revisionsAfter = plans.listRevisions(storedPlan.value().id);
    EXPECT_TRUE(revisionsAfter.hasValue());
    EXPECT_EQ(revisionsAfter.value().size(), std::size_t{0});
}

TEST(remindersRequireExactlyOneOwnerAndListDueInOrder)
{
    testing::PersistenceFixture fixture;
    ReminderRepository reminders(fixture.connection());
    ResponsibilityRepository responsibilities(fixture.connection());

    ResponsibilityRecord responsibility;
    responsibility.title = "Hand in";
    auto stored = responsibilities.insert(responsibility);
    EXPECT_TRUE(stored.hasValue());

    ReminderRecord neither;
    neither.remindAt = at(100);
    EXPECT_FALSE(reminders.insert(neither).hasValue());

    ReminderRecord orphan;
    orphan.responsibilityId = core::generateUuidV4();
    orphan.remindAt = at(100);
    EXPECT_FALSE(reminders.insert(orphan).hasValue()); // foreign key

    ReminderRecord later;
    later.responsibilityId = stored.value().id;
    later.remindAt = at(200);
    auto storedLater = reminders.insert(later);
    EXPECT_TRUE(storedLater.hasValue());
    ReminderRecord earlier;
    earlier.responsibilityId = stored.value().id;
    earlier.remindAt = at(100);
    auto storedEarlier = reminders.insert(earlier);
    EXPECT_TRUE(storedEarlier.hasValue());

    auto due = reminders.listDue(at(150));
    EXPECT_TRUE(due.hasValue());
    EXPECT_EQ(due.value().size(), std::size_t{1});
    EXPECT_EQ(due.value()[0].id, storedEarlier.value().id);

    storedEarlier.value().status = "sent";
    EXPECT_TRUE(reminders.update(storedEarlier.value()).ok());
    auto dueAfter = reminders.listDue(at(500));
    EXPECT_TRUE(dueAfter.hasValue());
    EXPECT_EQ(dueAfter.value().size(), std::size_t{1});
    EXPECT_EQ(dueAfter.value()[0].id, storedLater.value().id);

    EXPECT_TRUE(reminders.remove(storedLater.value().id).ok());
    EXPECT_FALSE(reminders.remove(storedLater.value().id).ok());
}

TEST(calendarDefaultsAreExclusiveAndWindowsOverlapHalfOpen)
{
    testing::PersistenceFixture fixture;
    CalendarRepository calendars(fixture.connection());
    AvailabilityWindowRepository windows(fixture.connection());
    TimeConstraintRepository constraints(fixture.connection());
    ProtectedWindowRepository protectedWindows(fixture.connection());

    CalendarRecord first;
    first.name = "Personal";
    first.isDefault = true;
    auto storedFirst = calendars.insert(first);
    EXPECT_TRUE(storedFirst.hasValue());

    // The partial unique index allows only one default calendar.
    CalendarRecord second;
    second.name = "Work";
    second.isDefault = true;
    EXPECT_FALSE(calendars.insert(second).hasValue());
    second.isDefault = false;
    auto storedSecond = calendars.insert(second);
    EXPECT_TRUE(storedSecond.hasValue());

    EXPECT_TRUE(calendars.setDefault(storedSecond.value().id).ok());
    auto rereadFirst = calendars.get(storedFirst.value().id);
    EXPECT_TRUE(rereadFirst.hasValue());
    EXPECT_FALSE(rereadFirst.value()->isDefault);
    auto rereadSecond = calendars.get(storedSecond.value().id);
    EXPECT_TRUE(rereadSecond.hasValue());
    EXPECT_TRUE(rereadSecond.value()->isDefault);
    EXPECT_FALSE(calendars.setDefault(core::generateUuidV4()).ok());

    AvailabilityWindowRecord mondayMorning;
    mondayMorning.calendarId = storedSecond.value().id;
    mondayMorning.weekday = 1;
    mondayMorning.startMinuteOfDay = 540;
    mondayMorning.endMinuteOfDay = 720;
    auto storedWindow = windows.insert(mondayMorning);
    EXPECT_TRUE(storedWindow.hasValue());
    EXPECT_FALSE(storedWindow.value().effectiveFrom.has_value());
    AvailabilityWindowRecord invalidWindow;
    invalidWindow.weekday = 1;
    invalidWindow.startMinuteOfDay = 600;
    invalidWindow.endMinuteOfDay = 600;
    EXPECT_FALSE(windows.insert(invalidWindow).hasValue());

    auto byCalendar = windows.listForCalendar(storedSecond.value().id);
    EXPECT_TRUE(byCalendar.hasValue());
    EXPECT_EQ(byCalendar.value().size(), std::size_t{1});

    // Half-open overlap: [100, 200) and [200, 300) do not overlap.
    TimeConstraintRecord constraint;
    constraint.constraintKind = "unavailable";
    constraint.startsAt = at(100);
    constraint.endsAt = at(200);
    auto storedConstraint = constraints.insert(constraint);
    EXPECT_TRUE(storedConstraint.hasValue());
    auto overlapping = constraints.listOverlapping(at(199), at(250));
    EXPECT_TRUE(overlapping.hasValue());
    EXPECT_EQ(overlapping.value().size(), std::size_t{1});
    auto touching = constraints.listOverlapping(at(200), at(250));
    EXPECT_TRUE(touching.hasValue());
    EXPECT_EQ(touching.value().size(), std::size_t{0});

    ProtectedWindowRecord quiet;
    quiet.title = "Deep work";
    quiet.startsAt = at(1000);
    quiet.endsAt = at(2000);
    EXPECT_TRUE(protectedWindows.insert(quiet).hasValue());
    ProtectedWindowRecord noTitle;
    noTitle.startsAt = at(1000);
    noTitle.endsAt = at(2000);
    EXPECT_FALSE(protectedWindows.insert(noTitle).hasValue());
    auto protectedOverlap = protectedWindows.listOverlapping(at(1500), at(1600));
    EXPECT_TRUE(protectedOverlap.hasValue());
    EXPECT_EQ(protectedOverlap.value().size(), std::size_t{1});

    // Deleting the calendar cascades to its availability windows.
    EXPECT_TRUE(calendars.remove(storedSecond.value().id).ok());
    auto windowsAfter = windows.listForCalendar(storedSecond.value().id);
    EXPECT_TRUE(windowsAfter.hasValue());
    EXPECT_EQ(windowsAfter.value().size(), std::size_t{0});
}
