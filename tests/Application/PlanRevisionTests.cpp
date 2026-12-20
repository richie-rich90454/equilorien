#include "Application/PlanRevision.h"
#include "Application/Workspace.h"
#include "Core/Uuid.h"
#include "TestHarness.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>

using namespace equilorien;
using namespace equilorien::application;

namespace {

struct TempWorkspace {
    TempWorkspace()
    {
        directory = std::filesystem::path("build") / ("plan-revision-" + core::generateUuidV4());
        std::filesystem::create_directories(directory);
        path = (directory / "workspace.db").string();
        auto created = Workspace::createNew(path);
        workspace = created.take();
    }
    ~TempWorkspace()
    {
        workspace.reset();
        std::filesystem::remove_all(directory);
    }
    TempWorkspace(const TempWorkspace&) = delete;
    TempWorkspace& operator=(const TempWorkspace&) = delete;

    std::filesystem::path directory;
    std::string path;
    std::unique_ptr<Workspace> workspace;
};

core::Instant futureInstant()
{
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch());
    return core::Instant(now + std::chrono::hours(24));
}

std::string addResponsibilityWithEffort(Workspace& workspace, int minutes)
{
    responsibilities::Responsibility responsibility;
    responsibility.title = "Linear algebra preparation";
    responsibility.status = responsibilities::LifecycleState::Active;
    const auto added = workspace.addResponsibility(responsibility);
    EXPECT_TRUE(added.hasValue());
    const auto stored =
        workspace.setRecordedMetric(added.value().id.value(), "estimated_effort", minutes, "minutes");
    EXPECT_TRUE(stored.ok());
    return added.value().id.value();
}

persistence::PlannedSessionRecord addPlannedSession(Workspace& workspace, const std::string& responsibilityId,
                                                    core::Instant start, int minutes)
{
    persistence::PlannedSessionRecord session;
    session.responsibilityId = responsibilityId;
    session.startsAt = start;
    session.endsAt = start + std::chrono::minutes(minutes);
    session.plannedMinutes = minutes;
    const auto added = workspace.addPlannedSession(session);
    EXPECT_TRUE(added.hasValue());
    return added.value();
}

PlanRevisionRequest overlappingCommitment(core::Instant start)
{
    PlanRevisionRequest request;
    request.change.kind = scheduling::ChangeKind::NewCommitment;
    request.change.entityId = "new-commitment";
    request.change.newInterval = core::Interval{start + std::chrono::minutes(30), start + std::chrono::minutes(90)};
    request.materialityThreshold = 0.0;
    return request;
}

} // namespace

TEST(revised_plan_preview_is_read_only)
{
    TempWorkspace temp;
    Workspace& workspace = *temp.workspace;
    const std::string responsibility = addResponsibilityWithEffort(workspace, 120);
    const core::Instant start = futureInstant();
    addPlannedSession(workspace, responsibility, start, 60);

    const auto baseline = workspace.revision();
    const auto preview = previewPlanRevision(workspace, overlappingCommitment(start));
    EXPECT_TRUE(preview.hasValue());
    // A preview never writes, not even the plan it proposes.
    EXPECT_EQ(workspace.revision().value(), baseline.value());
    EXPECT_TRUE(preview.value().proposed);
    EXPECT_TRUE(!preview.value().sessions.empty());
}

TEST(revised_plan_apply_moves_the_overlapping_session)
{
    TempWorkspace temp;
    Workspace& workspace = *temp.workspace;
    const std::string responsibility = addResponsibilityWithEffort(workspace, 120);
    const core::Instant start = futureInstant();
    addPlannedSession(workspace, responsibility, start, 60);

    const PlanRevisionRequest request = overlappingCommitment(start);
    const auto preview = previewPlanRevision(workspace, request);
    EXPECT_TRUE(preview.hasValue());
    EXPECT_TRUE(preview.value().proposed);

    const auto applied = applyPlanRevision(workspace, preview.value());
    EXPECT_TRUE(applied.ok());

    const auto sessions =
        workspace.listPlannedSessions(start - std::chrono::hours(24), start + std::chrono::hours(48));
    EXPECT_TRUE(sessions.hasValue());
    bool overlaps = false;
    std::int64_t totalMinutes = 0;
    for (const auto& record : sessions.value()) {
        if (record.status == "superseded") {
            continue;
        }
        totalMinutes += record.plannedMinutes;
        overlaps = overlaps || (record.startsAt < request.change.newInterval->end()
                                && record.endsAt > request.change.newInterval->begin());
    }
    EXPECT_FALSE(overlaps);
    EXPECT_TRUE(totalMinutes >= 60);
}

TEST(revised_plan_apply_rejects_a_stale_preview)
{
    TempWorkspace temp;
    Workspace& workspace = *temp.workspace;
    const std::string responsibility = addResponsibilityWithEffort(workspace, 120);
    const core::Instant start = futureInstant();
    addPlannedSession(workspace, responsibility, start, 60);

    const auto preview = previewPlanRevision(workspace, overlappingCommitment(start));
    EXPECT_TRUE(preview.hasValue());
    EXPECT_TRUE(preview.value().proposed);

    // Another write moves the workspace past the preview's baseline.
    responsibilities::Responsibility extra;
    extra.title = "Another responsibility";
    EXPECT_TRUE(workspace.addResponsibility(extra).hasValue());

    const auto stale = applyPlanRevision(workspace, preview.value());
    EXPECT_FALSE(stale.ok());
    EXPECT_TRUE(stale.error().code == core::ErrorCode::StaleResult);

    const auto sessions =
        workspace.listPlannedSessions(start - std::chrono::hours(24), start + std::chrono::hours(48));
    EXPECT_TRUE(sessions.hasValue());
    EXPECT_EQ(sessions.value().size(), std::size_t{1});
    EXPECT_EQ(sessions.value().front().startsAt, start);
}

TEST(revised_plan_apply_requires_a_proposal)
{
    TempWorkspace temp;
    Workspace& workspace = *temp.workspace;
    PlanRevisionPreview empty;
    empty.baseline = workspace.revision();
    empty.proposed = false;
    const auto status = applyPlanRevision(workspace, empty);
    EXPECT_FALSE(status.ok());
    EXPECT_TRUE(status.error().code == core::ErrorCode::InvalidArgument);
}
