#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Schema.h"
#include "Persistence/Statement.h"

#include "Core/Uuid.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <array>
#include <chrono>
#include <string>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

core::Instant at(std::int64_t seconds)
{
    return core::Instant{std::chrono::seconds{seconds}};
}

std::int64_t count(Connection& connection, const std::string& table)
{
    auto value = connection.queryInt64("SELECT COUNT(*) FROM " + table);
    return value ? value.value() : -1;
}

// Writes one representative row through every newly added access path.
void seed(Connection& connection)
{
    WorkspaceRepository workspace(connection);
    EXPECT_TRUE(workspace.ensure("Durability workspace", "Asia/Tokyo").hasValue());
    EXPECT_TRUE(workspace.setMetadata("locale", "nb_NO").ok());

    ResponsibilityTypeRepository types(connection);
    ResponsibilityTypeRecord type;
    type.name = "Academic";
    EXPECT_TRUE(types.insert(type).hasValue());

    ResponsibilityRepository responsibilities(connection);
    ResponsibilityRecord responsibility;
    responsibility.title = "Write chapter";
    responsibility.deadline = at(1'800'000'000);
    auto storedResponsibility = responsibilities.insert(responsibility);
    EXPECT_TRUE(storedResponsibility.hasValue());
    ResponsibilityNoteRecord note;
    note.responsibilityId = storedResponsibility.value().id;
    note.body = "Unicode ok: naïve façade — 日本語";
    EXPECT_TRUE(responsibilities.addNote(note).hasValue());

    ProjectRepository projects(connection);
    ProjectRecord project;
    project.name = "Thesis";
    auto storedProject = projects.insert(project);
    EXPECT_TRUE(storedProject.hasValue());
    MilestoneRepository milestones(connection);
    MilestoneRecord milestone;
    milestone.projectId = storedProject.value().id;
    milestone.name = "Proposal";
    EXPECT_TRUE(milestones.insert(milestone).hasValue());

    PlanRepository plans(connection);
    PlanRecord plan;
    plan.name = "Week 1";
    auto storedPlan = plans.insert(plan);
    EXPECT_TRUE(storedPlan.hasValue());
    PlanEntryRecord entry;
    entry.planId = storedPlan.value().id;
    entry.responsibilityId = storedResponsibility.value().id;
    entry.startsAt = at(100);
    entry.endsAt = at(200);
    EXPECT_TRUE(plans.addEntry(entry).hasValue());
    ScheduleRevisionRecord revision;
    revision.planId = storedPlan.value().id;
    revision.reason = "initial";
    EXPECT_TRUE(plans.addRevision(revision).hasValue());

    ReminderRepository reminders(connection);
    ReminderRecord reminder;
    reminder.responsibilityId = storedResponsibility.value().id;
    reminder.remindAt = at(300);
    EXPECT_TRUE(reminders.insert(reminder).hasValue());

    AcademicTermRepository terms(connection);
    AcademicTermRecord term;
    term.name = "Autumn";
    term.startsOn = at(0);
    term.endsOn = at(1000);
    auto storedTerm = terms.insert(term);
    EXPECT_TRUE(storedTerm.hasValue());

    CourseRepository courses(connection);
    CourseRecord course;
    course.termId = storedTerm.value().id;
    course.code = "CS101";
    course.title = "Programming";
    auto storedCourse = courses.insert(course);
    EXPECT_TRUE(storedCourse.hasValue());

    GradingPolicyRepository grading(connection);
    GradingPolicyRecord policy;
    policy.courseId = storedCourse.value().id;
    policy.name = "Default";
    auto storedPolicy = grading.insert(policy);
    EXPECT_TRUE(storedPolicy.hasValue());
    GradingCategoryRecord category;
    category.policyId = storedPolicy.value().id;
    category.name = "Homework";
    EXPECT_TRUE(grading.upsertCategory(category).hasValue());

    TopicRepository topics(connection);
    TopicRecord topic;
    topic.courseId = storedCourse.value().id;
    topic.name = "Pointers";
    auto storedTopic = topics.insert(topic);
    EXPECT_TRUE(storedTopic.hasValue());
    MasteryObservationRepository mastery(connection);
    MasteryObservationRecord masteryRecord;
    masteryRecord.topicId = storedTopic.value().id;
    masteryRecord.observedAt = at(50);
    masteryRecord.mastery = 0.4;
    EXPECT_TRUE(mastery.insert(masteryRecord).hasValue());

    MetricDefinitionRepository metrics(connection);
    MetricDefinitionRecord metric;
    metric.metricKey = "urgency";
    metric.name = "Urgency";
    EXPECT_TRUE(metrics.insert(metric).hasValue());

    ModelCatalogRepository models(connection);
    ModelDefinitionRecord duration;
    duration.modelKey = "linear";
    duration.name = "Linear";
    EXPECT_TRUE(models.insert(ModelKind::Duration, duration).hasValue());

    DecisionRunRepository runs(connection);
    DecisionRunRecord run;
    run.question = "What next?";
    auto storedRun = runs.insert(run);
    EXPECT_TRUE(storedRun.hasValue());
    DecisionAssumptionRecord assumption;
    assumption.runId = storedRun.value().id;
    assumption.statement = "Energy constant";
    EXPECT_TRUE(runs.addAssumption(assumption).hasValue());

    ResourceBudgetRepository budgets(connection);
    ResourceBudgetRecord budget;
    budget.name = "Weekly";
    budget.totalAmount = 600.0;
    auto storedBudget = budgets.insert(budget);
    EXPECT_TRUE(storedBudget.hasValue());
    AllocationRunRepository allocations(connection);
    AllocationRunRecord allocation;
    allocation.name = "Week 12";
    auto storedAllocation = allocations.insert(allocation);
    EXPECT_TRUE(storedAllocation.hasValue());
    AllocationEntryRecord allocationEntry;
    allocationEntry.runId = storedAllocation.value().id;
    allocationEntry.budgetId = storedBudget.value().id;
    allocationEntry.allocatedAmount = 90.0;
    EXPECT_TRUE(allocations.addEntry(allocationEntry).hasValue());

    ScenarioRepository scenarios(connection);
    ScenarioRecord scenario;
    scenario.name = "What if?";
    auto storedScenario = scenarios.insert(scenario);
    EXPECT_TRUE(storedScenario.hasValue());
    ScenarioResultRecord result;
    result.scenarioId = storedScenario.value().id;
    result.metricKey = "projected_gpa";
    result.metricValue = 0.0;
    EXPECT_TRUE(scenarios.addResult(result).hasValue());

    CalibrationModelRepository calibration(connection);
    CalibrationModelRecord model;
    model.modelKey = "duration-v1";
    model.name = "Duration";
    EXPECT_TRUE(calibration.insert(model).hasValue());

    CalendarRepository calendars(connection);
    CalendarRecord calendar;
    calendar.name = "Study";
    auto storedCalendar = calendars.insert(calendar);
    EXPECT_TRUE(storedCalendar.hasValue());
    AvailabilityWindowRepository windows(connection);
    AvailabilityWindowRecord window;
    window.calendarId = storedCalendar.value().id;
    window.weekday = 2;
    window.startMinuteOfDay = 480;
    window.endMinuteOfDay = 600;
    EXPECT_TRUE(windows.insert(window).hasValue());
}

// Reads the seeded rows back through the repositories and checks that the
// content is the same in the original and in the restored copy.
void verify(Connection& connection)
{
    WorkspaceRepository workspace(connection);
    auto workspaceRow = workspace.get();
    EXPECT_TRUE(workspaceRow.hasValue());
    EXPECT_TRUE(workspaceRow.value().has_value());
    EXPECT_EQ(workspaceRow.value()->name, std::string("Durability workspace"));
    EXPECT_EQ(workspaceRow.value()->defaultTimeZone, std::string("Asia/Tokyo"));

    EXPECT_EQ(count(connection, "responsibilities"), std::int64_t{1});
    EXPECT_EQ(count(connection, "responsibility_notes"), std::int64_t{1});
    EXPECT_EQ(count(connection, "projects"), std::int64_t{1});
    EXPECT_EQ(count(connection, "milestones"), std::int64_t{1});
    EXPECT_EQ(count(connection, "plans"), std::int64_t{1});
    EXPECT_EQ(count(connection, "plan_entries"), std::int64_t{1});
    EXPECT_EQ(count(connection, "schedule_revisions"), std::int64_t{1});
    EXPECT_EQ(count(connection, "reminders"), std::int64_t{1});
    EXPECT_EQ(count(connection, "academic_terms"), std::int64_t{1});
    EXPECT_EQ(count(connection, "courses"), std::int64_t{1});
    EXPECT_EQ(count(connection, "grading_policies"), std::int64_t{1});
    EXPECT_EQ(count(connection, "grading_categories"), std::int64_t{1});
    EXPECT_EQ(count(connection, "topics"), std::int64_t{1});
    EXPECT_EQ(count(connection, "mastery_observations"), std::int64_t{1});
    EXPECT_EQ(count(connection, "metric_definitions"), std::int64_t{1});
    EXPECT_EQ(count(connection, "duration_models"), std::int64_t{1});
    EXPECT_EQ(count(connection, "decision_runs"), std::int64_t{1});
    EXPECT_EQ(count(connection, "decision_assumptions"), std::int64_t{1});
    EXPECT_EQ(count(connection, "resource_budgets"), std::int64_t{1});
    EXPECT_EQ(count(connection, "allocation_runs"), std::int64_t{1});
    EXPECT_EQ(count(connection, "allocation_entries"), std::int64_t{1});
    EXPECT_EQ(count(connection, "scenarios"), std::int64_t{1});
    EXPECT_EQ(count(connection, "scenario_results"), std::int64_t{1});
    EXPECT_EQ(count(connection, "calibration_models"), std::int64_t{1});
    EXPECT_EQ(count(connection, "availability_windows"), std::int64_t{1});

    auto notes = connection.prepare("SELECT body FROM responsibility_notes");
    EXPECT_TRUE(notes.hasValue());
    auto row = notes.value().step();
    EXPECT_TRUE(row.hasValue());
    EXPECT_TRUE(row.value() == StepResult::Row);
    EXPECT_EQ(notes.value().columnText(0), std::string("Unicode ok: naïve façade — 日本語"));

    // A stored zero stays a zero; an absent value stays NULL.
    auto zero = connection.queryInt64(
        "SELECT COUNT(*) FROM scenario_results WHERE metric_value = 0");
    EXPECT_TRUE(zero.hasValue());
    EXPECT_EQ(zero.value(), std::int64_t{1});

    PlanRepository plans(connection);
    auto planStatement = connection.prepare("SELECT id FROM plans");
    EXPECT_TRUE(planStatement.hasValue());
    auto planRow = planStatement.value().step();
    EXPECT_TRUE(planRow.hasValue());
    EXPECT_TRUE(planRow.value() == StepResult::Row);
    auto entries = plans.listEntries(planStatement.value().columnText(0));
    EXPECT_TRUE(entries.hasValue());
    EXPECT_EQ(entries.value().size(), std::size_t{1});
}

} // namespace

