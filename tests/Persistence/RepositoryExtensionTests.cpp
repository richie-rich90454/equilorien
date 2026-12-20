#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Statement.h"

#include "Core/Uuid.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <chrono>
#include <stdexcept>
#include <utility>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

core::Instant at(std::int64_t seconds)
{
    return core::Instant{std::chrono::seconds{seconds}};
}

// Fresh database + open connection for one test.
class Fixture {
public:
    Fixture()
    {
        path_ = dir_.file("repository.db");
        if (!createNewDatabase(path_).ok()) {
            throw std::runtime_error("could not create the test database");
        }
        auto opened = Connection::open(path_, OpenMode::ReadWrite);
        if (!opened) {
            throw std::runtime_error(opened.error().describe());
        }
        connection_ = std::move(opened.value());
    }

    Connection& connection() { return connection_; }

private:
    testing::TempDir dir_;
    std::string path_;
    Connection connection_;
};

std::string insertResponsibility(Connection& connection)
{
    ResponsibilityRepository repository(connection);
    ResponsibilityRecord record;
    record.title = "Parent responsibility";
    auto inserted = repository.insert(record);
    if (!inserted) {
        throw std::runtime_error(inserted.error().describe());
    }
    return inserted.value().id;
}

std::string insertCourse(Connection& connection)
{
    CourseRepository repository(connection);
    CourseRecord record;
    record.code = "CS-101";
    record.title = "Computer Science";
    auto inserted = repository.insert(record);
    if (!inserted) {
        throw std::runtime_error(inserted.error().describe());
    }
    return inserted.value().id;
}

} // namespace

TEST(responsibilityMetricUpsertKeepsNullDistinctFromZero)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string responsibilityId = insertResponsibility(connection);

    ResponsibilityMetricRepository metrics(connection);

    ResponsibilityMetricRecord record;
    record.responsibilityId = responsibilityId;
    record.metricKey = "importance";
    record.textValue = "high";
    record.unit = "score";
    record.availability = "declared";
    record.provenanceAuthor = "ada";
    record.modelVersion = "m1";
    record.observedAt = at(1'700'000'000);

    auto first = metrics.upsert(record);
    EXPECT_TRUE(first.hasValue());
    EXPECT_EQ(first.value().revision, std::int64_t{1});
    EXPECT_FALSE(first.value().numericValue.has_value());
    EXPECT_TRUE(first.value().textValue.has_value());
    EXPECT_EQ(first.value().textValue.value(), std::string("high"));

    // Same key, now measured as exactly zero: same row, revision bumped, and
    // the value is 0.0 - not "missing".
    ResponsibilityMetricRecord zero = first.value();
    zero.numericValue = 0.0;
    zero.textValue.reset();
    zero.overridden = true;
    auto second = metrics.upsert(zero);
    EXPECT_TRUE(second.hasValue());
    EXPECT_EQ(second.value().id, first.value().id);
    EXPECT_EQ(second.value().revision, std::int64_t{2});
    EXPECT_TRUE(second.value().numericValue.has_value());
    EXPECT_EQ(second.value().numericValue.value(), 0.0);
    EXPECT_TRUE(second.value().overridden);

    auto listed = metrics.listForResponsibility(responsibilityId);
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value().size(), std::size_t{1});

    // Foreign key: a metric for a responsibility that does not exist fails.
    ResponsibilityMetricRecord orphan;
    orphan.responsibilityId = core::generateUuidV4();
    orphan.metricKey = "urgency";
    EXPECT_FALSE(metrics.upsert(orphan).hasValue());

    EXPECT_TRUE(metrics.remove(first.value().id).ok());
    EXPECT_FALSE(metrics.remove(first.value().id).ok());
}

