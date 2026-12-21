#include "TestHarness.h"

#include "Application/AcademicConfiguration.h"
#include "Application/AcademicPlanner.h"
#include "Application/Counterfactual.h"
#include "Application/PlanningPipeline.h"
#include "Application/QuickCapture.h"
#include "Application/UndoStack.h"
#include "Application/Workspace.h"
#include "Core/Uuid.h"
#include "Persistence/Connection.h"
#include "Persistence/Repositories.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>

using namespace equilorien;
using namespace equilorien::application;

namespace {

class CounterCommand : public Command {
public:
    CounterCommand(int& counter, int delta, bool undoable = true)
        : counter_(counter), delta_(delta), undoable_(undoable)
    {}

    [[nodiscard]] std::string label() const override { return "change counter"; }
    [[nodiscard]] bool supportsUndo() const noexcept override { return undoable_; }

    core::Status execute() override
    {
        counter_ += delta_;
        return {};
    }

    core::Status undo() override
    {
        counter_ -= delta_;
        return {};
    }

private:
    int& counter_;
    int delta_;
    bool undoable_;
};

} // namespace

TEST(undo_stack_executes_undoes_and_redoes)
{
    int counter = 0;
    UndoStack stack;
    EXPECT_TRUE(stack.execute(std::make_unique<CounterCommand>(counter, 5)));
    EXPECT_EQ(counter, 5);
    EXPECT_EQ(stack.revision().value(), std::uint64_t{1});
    EXPECT_TRUE(stack.canUndo());

    EXPECT_TRUE(stack.undo());
    EXPECT_EQ(counter, 0);
    EXPECT_TRUE(stack.canRedo());
    EXPECT_EQ(stack.revision().value(), std::uint64_t{2});

    EXPECT_TRUE(stack.redo());
    EXPECT_EQ(counter, 5);
    EXPECT_EQ(stack.revision().value(), std::uint64_t{3});
}

TEST(non_undoable_command_clears_history)
{
    int counter = 0;
    UndoStack stack;
    EXPECT_TRUE(stack.execute(std::make_unique<CounterCommand>(counter, 3)));
    EXPECT_TRUE(stack.canUndo());
    EXPECT_TRUE(stack.execute(std::make_unique<CounterCommand>(counter, 4, false)));
    EXPECT_FALSE(stack.canUndo());
    EXPECT_FALSE(stack.canRedo());
    EXPECT_EQ(counter, 7);
}

TEST(stale_revision_is_rejected)
{
    int counter = 0;
    UndoStack stack;
    const StateRevision prepared = stack.revision();
    EXPECT_TRUE(stack.execute(std::make_unique<CounterCommand>(counter, 1)));
    const auto status = stack.executeIfCurrent(std::make_unique<CounterCommand>(counter, 10), prepared);
    EXPECT_FALSE(status.ok());
    EXPECT_TRUE(status.error().code == core::ErrorCode::StaleResult);
    EXPECT_EQ(counter, 1);
}

TEST(undo_depth_is_bounded)
{
    int counter = 0;
    UndoStack stack(2);
    EXPECT_TRUE(stack.execute(std::make_unique<CounterCommand>(counter, 1)));
    EXPECT_TRUE(stack.execute(std::make_unique<CounterCommand>(counter, 1)));
    EXPECT_TRUE(stack.execute(std::make_unique<CounterCommand>(counter, 1)));
    EXPECT_TRUE(stack.undo());
    EXPECT_TRUE(stack.undo());
    EXPECT_FALSE(stack.canUndo());
}

TEST(quick_capture_extracts_assessment_fields)
{
    const auto draft =
        parseQuickCapture("Chemistry major Thursday, approximately 90 min", core::LocalDate{2026, 12, 19});
    EXPECT_EQ(draft.title, std::string("Chemistry"));
    EXPECT_EQ(draft.typeHint.value_or(""), std::string("major-assessment"));
    EXPECT_EQ(draft.date.value_or(core::LocalDate{}).toIsoString(), std::string("2026-12-24"));
    EXPECT_NEAR(draft.duration.value_or(core::Duration{}).minutes(), 90.0, 1e-9);
}

TEST(quick_capture_keeps_unrecognized_title)
{
    const auto draft = parseQuickCapture("Email research supervisor tomorrow", core::LocalDate{2026, 12, 19});
    EXPECT_EQ(draft.title, std::string("Email research supervisor"));
    EXPECT_EQ(draft.date.value_or(core::LocalDate{}).toIsoString(), std::string("2026-12-20"));
}

TEST(quick_capture_extracts_time_and_duration)
{
    const auto draft = parseQuickCapture("Tutoring Wednesday 16:30 for 60 min", core::LocalDate{2026, 12, 19});
    EXPECT_EQ(draft.title, std::string("Tutoring"));
    EXPECT_EQ(draft.typeHint.value_or(""), std::string("tutoring"));
    EXPECT_EQ(draft.date.value_or(core::LocalDate{}).toIsoString(), std::string("2026-12-23"));
    EXPECT_EQ(draft.time.value_or(core::LocalTime{}).hour, 16);
    EXPECT_EQ(draft.time.value_or(core::LocalTime{}).minute, 30);
    EXPECT_NEAR(draft.duration.value_or(core::Duration{}).minutes(), 60.0, 1e-9);
}