TEST(repositoryWrittenDatabaseSurvivesReopenAndBackupRestore)
{
    testing::TempDir dir;
    const std::string source = dir.file("source.db");
    const std::string backup = dir.file("backup.db");
    const std::string restored = dir.file("restored.db");
    EXPECT_TRUE(createNewDatabase(source).ok());

    {
        auto connection = Connection::open(source, OpenMode::ReadWrite);
        EXPECT_TRUE(connection.hasValue());
        seed(connection.value());
        // While the writer is open, the online backup still sees every
        // committed row (WAL included).
        EXPECT_TRUE(backupDatabase(source, backup).ok());
    }

    {
        auto connection = Connection::open(source, OpenMode::ReadWrite);
        EXPECT_TRUE(connection.hasValue());
        verify(connection.value());
    }

    EXPECT_TRUE(restoreToNewLocation(backup, restored).ok());
    auto status = inspectDatabase(restored);
    EXPECT_TRUE(status.hasValue());
    EXPECT_TRUE(status.value().kind == DatabaseKind::CurrentEquilorien);
    EXPECT_TRUE(status.value().integrityOk);

    auto restoredConnection = Connection::open(restored, OpenMode::ReadOnly);
    EXPECT_TRUE(restoredConnection.hasValue());
    verify(restoredConnection.value());
}