TEST(assessmentAndGradeRepositoriesRoundTrip)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string courseId = insertCourse(connection);

    AssessmentRepository assessments(connection);
    AssessmentRecord assessment;
    assessment.courseId = courseId;
    assessment.title = "Pruefung - 日本語";
    assessment.kind = "exam";
    assessment.classification = "summative";
    assessment.category = "midterm";
    assessment.dueAt = at(1'700'100'000);
    assessment.weight = 0.4;
    assessment.expectedPercentage = 70.0;
    assessment.targetPercentage = 85.0;
    assessment.ceilingPercentage = 100.0;
    assessment.preparationMinutes = 120;

    auto inserted = assessments.insert(assessment);
    EXPECT_TRUE(inserted.hasValue());
    EXPECT_FALSE(inserted.value().preparedness.has_value());
    const std::string assessmentId = inserted.value().id;

    auto fetched = assessments.get(assessmentId);
    EXPECT_TRUE(fetched.hasValue());
    EXPECT_TRUE(fetched.value().has_value());
    EXPECT_EQ(fetched.value()->title, std::string("Pruefung - 日本語"));
    EXPECT_FALSE(fetched.value()->preparedness.has_value());

    auto byCourse = assessments.listByCourse(courseId);
    EXPECT_TRUE(byCourse.hasValue());
    EXPECT_EQ(byCourse.value().size(), std::size_t{1});

    AssessmentRecord changed = inserted.value();
    changed.preparedness = 0.75;
    changed.status = "in_progress";
    EXPECT_TRUE(assessments.update(changed).ok());

    // Stale revision must be rejected.
    auto stale = assessments.update(inserted.value());
    EXPECT_FALSE(stale.ok());
    EXPECT_TRUE(stale.error().code == core::ErrorCode::Conflict);

    GradeRecordRepository grades(connection);
    GradeRecordRecord grade;
    grade.courseId = courseId;
    grade.assessmentId = assessmentId;
    grade.pointsEarned = 17.0;
    grade.pointsPossible = 20.0;
    grade.recordedAt = at(1'700'200'000);
    auto firstGrade = grades.insert(grade);
    EXPECT_TRUE(firstGrade.hasValue());

    GradeRecordRecord second = grade;
    second.pointsEarned = 18.0;
    second.percentage = 90.0;
    second.recordedAt = at(1'700'300'000);
    EXPECT_TRUE(grades.insert(second).hasValue());

    auto recorded = grades.listRecordedByCourse(courseId);
    EXPECT_TRUE(recorded.hasValue());
    EXPECT_EQ(recorded.value().size(), std::size_t{2});
    EXPECT_EQ(recorded.value()[0].recordedAt, at(1'700'200'000));
    EXPECT_FALSE(recorded.value()[0].percentage.has_value());
    EXPECT_TRUE(recorded.value()[1].percentage.has_value());

    EXPECT_TRUE(grades.remove(firstGrade.value().id).ok());
    EXPECT_TRUE(assessments.archive(assessmentId).ok());
    auto archived = assessments.get(assessmentId);
    EXPECT_TRUE(archived.hasValue());
    EXPECT_TRUE(archived.value().has_value());
    EXPECT_TRUE(archived.value()->archivedAt.has_value());
}

TEST(scenarioChangesReplaceIsTransactional)
{
    Fixture fixture;
    Connection& connection = fixture.connection();

    ScenarioRepository scenarios(connection);
    ScenarioRecord scenario;
    scenario.name = "What if I drop the course";
    scenario.description = "baseline";
    scenario.baselineRevision = 7;
    auto created = scenarios.insert(scenario);
    EXPECT_TRUE(created.hasValue());
    const std::string scenarioId = created.value().id;

    ScenarioChangeRepository changes(connection);
    ScenarioChangeRecord change;
    change.scenarioId = scenarioId;
    change.entityKind = "responsibility";
    change.entityId = core::generateUuidV4();
    change.fieldName = "deadline";
    change.oldValue = std::optional<std::string>{"100"};
    change.newValue = std::optional<std::string>{"200"};
    change.valueKind = "integer";
    EXPECT_TRUE(changes.insert(change).hasValue());

    auto initially = changes.listForScenario(scenarioId);
    EXPECT_TRUE(initially.hasValue());
    EXPECT_EQ(initially.value().size(), std::size_t{1});

    std::vector<ScenarioChangeRecord> replacement(2);
    replacement[0].entityKind = "course";
    replacement[0].entityId = core::generateUuidV4();
    replacement[0].newValue = std::optional<std::string>{"A"};
    replacement[1].entityKind = "course";
    replacement[1].entityId = core::generateUuidV4();
    replacement[1].newValue = std::optional<std::string>{"B"};
    EXPECT_TRUE(changes.replaceForScenario(scenarioId, replacement).ok());

    auto replaced = changes.listForScenario(scenarioId);
    EXPECT_TRUE(replaced.hasValue());
    EXPECT_EQ(replaced.value().size(), std::size_t{2});

    // A failing batch (duplicate primary key) must not leave a half-replaced set.
    std::vector<ScenarioChangeRecord> broken(2);
    broken[0].id = "00000000-0000-4000-8000-000000000001";
    broken[0].entityKind = "x";
    broken[0].entityId = "y";
    broken[1] = broken[0];
    EXPECT_FALSE(changes.replaceForScenario(scenarioId, broken).ok());

    auto intact = changes.listForScenario(scenarioId);
    EXPECT_TRUE(intact.hasValue());
    EXPECT_EQ(intact.value().size(), std::size_t{2});
    // Both rows share a created_at second, so the documented (created_at, id)
    // ordering is not insertion order. Assert the surviving set, not a row order.
    std::vector<std::string> intactValues;
    for (const auto& record : intact.value()) {
        intactValues.push_back(record.newValue.value_or(""));
    }
    std::sort(intactValues.begin(), intactValues.end());
    EXPECT_EQ(intactValues[0], std::string("A"));
    EXPECT_EQ(intactValues[1], std::string("B"));

    // Metadata-only duplicate, rename with optimistic revision, discard.
    auto copy = scenarios.duplicate(scenarioId);
    EXPECT_TRUE(copy.hasValue());
    EXPECT_EQ(copy.value().name, std::string("What if I drop the course (copy)"));
    auto copyChanges = changes.listForScenario(copy.value().id);
    EXPECT_TRUE(copyChanges.hasValue());
    EXPECT_EQ(copyChanges.value().size(), std::size_t{0});

    EXPECT_FALSE(scenarios.rename(scenarioId, "renamed", 99).ok());
    EXPECT_TRUE(scenarios.rename(scenarioId, "renamed", 1).ok());
    auto renamed = scenarios.get(scenarioId);
    EXPECT_TRUE(renamed.hasValue());
    EXPECT_EQ(renamed.value()->name, std::string("renamed"));

    EXPECT_TRUE(scenarios.discard(scenarioId).ok());
    auto gone = scenarios.get(scenarioId);
    EXPECT_TRUE(gone.hasValue());
    EXPECT_FALSE(gone.value().has_value());
    auto cascaded = changes.listForScenario(scenarioId);
    EXPECT_TRUE(cascaded.hasValue());
    EXPECT_EQ(cascaded.value().size(), std::size_t{0});
}

TEST(participantAvailabilityOverlap)
{
    Fixture fixture;
    Connection& connection = fixture.connection();

    ParticipantRepository participants(connection);
    ParticipantRecord first;
    first.name = "Ada";
    first.email = "ada@example.test";
    first.timeZone = "Europe/Berlin";
    first.capacityMinutes = 600;
    auto insertedFirst = participants.insert(first);
    EXPECT_TRUE(insertedFirst.hasValue());
    EXPECT_EQ(insertedFirst.value().revision, std::int64_t{1});

    ParticipantRecord second;
    second.name = "Grace";
    auto insertedSecond = participants.insert(second);
    EXPECT_TRUE(insertedSecond.hasValue());

    // Optimistic update on participants.
    ParticipantRecord changed = insertedFirst.value();
    changed.capacityMinutes = 900;
    EXPECT_TRUE(participants.update(changed).ok());
    auto stale = participants.update(insertedFirst.value());
    EXPECT_FALSE(stale.ok());
    EXPECT_TRUE(stale.error().code == core::ErrorCode::Conflict);

    ParticipantAvailabilityRepository availability(connection);
    auto addWindow = [&](const std::string& participantId, std::int64_t start, std::int64_t end,
                         const char* privacy) {
        ParticipantAvailabilityRecord window;
        window.participantId = participantId;
        window.startsAt = at(start);
        window.endsAt = at(end);
        window.privacy = privacy;
        window.confirmedAt = at(start + 10);
        return availability.insert(window);
    };

    auto w1 = addWindow(insertedFirst.value().id, 100, 200, "private");
    EXPECT_TRUE(w1.hasValue());
    EXPECT_TRUE(addWindow(insertedFirst.value().id, 300, 400, "public").hasValue());
    EXPECT_TRUE(addWindow(insertedSecond.value().id, 150, 250, "shared").hasValue());

    auto overlapOne = availability.listOverlapping(at(120), at(180));
    EXPECT_TRUE(overlapOne.hasValue());
    EXPECT_EQ(overlapOne.value().size(), std::size_t{2});
    EXPECT_EQ(overlapOne.value()[0].startsAt, at(100));

    // Half-open intervals: [100,200) does not overlap [200,300).
    auto overlapTwo = availability.listOverlapping(at(200), at(300));
    EXPECT_TRUE(overlapTwo.hasValue());
    EXPECT_EQ(overlapTwo.value().size(), std::size_t{1});
    EXPECT_EQ(overlapTwo.value()[0].startsAt, at(150));

    ParticipantAvailabilityRecord edited = w1.value();
    edited.privacy = "public";
    EXPECT_TRUE(availability.update(edited).ok());
    auto staleWindow = availability.update(w1.value());
    EXPECT_FALSE(staleWindow.ok());
    EXPECT_TRUE(staleWindow.error().code == core::ErrorCode::Conflict);

    EXPECT_TRUE(availability.remove(w1.value().id).ok());
    EXPECT_FALSE(availability.remove(w1.value().id).ok());
}

TEST(sessionRangeQueriesAndEffortTotals)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string responsibilityId = insertResponsibility(connection);

    PlannedSessionRepository planned(connection);
    PlannedSessionRecord plan;
    plan.responsibilityId = responsibilityId;
    plan.startsAt = at(1000);
    plan.endsAt = at(2000);
    plan.plannedMinutes = 60;
    auto insertedPlan = planned.insert(plan);
    EXPECT_TRUE(insertedPlan.hasValue());

    auto inRange = planned.listInRange(at(1500), at(2500));
    EXPECT_TRUE(inRange.hasValue());
    EXPECT_EQ(inRange.value().size(), std::size_t{1});
    auto outside = planned.listInRange(at(2000), at(3000));
    EXPECT_TRUE(outside.hasValue());
    EXPECT_EQ(outside.value().size(), std::size_t{0});

    ActualSessionRepository actual(connection);
    ActualSessionRecord finished;
    finished.responsibilityId = responsibilityId;
    finished.plannedSessionId = insertedPlan.value().id;
    finished.startedAt = at(1000);
    finished.endedAt = at(1600);
    finished.minutes = 30;
    auto insertedFinished = actual.insert(finished);
    EXPECT_TRUE(insertedFinished.hasValue());

    ActualSessionRecord running;
    running.responsibilityId = responsibilityId;
    running.startedAt = at(1700); // still open
    running.minutes = 15;
    EXPECT_TRUE(actual.insert(running).hasValue());

    ActualSessionRecord later;
    later.responsibilityId = responsibilityId;
    later.startedAt = at(5000);
    later.endedAt = at(5600);
    later.minutes = 45;
    EXPECT_TRUE(actual.insert(later).hasValue());

    auto sessions = actual.listInRange(at(1500), at(2500));
    EXPECT_TRUE(sessions.hasValue());
    EXPECT_EQ(sessions.value().size(), std::size_t{2});

    auto totals = actual.effortTotals(at(0), at(3000));
    EXPECT_TRUE(totals.hasValue());
    EXPECT_EQ(totals.value().totalMinutes, std::int64_t{45});
    EXPECT_EQ(totals.value().sessionCount, std::int64_t{2});

    ActualSessionRecord changed = insertedFinished.value();
    changed.outcome = "completed";
    changed.progressFraction = 1.0;
    EXPECT_TRUE(actual.update(changed).ok());
    auto stale = actual.update(insertedFinished.value());
    EXPECT_FALSE(stale.ok());
    EXPECT_TRUE(stale.error().code == core::ErrorCode::Conflict);

    // Deleting the planned session keeps the actual one, nulling its link.
    EXPECT_TRUE(planned.remove(insertedPlan.value().id).ok());
    auto orphaned = actual.get(insertedFinished.value().id);
    EXPECT_TRUE(orphaned.hasValue());
    EXPECT_TRUE(orphaned.value().has_value());
    EXPECT_FALSE(orphaned.value()->plannedSessionId.has_value());
}

TEST(decisionRunWithResults)
{
    Fixture fixture;
    Connection& connection = fixture.connection();

    DecisionRunRepository runs(connection);
    DecisionRunRecord run;
    run.question = "Which course first?";
    run.objective = "max_expected_grade";
    run.modelVersion = "2026.1";
    run.assumptionsJson = R"({"hours_per_week": 20})";
    auto inserted = runs.insert(run);
    EXPECT_TRUE(inserted.hasValue());
    const std::string runId = inserted.value().id;

    DecisionResultRepository results(connection);
    DecisionResultRecord first;
    first.runId = runId;
    first.optionLabel = "Algorithms";
    first.score = 0.9;
    first.scoreRank = 1;
    first.rationale = "highest expected grade";
    auto firstResult = results.insert(first);
    EXPECT_TRUE(firstResult.hasValue());
    EXPECT_FALSE(firstResult.value().optionId.empty());

    DecisionResultRecord second;
    second.runId = runId;
    second.optionLabel = "Databases";
    second.score = 0.7;
    second.scoreRank = 2;
    EXPECT_TRUE(results.insert(second).hasValue());

    auto listed = results.listByRun(runId);
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value().size(), std::size_t{2});
    EXPECT_EQ(listed.value()[0].scoreRank.value(), std::int64_t{1});

    // Same option twice is rejected by the unique (run, option) constraint.
    DecisionResultRecord duplicate;
    duplicate.runId = runId;
    duplicate.optionId = firstResult.value().optionId;
    EXPECT_FALSE(results.insert(duplicate).hasValue());

    DecisionRunRecord changed = inserted.value();
    changed.status = "completed";
    EXPECT_TRUE(runs.update(changed).ok());
    auto stale = runs.update(inserted.value());
    EXPECT_FALSE(stale.ok());
    EXPECT_TRUE(stale.error().code == core::ErrorCode::Conflict);

    EXPECT_TRUE(runs.remove(runId).ok());
    auto cascaded = results.listByRun(runId);
    EXPECT_TRUE(cascaded.hasValue());
    EXPECT_EQ(cascaded.value().size(), std::size_t{0});
}

TEST(calibrationProposalStateTransitions)
{
    Fixture fixture;
    Connection& connection = fixture.connection();

    const std::string modelId = core::generateUuidV4();
    EXPECT_TRUE(connection
                    .execute("INSERT INTO calibration_models(id, model_key, name) VALUES('"
                             + modelId + "', 'duration', 'Duration calibration')")
                    .ok());

    DurationObservationRepository observations(connection);
    DurationObservationRecord observation;
    observation.contextKey = "writing";
    observation.observedMinutes = 42.5;
    observation.observedAt = at(1'700'000'000);
    auto firstObservation = observations.insert(observation);
    EXPECT_TRUE(firstObservation.hasValue());

    DurationObservationRecord second = observation;
    second.contextKey = "review";
    second.observedMinutes = 12.0;
    second.observedAt = at(1'700'000'500);
    EXPECT_TRUE(observations.insert(second).hasValue());

    auto all = observations.listForResponsibility();
    EXPECT_TRUE(all.hasValue());
    EXPECT_EQ(all.value().size(), std::size_t{2});
    EXPECT_EQ(all.value()[0].contextKey, std::string("writing")); // observed_at order

    CalibrationProposalRepository proposals(connection);
    CalibrationProposalRecord proposal;
    proposal.calibrationModelId = modelId;
    proposal.payload = R"({"factor": 1.1})";
    proposal.rationale = "observations run long";
    proposal.supportingObservationIds = "[\"" + firstObservation.value().id + "\"]";
    auto inserted = proposals.insert(proposal);
    EXPECT_TRUE(inserted.hasValue());
    EXPECT_EQ(inserted.value().status, std::string("proposed"));
    EXPECT_EQ(inserted.value().revision, std::int64_t{1});

    CalibrationProposalRecord submitted = inserted.value();
    submitted.status = "submitted";
    EXPECT_TRUE(proposals.update(submitted).ok());

    // The submitted copy now carries revision 2; the original is stale.
    auto reread = proposals.get(inserted.value().id);
    EXPECT_TRUE(reread.hasValue());
    EXPECT_TRUE(reread.value().has_value());
    EXPECT_EQ(reread.value()->revision, std::int64_t{2});

    CalibrationProposalRecord stale = inserted.value();
    stale.status = "accepted";
    auto conflict = proposals.update(stale);
    EXPECT_FALSE(conflict.ok());
    EXPECT_TRUE(conflict.error().code == core::ErrorCode::Conflict);

    CalibrationProposalRecord accepted = reread.value().value();
    accepted.status = "accepted";
    EXPECT_TRUE(proposals.update(accepted).ok());

    auto byModel = proposals.listByModel(modelId);
    EXPECT_TRUE(byModel.hasValue());
    EXPECT_EQ(byModel.value().size(), std::size_t{1});
    EXPECT_EQ(byModel.value()[0].status, std::string("accepted"));

    EXPECT_TRUE(proposals.remove(accepted.id).ok());
    EXPECT_FALSE(proposals.remove(accepted.id).ok());
}

TEST(unicodeTextRoundTripsThroughRepositories)
{
    Fixture fixture;
    Connection& connection = fixture.connection();

    ParticipantRepository participants(connection);
    ParticipantRecord participant;
    participant.name = "Zoë Ångström 日本語 🚀";
    participant.timeZone = "Asia/Tokyo";
    auto inserted = participants.insert(participant);
    EXPECT_TRUE(inserted.hasValue());

    auto fetched = participants.get(inserted.value().id);
    EXPECT_TRUE(fetched.hasValue());
    EXPECT_TRUE(fetched.value().has_value());
    EXPECT_EQ(fetched.value()->name, std::string("Zoë Ångström 日本語 🚀"));
    EXPECT_EQ(fetched.value()->timeZone, std::string("Asia/Tokyo"));
}

TEST(calendarEventExternalIdentityRoundTripsAndLookupIsScoped)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    CalendarEventRepository repository(connection);
    const std::string calendarId = defaultCalendarId(connection).value();

    CalendarEventRecord record;
    record.calendarId = calendarId;
    record.title = "Lecture";
    record.startsAt = at(1'700'000'000);
    record.endsAt = at(1'700'003'600);
    record.externalUid = "uid-1@example.test";
    record.externalRecurrenceId = "20260110T090000Z";
    record.externalSequence = 3;
    record.externalLastModified = "20260101T000000Z";
    record.externalDtstamp = "20260101T000100Z";
    record.externalSource = "timetable.ics";

    auto inserted = repository.insert(record);
    EXPECT_TRUE(inserted.hasValue());
    if (!inserted.hasValue()) {
        return;
    }
    EXPECT_EQ(inserted.value().externalUid, std::string("uid-1@example.test"));
    EXPECT_EQ(inserted.value().externalSequence, std::int64_t{3});

    auto found = repository.findByExternalIdentity(calendarId, "uid-1@example.test", "20260110T090000Z");
    EXPECT_TRUE(found.hasValue());
    if (found.hasValue()) {
        EXPECT_TRUE(found.value().has_value());
        EXPECT_EQ(found.value()->externalSource, std::string("timetable.ics"));
    }

    // The recurrence id is part of the identity: the master event is distinct.
    auto master = repository.findByExternalIdentity(calendarId, "uid-1@example.test", "");
    EXPECT_TRUE(master.hasValue());
    if (master.hasValue()) {
        EXPECT_FALSE(master.value().has_value());
    }

    // A different calendar never matches.
    auto other = repository.findByExternalIdentity("no-such-calendar", "uid-1@example.test", "20260110T090000Z");
    EXPECT_TRUE(other.hasValue());
    if (other.hasValue()) {
        EXPECT_FALSE(other.value().has_value());
    }

    // The unique identity index rejects a second live row with the same key.
    CalendarEventRecord duplicate = record;
    duplicate.id.clear();
    const auto rejected = repository.insert(duplicate);
    EXPECT_FALSE(rejected.hasValue());
}

TEST(calendarEventUpdatePersistsExternalRevisionFields)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    CalendarEventRepository repository(connection);

    CalendarEventRecord record;
    record.title = "Original";
    record.startsAt = at(1'700'000'000);
    record.endsAt = at(1'700'003'600);
    record.externalUid = "uid-2";
    auto inserted = repository.insert(record);
    EXPECT_TRUE(inserted.hasValue());
    if (!inserted.hasValue()) {
        return;
    }

    CalendarEventRecord updated = inserted.value();
    updated.title = "Revised";
    updated.externalSequence = 2;
    updated.externalLastModified = "20260202T000000Z";
    EXPECT_TRUE(repository.update(updated).ok());

    auto reread = repository.get(inserted.value().id);
    EXPECT_TRUE(reread.hasValue());
    if (reread.hasValue() && reread.value().has_value()) {
        EXPECT_EQ(reread.value()->title, std::string("Revised"));
        EXPECT_EQ(reread.value()->externalSequence, std::int64_t{2});
        EXPECT_EQ(reread.value()->externalLastModified, std::string("20260202T000000Z"));
    }
}

TEST(benefitModelRepositoryRoundTripsAndKeepsKeysUnique)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    BenefitModelRepository repository(connection);

    BenefitModelRecord record;
    record.modelKey = "preparation";
    record.name = "Preparation benefit";
    record.description = "linear then diminishing";
    record.formula = "{\"kind\":\"preparation\",\"pointsPerHour\":12}";
    auto inserted = repository.insert(record);
    EXPECT_TRUE(inserted.hasValue());
    if (!inserted.hasValue()) {
        return;
    }
    EXPECT_FALSE(inserted.value().id.empty());

    auto byKey = repository.findByKey("preparation");
    EXPECT_TRUE(byKey.hasValue());
    EXPECT_TRUE(byKey.value().has_value());
    if (byKey.value().has_value()) {
        EXPECT_EQ(byKey.value()->id, inserted.value().id);
        EXPECT_EQ(byKey.value()->formula, record.formula);
    }

    // A second row with the same key is rejected by the unique index.
    BenefitModelRecord duplicate;
    duplicate.modelKey = "preparation";
    duplicate.name = "Another";
    EXPECT_FALSE(repository.insert(duplicate).hasValue());

    BenefitModelRecord edited = inserted.value();
    edited.name = "Preparation v2";
    edited.formula = "{\"kind\":\"preparation\",\"pointsPerHour\":24}";
    EXPECT_TRUE(repository.update(edited).ok());
    auto listed = repository.list();
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value().size(), std::size_t{1});
    if (listed.hasValue() && !listed.value().empty()) {
        EXPECT_EQ(listed.value().front().name, std::string("Preparation v2"));
    }

    EXPECT_TRUE(repository.remove(inserted.value().id).ok());
    EXPECT_FALSE(repository.remove(inserted.value().id).ok());
}

TEST(followUpRepositoryTracksStateAndRejectsStaleUpdates)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string responsibilityId = insertResponsibility(connection);
    FollowUpRepository repository(connection);

    FollowUpRecord record;
    record.responsibilityId = responsibilityId;
    record.title = "Ask for the signed form";
    record.dueAt = at(1'800'000'000);
    record.recurrence = "weekly";
    auto inserted = repository.insert(record);
    EXPECT_TRUE(inserted.hasValue());
    if (!inserted.hasValue()) {
        return;
    }
    EXPECT_EQ(inserted.value().state, std::string("pending"));
    EXPECT_EQ(inserted.value().revision, std::int64_t{1});

    auto open = repository.listOpen();
    EXPECT_TRUE(open.hasValue());
    EXPECT_EQ(open.value().size(), std::size_t{1});

    FollowUpRecord acknowledged = inserted.value();
    acknowledged.state = "acknowledged";
    acknowledged.acknowledgedAt = at(1'800'000'100);
    EXPECT_TRUE(repository.update(acknowledged).ok());

    // The stale snapshot is rejected instead of overwriting the newer state.
    FollowUpRecord stale = inserted.value();
    stale.state = "dismissed";
    EXPECT_FALSE(repository.update(stale).ok());

    auto reread = repository.get(inserted.value().id);
    EXPECT_TRUE(reread.hasValue());
    if (reread.hasValue() && reread.value().has_value()) {
        EXPECT_EQ(reread.value()->state, std::string("acknowledged"));
        EXPECT_TRUE(reread.value()->acknowledgedAt.has_value());
        EXPECT_EQ(reread.value()->revision, std::int64_t{2});
    }

    // A follow-up needs an existing responsibility.
    FollowUpRecord orphan;
    orphan.responsibilityId = "00000000-0000-4000-8000-000000000000";
    orphan.dueAt = at(1'800'000'000);
    EXPECT_FALSE(repository.insert(orphan).hasValue());

    EXPECT_TRUE(repository.remove(inserted.value().id).ok());
    EXPECT_FALSE(repository.remove(inserted.value().id).ok());
}