TEST(quick_capture_distinguishes_deadline)
{
    const auto draft = parseQuickCapture("History essay due Friday, 2 hours remaining", core::LocalDate{2026, 12, 19});
    EXPECT_EQ(draft.title, std::string("History"));
    EXPECT_EQ(draft.typeHint.value_or(""), std::string("essay"));
    EXPECT_EQ(draft.deadline.value_or(core::LocalDate{}).toIsoString(), std::string("2026-12-25"));
    EXPECT_FALSE(draft.date.has_value());
    EXPECT_NEAR(draft.duration.value_or(core::Duration{}).minutes(), 120.0, 1e-9);
}

TEST(quick_capture_does_not_invent_fields)
{
    const auto draft = parseQuickCapture("Buy groceries", core::LocalDate{2026, 12, 19});
    EXPECT_EQ(draft.title, std::string("Buy groceries"));
    EXPECT_FALSE(draft.hasRecognizedField());

    const auto phone = parseQuickCapture("Call 5551234", core::LocalDate{2026, 12, 19});
    EXPECT_EQ(phone.title, std::string("Call 5551234"));
    EXPECT_FALSE(phone.time.has_value());
    EXPECT_FALSE(phone.duration.has_value());
}

TEST(quick_capture_parses_clock_time_with_meridiem)
{
    const auto draft = parseQuickCapture("Meeting at 4pm", core::LocalDate{2026, 12, 19});
    EXPECT_EQ(draft.title, std::string("Meeting"));
    EXPECT_EQ(draft.time.value_or(core::LocalTime{}).hour, 16);
}