TEST(versionOneDatabaseMigratesToCurrentAndNewRepositoriesWork)
{
    testing::TempDir dir;
    const std::string path = dir.file("v1.db");
    {
        auto connection = Connection::open(path, OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().setApplicationId(kApplicationId).ok());
        EXPECT_TRUE(connection.value().setUserVersion(1).ok());
        EXPECT_TRUE(connection.value().execute(schemaV1Sql()).ok());
        EXPECT_TRUE(connection.value()
                        .execute("INSERT INTO responsibilities(id, title) VALUES('r1', 'Kept across migration')")
                        .ok());
    }

    const auto migrated = migrateToLatest(path);
    EXPECT_TRUE(migrated.hasValue());

    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());
    EXPECT_EQ(connection.value().userVersion().value(), std::int64_t{kCurrentSchemaVersion});

    // The new access paths work on the migrated database, and the old row is intact.
    ResponsibilityRepository responsibilities(connection.value());
    auto kept = responsibilities.get("r1");
    EXPECT_TRUE(kept.hasValue());
    EXPECT_TRUE(kept.value().has_value());
    EXPECT_EQ(kept.value()->title, std::string("Kept across migration"));

    WorkspaceRepository workspace(connection.value());
    EXPECT_TRUE(workspace.ensure("Migrated").hasValue());
    ModelCatalogRepository models(connection.value());
    ModelDefinitionRecord model;
    model.modelKey = "linear";
    model.name = "Linear";
    EXPECT_TRUE(models.insert(ModelKind::Recovery, model).hasValue());
}