TEST(workspace_persists_responsibilities_and_preferences)
{
    const std::filesystem::path directory =
        std::filesystem::path("build") / ("workspace-test-" + core::generateUuidV4());
    std::filesystem::create_directories(directory);
    const std::string path = (directory / "workspace.db").string();

    {
        auto created = Workspace::createNew(path);
        EXPECT_TRUE(created.hasValue());
        Workspace& workspace = *created.value();

        responsibilities::Responsibility responsibility;
        responsibility.title = "Chemistry preparation";
        responsibility.typeId = "academic.major-assessment";
        responsibility.deadlineType = responsibilities::DeadlineType::Hard;
        responsibility.deadline = core::Instant(std::chrono::seconds(1'800'000'000));
        responsibility.status = responsibilities::LifecycleState::Active;

        const auto added = workspace.addResponsibility(responsibility);
        EXPECT_TRUE(added.hasValue());
        EXPECT_FALSE(added.value().id.empty());
        EXPECT_EQ(workspace.revision().value(), std::uint64_t{1});

        const auto listed = workspace.listResponsibilities();
        EXPECT_TRUE(listed.hasValue());
        EXPECT_EQ(listed.value().size(), std::size_t{1});
        EXPECT_EQ(listed.value().front().title, std::string("Chemistry preparation"));
        EXPECT_TRUE(listed.value().front().status == responsibilities::LifecycleState::Active);
        EXPECT_TRUE(listed.value().front().deadlineType == responsibilities::DeadlineType::Hard);

        auto modified = listed.value().front();
        modified.title = "Chemistry preparation (revised)";
        EXPECT_TRUE(workspace.updateResponsibility(modified));
        EXPECT_EQ(workspace.revision().value(), std::uint64_t{2});

        EXPECT_TRUE(workspace.setPreference("theme", "dark"));
        EXPECT_EQ(workspace.preference("theme", "light").value(), std::string("dark"));
        EXPECT_EQ(workspace.preference("missing", "fallback").value(), std::string("fallback"));

        persistence::CourseRecord course;
        course.code = "CHEM-AP";
        course.title = "AP Chemistry";
        const auto storedCourse = workspace.addCourse(course);
        EXPECT_TRUE(storedCourse.hasValue());
        EXPECT_FALSE(storedCourse.value().id.empty());

        persistence::CalendarEventRecord event;
        event.title = "Assessment";
        event.startsAt = core::Instant(std::chrono::seconds(1'800'000'000));
        event.endsAt = core::Instant(std::chrono::seconds(1'800'003'600));
        const auto storedEvent = workspace.addEvent(event);
        EXPECT_TRUE(storedEvent.hasValue());
        const auto events = workspace.listEvents(core::Instant(std::chrono::seconds(1'799'000'000)),
                                                 core::Instant(std::chrono::seconds(1'801'000'000)));
        EXPECT_TRUE(events.hasValue());
        EXPECT_EQ(events.value().size(), std::size_t{1});
    }

    {
        auto reopened = Workspace::open(path);
        EXPECT_TRUE(reopened.hasValue());
        const auto listed = reopened.value()->listResponsibilities();
        EXPECT_TRUE(listed.hasValue());
        EXPECT_EQ(listed.value().size(), std::size_t{1});
        EXPECT_EQ(listed.value().front().title, std::string("Chemistry preparation (revised)"));
        EXPECT_EQ(reopened.value()->preference("theme", "light").value(), std::string("dark"));
    }

    {
        auto readOnly = Workspace::open(path, true);
        EXPECT_TRUE(readOnly.hasValue());
        responsibilities::Responsibility responsibility;
        responsibility.title = "Not allowed";
        EXPECT_FALSE(readOnly.value()->addResponsibility(responsibility).hasValue());
    }

    std::filesystem::remove_all(directory);
}

TEST(workspace_refuses_unrelated_sqlite_files)
{
    const std::filesystem::path directory =
        std::filesystem::path("build") / ("workspace-test-" + core::generateUuidV4());
    std::filesystem::create_directories(directory);
    const std::string path = (directory / "other.db").string();
    {
        auto connection = persistence::Connection::open(path, persistence::OpenMode::Create);
        EXPECT_TRUE(connection.hasValue());
        EXPECT_TRUE(connection.value().execute("CREATE TABLE unrelated(value TEXT);").ok());
    }
    const auto opened = Workspace::open(path);
    EXPECT_FALSE(opened.hasValue());
    EXPECT_TRUE(opened.error().code == core::ErrorCode::Validation);
    std::filesystem::remove_all(directory);
}

namespace {

PreparationAssessment diminishingAssessment(const std::string& id, double weight, double tau, int estimatedMinutes)
{
    PreparationAssessment assessment;
    assessment.id = id;
    assessment.title = id;
    assessment.courseWeightPercent = weight;
    assessment.weightAvailability = core::Availability::Known;
    assessment.curve.kind = academics::CurveKind::DiminishingReturns;
    assessment.curve.baseScore = 0.5;
    assessment.curve.maxScore = 1.0;
    assessment.curve.diminishingTauMinutes = tau;
    assessment.estimatedPreparation = core::Duration::fromMinutes(estimatedMinutes);
    return assessment;
}

const PreparationAllocation* allocationFor(const PreparationPlan& plan, const std::string& id)
{
    const auto found = std::find_if(plan.entries.begin(), plan.entries.end(),
                                    [&](const PreparationAllocation& entry) { return entry.assessmentId == id; });
    return found == plan.entries.end() ? nullptr : &*found;
}

} // namespace

TEST(academic_preparation_allocates_by_course_impact)
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(60);

    PreparationAssessment chemistry = diminishingAssessment("chemistry", 18.0, 40.0, 120);
    PreparationAssessment english = diminishingAssessment("english", 8.0, 20.0, 30);
    english.curve.kind = academics::CurveKind::Linear;
    english.curve.baseScore = 0.5;
    english.curve.minutesToMax = 30.0;

    request.assessments = {chemistry, english};
    const PreparationPlan plan = planPreparation(request);

    EXPECT_TRUE(plan.status == core::SolverStatus::ProvenOptimal ||
                plan.status == core::SolverStatus::FeasibleHeuristic);
    EXPECT_EQ(plan.entries.size(), std::size_t{2});

    core::Duration total{};
    for (const auto& entry : plan.entries) {
        total += entry.allocated;
        EXPECT_EQ(entry.allocated.seconds() % 900, std::int64_t{0});
        EXPECT_TRUE(entry.scoreFraction >= entry.baseScoreFraction - 1e-12);
    }
    EXPECT_TRUE(total <= request.availableTime);

    // English reaches its ceiling after 30 minutes and has a steep early slope.
    const PreparationAllocation* englishEntry = allocationFor(plan, "english");
    EXPECT_TRUE(englishEntry != nullptr);
    EXPECT_NEAR(englishEntry->allocated.minutes(), 30.0, 1e-9);
    // Chemistry receives the remaining 30 minutes.
    const PreparationAllocation* chemistryEntry = allocationFor(plan, "chemistry");
    EXPECT_TRUE(chemistryEntry != nullptr);
    EXPECT_NEAR(chemistryEntry->allocated.minutes(), 30.0, 1e-9);
}

TEST(academic_preparation_marks_defaulted_weights)
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(30);
    PreparationAssessment assessment = diminishingAssessment("history", 0.0, 60.0, 90);
    assessment.weightAvailability = core::Availability::Unknown;
    request.assessments = {assessment};

    const PreparationPlan plan = planPreparation(request);
    EXPECT_FALSE(plan.assumptions.empty());
    bool mentionsWeight = false;
    for (const auto& line : plan.assumptions) {
        mentionsWeight = mentionsWeight || line.find("weight") != std::string::npos;
    }
    EXPECT_TRUE(mentionsWeight);
    EXPECT_FALSE(plan.missingInformationPrompts.empty());
    EXPECT_TRUE(allocationFor(plan, "history")->allocated.minutes() > 0.0);
}

TEST(academic_preparation_reports_sacrifices_when_overloaded)
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(15);
    request.assessments = {
        diminishingAssessment("chemistry", 18.0, 40.0, 60),
        diminishingAssessment("history", 20.0, 50.0, 60),
    };
    const PreparationPlan plan = planPreparation(request);
    EXPECT_FALSE(plan.sacrificeNotes.empty());
    bool mentionsShortfall = false;
    for (const auto& line : plan.sacrificeNotes) {
        mentionsShortfall = mentionsShortfall || line.find("shortfall") != std::string::npos;
    }
    EXPECT_TRUE(mentionsShortfall);
}

TEST(academic_preparation_reports_weight_threshold)
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(15);
    request.assessments = {
        diminishingAssessment("dominant", 50.0, 20.0, 120),
        diminishingAssessment("marginal", 1.0, 500.0, 120),
    };
    const PreparationPlan plan = planPreparation(request);
    EXPECT_EQ(allocationFor(plan, "marginal")->allocated.seconds(), std::int64_t{0});
    EXPECT_FALSE(plan.weightThresholds.empty());
    EXPECT_EQ(plan.weightThresholds.front().first, std::string("marginal"));
    EXPECT_TRUE(plan.weightThresholds.front().second > 1.0);
}

TEST(academic_preparation_is_deterministic)
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(75);
    request.assessments = {
        diminishingAssessment("a", 18.0, 40.0, 120),
        diminishingAssessment("b", 8.0, 30.0, 120),
        diminishingAssessment("c", 20.0, 55.0, 120),
    };
    const PreparationPlan first = planPreparation(request);
    const PreparationPlan second = planPreparation(request);
    EXPECT_NEAR(first.objectiveValue, second.objectiveValue, 1e-12);
    EXPECT_EQ(first.entries.size(), second.entries.size());
    for (std::size_t i = 0; i < first.entries.size(); ++i) {
        EXPECT_EQ(first.entries[i].allocated.seconds(), second.entries[i].allocated.seconds());
    }
}

namespace {

PlanningPipelineRequest dayRequest(int availableMinutes, int horizonMinutes)
{
    PlanningPipelineRequest request;
    request.preparation.availableTime = core::Duration::fromMinutes(availableMinutes);
    const core::Instant start(std::chrono::seconds(1'800'000'000));
    request.schedule.horizon =
        core::Interval{start, start + std::chrono::seconds(static_cast<std::int64_t>(horizonMinutes) * 60)};
    request.schedule.availabilityWindows = {request.schedule.horizon};
    return request;
}

core::Duration allocatedTotal(const PreparationPlan& allocation)
{
    core::Duration total{};
    for (const auto& entry : allocation.entries) {
        total += entry.allocated;
    }
    return total;
}

core::Duration scheduledTotal(const scheduling::Plan& plan)
{
    core::Duration total{};
    for (const auto& session : plan.sessions) {
        total += session.effort;
    }
    return total;
}

} // namespace

TEST(planning_pipeline_places_and_validates_the_allocation)
{
    PlanningPipelineRequest request = dayRequest(60, 8 * 60);
    request.preparation.assessments = {
        diminishingAssessment("chemistry", 18.0, 40.0, 120),
        diminishingAssessment("english", 8.0, 20.0, 30),
    };

    const PlanningPipelineResult result = runPlanningPipeline(request);
    EXPECT_TRUE(result.status == core::SolverStatus::FeasibleHeuristic);
    EXPECT_TRUE(result.executable);
    EXPECT_TRUE(result.remaining.empty());
    EXPECT_FALSE(result.schedule.sessions.empty());
    EXPECT_FALSE(result.validation.hasErrors());
    EXPECT_EQ(scheduledTotal(result.schedule).seconds(), allocatedTotal(result.allocation).seconds());
    EXPECT_FALSE(result.inputSnapshotHash.empty());
    EXPECT_EQ(result.modelVersion, std::string(kPlanningModelVersion));
    EXPECT_FALSE(result.evidence.evidence.empty());
}

TEST(planning_pipeline_reports_unplaced_work_honestly)
{
    PlanningPipelineRequest request = dayRequest(120, 45);
    request.preparation.assessments = {
        diminishingAssessment("a", 18.0, 40.0, 120),
        diminishingAssessment("b", 18.0, 40.0, 120),
    };

    const PlanningPipelineResult result = runPlanningPipeline(request);
    EXPECT_FALSE(result.remaining.empty());
    EXPECT_TRUE(result.status == core::SolverStatus::NoFeasibleWithinLimit ||
                result.status == core::SolverStatus::Infeasible);
    EXPECT_TRUE(scheduledTotal(result.schedule) <= allocatedTotal(result.allocation));
}

TEST(planning_pipeline_revises_within_the_iteration_budget)
{
    PlanningPipelineRequest request = dayRequest(120, 30);
    request.preparation.assessments = {
        diminishingAssessment("a", 18.0, 40.0, 120),
        diminishingAssessment("b", 18.0, 40.0, 120),
    };
    request.maxRevisionIterations = 3;
    const PlanningPipelineResult revised = runPlanningPipeline(request);
    EXPECT_TRUE(revised.revisions >= 1);

    request.maxRevisionIterations = 0;
    const PlanningPipelineResult unrevised = runPlanningPipeline(request);
    EXPECT_EQ(unrevised.revisions, 0);
    EXPECT_TRUE(allocatedTotal(revised.allocation) <= allocatedTotal(unrevised.allocation));
}

TEST(planning_pipeline_rejects_an_unbounded_horizon)
{
    PlanningPipelineRequest request;
    request.preparation.availableTime = core::Duration::fromMinutes(30);
    request.preparation.assessments = {diminishingAssessment("a", 18.0, 40.0, 60)};

    const PlanningPipelineResult result = runPlanningPipeline(request);
    EXPECT_TRUE(result.status == core::SolverStatus::InvalidInput);
    EXPECT_FALSE(result.executable);
}

TEST(planning_pipeline_is_deterministic)
{
    PlanningPipelineRequest request = dayRequest(75, 6 * 60);
    request.preparation.assessments = {
        diminishingAssessment("a", 18.0, 40.0, 120),
        diminishingAssessment("b", 8.0, 30.0, 120),
        diminishingAssessment("c", 20.0, 55.0, 120),
    };

    const PlanningPipelineResult first = runPlanningPipeline(request);
    const PlanningPipelineResult second = runPlanningPipeline(request);
    EXPECT_EQ(first.inputSnapshotHash, second.inputSnapshotHash);
    EXPECT_EQ(first.schedule.sessions.size(), second.schedule.sessions.size());
    for (std::size_t i = 0; i < first.schedule.sessions.size(); ++i) {
        EXPECT_EQ(first.schedule.sessions[i].interval.begin(), second.schedule.sessions[i].interval.begin());
        EXPECT_EQ(first.schedule.sessions[i].interval.end(), second.schedule.sessions[i].interval.end());
    }
}

TEST(counterfactual_additional_time_is_reported)
{
    PlanningPipelineRequest request = dayRequest(30, 8 * 60);
    request.preparation.assessments = {diminishingAssessment("chemistry", 18.0, 40.0, 120)};

    CounterfactualQuery query;
    query.operation = CounterfactualOperation::AdditionalTime;
    query.subject = "chemistry";
    query.amount = core::Duration::fromMinutes(15);
    const CounterfactualOutcome outcome = analyzeCounterfactual(request, query);
    EXPECT_TRUE(outcome.answered);
    EXPECT_TRUE(outcome.feasible);
    EXPECT_TRUE(outcome.objectiveDelta >= -1e-12);
    EXPECT_FALSE(outcome.evidence.empty());
}

TEST(counterfactual_postponement_without_deadline_changes_nothing)
{
    PlanningPipelineRequest request = dayRequest(30, 8 * 60);
    request.preparation.assessments = {diminishingAssessment("chemistry", 18.0, 40.0, 120)};

    CounterfactualQuery query;
    query.operation = CounterfactualOperation::PostponementLoss;
    query.subject = "chemistry";
    query.amount = core::Duration::fromMinutes(60);
    const CounterfactualOutcome outcome = analyzeCounterfactual(request, query);
    EXPECT_TRUE(outcome.answered);
    EXPECT_NEAR(outcome.objectiveDelta, 0.0, 1e-12);
    EXPECT_TRUE(outcome.conclusion.find("no declared hard deadline") != std::string::npos);
}

TEST(counterfactual_minimum_time_resolves_a_capacity_conflict)
{
    PlanningPipelineRequest request = dayRequest(60, 30);
    request.preparation.assessments = {diminishingAssessment("chemistry", 18.0, 40.0, 60)};

    CounterfactualQuery query;
    query.operation = CounterfactualOperation::MinimumTimeToResolveConflict;
    const CounterfactualOutcome outcome = analyzeCounterfactual(request, query);
    EXPECT_TRUE(outcome.answered);
    EXPECT_TRUE(outcome.feasible);
    EXPECT_TRUE(outcome.amount.minutes() > 0.0);
}

TEST(counterfactual_most_influential_prefers_the_stronger_subject)
{
    PlanningPipelineRequest request = dayRequest(30, 8 * 60);
    request.preparation.assessments = {
        diminishingAssessment("dominant", 50.0, 20.0, 120),
        diminishingAssessment("marginal", 1.0, 500.0, 120),
    };

    CounterfactualQuery query;
    query.operation = CounterfactualOperation::MostInfluentialResponsibility;
    const CounterfactualOutcome outcome = analyzeCounterfactual(request, query);
    EXPECT_TRUE(outcome.answered);
    EXPECT_EQ(outcome.subject, std::string("dominant"));
}

TEST(counterfactual_target_respects_a_protected_window)
{
    PlanningPipelineRequest request = dayRequest(120, 8 * 60);
    request.preparation.assessments = {diminishingAssessment("chemistry", 18.0, 40.0, 120)};
    const core::Instant start = request.schedule.horizon.begin();
    request.schedule.protectedWindows = {scheduling::ProtectedWindow{
        "dinner", core::Interval{start + std::chrono::hours(2), start + std::chrono::hours(4)}, "family", true}};

    CounterfactualQuery query;
    query.operation = CounterfactualOperation::TargetWithoutProtectedWindow;
    query.protectedWindowId = "dinner";
    query.targetObjective = 0.0;
    const CounterfactualOutcome reachable = analyzeCounterfactual(request, query);
    EXPECT_TRUE(reachable.answered);
    EXPECT_TRUE(reachable.feasible);

    query.targetObjective = 1e9;
    const CounterfactualOutcome unreachable = analyzeCounterfactual(request, query);
    EXPECT_TRUE(unreachable.answered);
    EXPECT_FALSE(unreachable.feasible);

    query.protectedWindowId = "missing";
    const CounterfactualOutcome unknown = analyzeCounterfactual(request, query);
    EXPECT_FALSE(unknown.answered);
}

TEST(counterfactual_unavoidable_workload_uses_deadlines)
{
    PlanningPipelineRequest request = dayRequest(60, 8 * 60);
    request.preparation.assessments = {
        diminishingAssessment("chemistry", 18.0, 40.0, 60),
        diminishingAssessment("history", 18.0, 40.0, 60),
    };

    CounterfactualQuery query;
    query.operation = CounterfactualOperation::UnavoidableWorkload;
    const CounterfactualOutcome optional = analyzeCounterfactual(request, query);
    EXPECT_TRUE(optional.answered);
    EXPECT_NEAR(optional.amount.minutes(), 0.0, 1e-9);

    request.deadlines["chemistry"] = request.schedule.horizon.begin() + std::chrono::hours(4);
    const CounterfactualOutcome forced = analyzeCounterfactual(request, query);
    EXPECT_TRUE(forced.answered);
    EXPECT_NEAR(forced.amount.minutes(), 60.0, 1e-9);
}

namespace {

std::vector<std::pair<std::string, std::int64_t>> allocationVector(const PreparationPlan& plan)
{
    std::vector<std::pair<std::string, std::int64_t>> result;
    for (const auto& entry : plan.entries) {
        result.emplace_back(entry.assessmentId, entry.allocated.seconds());
    }
    std::sort(result.begin(), result.end());
    return result;
}

PreparationRequest objectiveRequest()
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(60);
    PreparationAssessment chemistry = diminishingAssessment("chemistry", 30.0, 40.0, 120);
    chemistry.importance = 0.2;
    chemistry.currentGradeFraction = 0.95;
    chemistry.targetGradeFraction = 0.97;
    chemistry.topics = {{"titrations", 0.2}, {"buffers", 0.8}};
    chemistry.recoveryAvailability = core::Availability::Known;
    chemistry.recoveryProbability = 0.9;
    chemistry.deadline = core::Instant(std::chrono::seconds(1'800'000'000));
    PreparationAssessment history = diminishingAssessment("history", 5.0, 40.0, 120);
    history.importance = 1.0;
    history.currentGradeFraction = 0.6;
    history.targetGradeFraction = 0.85;
    history.topics = {{"essay", 0.3}};
    history.recoveryAvailability = core::Availability::NotApplicable;
    history.recoveryProbability = 0.0;
    PreparationAssessment calculus = diminishingAssessment("calculus", 20.0, 40.0, 120);
    calculus.importance = 0.6;
    calculus.currentGradeFraction = 0.75;
    calculus.targetGradeFraction = 0.9;
    calculus.minimumGradeFraction = 0.8;
    request.assessments = {chemistry, history, calculus};
    return request;
}

} // namespace

TEST(preparation_objectives_are_all_selectable)
{
    const auto objectives = allPreparationObjectives();
    EXPECT_EQ(objectives.size(), std::size_t{11});
    for (std::size_t index = 0; index < objectives.size(); ++index) {
        EXPECT_EQ(objectiveIndex(objectives[index]), static_cast<int>(index));
        EXPECT_EQ(objectiveFromIndex(static_cast<int>(index)), objectives[index]);
    }
    EXPECT_EQ(std::string(toString(PreparationObjective::MinimizeExpectedShortfall)),
              std::string("minimize expected shortfall from grade targets"));
}

TEST(preparation_objective_changes_the_allocation)
{
    PreparationRequest request = objectiveRequest();
    std::vector<std::vector<std::pair<std::string, std::int64_t>>> outcomes;
    for (const PreparationObjective objective : allPreparationObjectives()) {
        request.objective = objective;
        const PreparationPlan plan = planPreparation(request);
        EXPECT_TRUE(plan.status != core::SolverStatus::InvalidInput);
        EXPECT_EQ(plan.objectiveLabel, std::string(toString(objective)));
        const auto vector = allocationVector(plan);
        if (std::find(outcomes.begin(), outcomes.end(), vector) == outcomes.end()) {
            outcomes.push_back(vector);
        }
    }
    // At least three distinct allocation outcomes: the objectives are not one
    // allocation with different labels.
    EXPECT_TRUE(outcomes.size() >= 3);

    PreparationRequest expected = objectiveRequest();
    expected.objective = PreparationObjective::MaximizeExpectedPerformance;
    PreparationRequest important = objectiveRequest();
    important.objective = PreparationObjective::RespectCourseImportance;
    EXPECT_TRUE(allocationVector(planPreparation(expected)) != allocationVector(planPreparation(important)));

    PreparationRequest irrecoverable = objectiveRequest();
    irrecoverable.objective = PreparationObjective::PrioritizeIrrecoverableOpportunities;
    EXPECT_TRUE(allocationVector(planPreparation(expected)) != allocationVector(planPreparation(irrecoverable)));
}

TEST(preparation_threshold_objective_funds_the_protected_target)
{
    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(30);
    PreparationAssessment low = diminishingAssessment("low-weight", 2.0, 60.0, 120);
    low.targetGradeFraction = 0.55;
    PreparationAssessment high = diminishingAssessment("high-weight", 50.0, 60.0, 120);
    high.targetGradeFraction = 0.55;
    request.assessments = {low, high};

    request.objective = PreparationObjective::MaximizeExpectedPerformance;
    const PreparationPlan plain = planPreparation(request);
    request.objective = PreparationObjective::ProtectGradeThresholds;
    const PreparationPlan protectedPlan = planPreparation(request);

    EXPECT_TRUE(protectedPlan.entries.size() == 2);
    const PreparationAllocation* lowWeight = allocationFor(protectedPlan, "low-weight");
    EXPECT_TRUE(lowWeight != nullptr);
    EXPECT_TRUE(lowWeight->allocated.minutes() > 0.0);
    // The threshold objective must not give the low-weight assessment less
    // than the plain expected-improvement objective did.
    const PreparationAllocation* plainLow = allocationFor(plain, "low-weight");
    EXPECT_TRUE(plainLow == nullptr || lowWeight->allocated >= plainLow->allocated);
}

TEST(preparation_capacity_objective_caps_every_allocation)
{
    PreparationRequest request = objectiveRequest();
    request.availableTime = core::Duration::fromMinutes(600);
    request.objective = PreparationObjective::PreserveFuturePreparationCapacity;
    const PreparationPlan plan = planPreparation(request);
    for (const auto& entry : plan.entries) {
        EXPECT_TRUE(entry.allocated.minutes() <= 60.0 + 1e-9);
    }
}

TEST(preparation_plan_reports_every_required_output)
{
    PreparationRequest request = objectiveRequest();
    request.objective = PreparationObjective::MinimizeExpectedShortfall;
    const PreparationPlan plan = planPreparation(request);
    EXPECT_FALSE(plan.actions.empty());
    EXPECT_FALSE(plan.consequences.empty());
    EXPECT_FALSE(plan.residualRisks.empty());
    EXPECT_FALSE(plan.recoveryOpportunities.empty());
    EXPECT_FALSE(plan.learningTopics.empty());
    // Sensitivity probes are real re-runs of the formulation.
    EXPECT_TRUE(plan.sensitivity.size() >= 2);
    EXPECT_TRUE(plan.feasibility != PreparationFeasibility::Infeasible);
    EXPECT_FALSE(plan.suggestedSessions.empty());
}

TEST(preparation_frontier_reruns_the_formulation)
{
    PreparationRequest request = objectiveRequest();
    const auto frontier = preparationFrontier(request, core::Duration::fromMinutes(120),
                                              core::Duration::fromMinutes(30));
    EXPECT_EQ(frontier.size(), std::size_t{5});
    for (std::size_t index = 0; index < frontier.size(); ++index) {
        EXPECT_EQ(frontier[index].budget.minutes(), static_cast<double>(index) * 30.0);
        EXPECT_TRUE(frontier[index].solved);
        EXPECT_TRUE(frontier[index].allocatedTotal.minutes() <= frontier[index].budget.minutes() + 1e-9);
        if (index > 0) {
            EXPECT_TRUE(frontier[index].objectiveValue >= frontier[index - 1].objectiveValue - 1e-9);
        }
    }
}

TEST(course_goals_round_trip_and_reach_the_request)
{
    CourseGoal goal;
    goal.courseId = "course;1\\x";
    goal.targetPercent = 93.0;
    goal.minimumPercent = 90.0;
    goal.mode = CourseGoalMode::Lexicographic;
    goal.importance = 0.8;
    const auto decoded = decodeCourseGoal(encodeCourseGoal(goal));
    EXPECT_TRUE(decoded.hasValue());
    EXPECT_EQ(decoded.value().courseId, goal.courseId);
    EXPECT_NEAR(decoded.value().targetPercent, 93.0, 1e-9);
    EXPECT_TRUE(decoded.value().mode == CourseGoalMode::Lexicographic);

    PreparationRequest request = objectiveRequest();
    for (auto& assessment : request.assessments) {
        assessment.targetGradeFraction.reset();
        assessment.minimumGradeFraction.reset();
    }
    applyCourseGoals(request, {goal}, {{"chemistry", "course;1\\x"}});
    for (const auto& assessment : request.assessments) {
        if (assessment.id == "chemistry") {
            EXPECT_TRUE(assessment.minimumGradeFraction.has_value());
            EXPECT_NEAR(*assessment.targetGradeFraction, 0.93, 1e-9);
        } else {
            EXPECT_FALSE(assessment.targetGradeFraction.has_value());
        }
    }
}

TEST(topic_mastery_groups_shared_topics_by_weakest_use)
{
    const std::vector<TopicMasteryObservation> observations{
        {"chemistry", "titrations", 0.8, "2026-01-01"},
        {"history", "titrations", 0.4, "2026-01-02"},
        {"chemistry", "buffers", 0.7, "2026-01-03"},
    };
    const auto shared = groupSharedTopics(observations);
    EXPECT_EQ(shared.size(), std::size_t{2});
    bool found = false;
    for (const auto& topic : shared) {
        if (topic.topic == "titrations") {
            found = true;
            EXPECT_EQ(topic.courseIds.size(), std::size_t{2});
            EXPECT_NEAR(topic.lowestMastery, 0.4, 1e-9);
        }
    }
    EXPECT_TRUE(found);

    const auto decoded = decodeTopicMastery(encodeTopicMastery(observations.front()));
    EXPECT_TRUE(decoded.hasValue());
    EXPECT_EQ(decoded.value().topic, std::string("titrations"));
}

TEST(preparation_spacing_respects_session_limits)
{
    SpacingPreference preference;
    preference.minimumSessionMinutes = 25.0;
    preference.maximumSessionMinutes = 50.0;
    preference.maximumSessionsPerDay = 2;
    const auto blocks = distributePreparation(core::Duration::fromMinutes(150), preference, 3);
    EXPECT_TRUE(!blocks.empty());
    double total = 0.0;
    for (const auto& block : blocks) {
        EXPECT_TRUE(block.minutes <= 50.0 + 1e-9);
        EXPECT_TRUE(block.minutes >= 25.0 - 1e-9 || blocks.size() == 1);
        total += block.minutes;
    }
    EXPECT_NEAR(total, 150.0, 1e-9);
    EXPECT_TRUE(blocks.back().dayIndex >= 1);
}

TEST(preferences_round_trip_and_protect_allocations)
{
    PreferenceStatement statement;
    statement.kind = PreferenceKind::ProtectedAllocation;
    statement.subject = "chemistry";
    statement.value = 45.0;
    statement.scope = "week";
    const auto decoded = decodePreference(encodePreference(statement));
    EXPECT_TRUE(decoded.hasValue());
    EXPECT_TRUE(decoded.value().kind == PreferenceKind::ProtectedAllocation);

    PreparationRequest request;
    request.availableTime = core::Duration::fromMinutes(60);
    request.assessments = {diminishingAssessment("chemistry", 18.0, 40.0, 120),
                           diminishingAssessment("history", 20.0, 40.0, 120)};
    request.objective = PreparationObjective::MaximizeExpectedPerformance;
    applyPreferences(request, {statement});
    const PreparationPlan plan = planPreparation(request);
    const PreparationAllocation* chemistry = allocationFor(plan, "chemistry");
    EXPECT_TRUE(chemistry != nullptr);
    EXPECT_TRUE(chemistry->allocated.minutes() >= 45.0 - 1e-9);

    const auto questions = preferenceQuestionsForObjectives();
    EXPECT_TRUE(!questions.empty());
    for (const auto& question : questions) {
        EXPECT_TRUE(question.leftOption != question.rightOption);
    }
}

TEST(workspace_applies_typed_scenario_change_and_rolls_back)
{
    const std::filesystem::path directory =
        std::filesystem::path("build") / ("typed-scenario-test-" + core::generateUuidV4());
    std::filesystem::create_directories(directory);
    const std::string path = (directory / "workspace.db").string();

    std::string assessmentId;
    {
        auto created = Workspace::createNew(path);
        EXPECT_TRUE(created.hasValue());
        Workspace& workspace = *created.value();

        persistence::CourseRecord course;
        course.code = "CHEM";
        course.title = "Chemistry";
        const auto storedCourse = workspace.addCourse(course);
        EXPECT_TRUE(storedCourse.hasValue());

        persistence::AssessmentRecord assessment;
        assessment.courseId = storedCourse.value().id;
        assessment.title = "Midterm";
        assessment.weight = 20.0;
        const auto storedAssessment = workspace.addAssessment(assessment);
        EXPECT_TRUE(storedAssessment.hasValue());
        assessmentId = storedAssessment.value().id;

        const auto scenario = workspace.createScenario("Weight change");
        EXPECT_TRUE(scenario.hasValue());
        EXPECT_TRUE(workspace
                        .addScenarioChange(scenario.value().id, "assessment", assessmentId, "weight", "25")
                        .ok());
        EXPECT_TRUE(workspace.applyScenario(scenario.value().id).ok());

        const auto listed = workspace.listAssessments(storedCourse.value().id);
        EXPECT_TRUE(listed.hasValue());
        EXPECT_NEAR(listed.value().front().weight, 25.0, 1e-9);

        // A scenario whose recorded old value no longer matches must not apply.
        const auto stale = workspace.createScenario("Stale");
        EXPECT_TRUE(stale.hasValue());
        EXPECT_TRUE(workspace
                        .addScenarioChange(stale.value().id, "assessment", assessmentId, "weight", "40")
                        .ok());
        {
            auto connection = persistence::Connection::open(path, persistence::OpenMode::ReadWrite);
            EXPECT_TRUE(connection.hasValue());
            persistence::AssessmentRepository repository(connection.value());
            auto record = repository.get(assessmentId);
            EXPECT_TRUE(record.hasValue());
            EXPECT_TRUE(record.value().has_value());
            persistence::AssessmentRecord updated = record.value().value();
            updated.weight = 30.0;
            EXPECT_TRUE(repository.update(updated).ok());
        }
        EXPECT_FALSE(workspace.applyScenario(stale.value().id).ok());
        const auto after = workspace.listAssessments(storedCourse.value().id);
        EXPECT_TRUE(after.hasValue());
        EXPECT_NEAR(after.value().front().weight, 30.0, 1e-9);
    }
    std::filesystem::remove_all(directory);
}

int main() { return equilorien::testing::runAll(); }
