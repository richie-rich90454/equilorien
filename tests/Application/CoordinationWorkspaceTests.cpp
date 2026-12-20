#include "Application/Workspace.h"
#include "Core/Uuid.h"
#include "TestHarness.h"

#include <chrono>
#include <filesystem>
#include <string>

using namespace equilorien;
using namespace equilorien::application;

namespace {

core::Instant at(std::int64_t seconds) { return core::Instant{std::chrono::seconds{seconds}}; }

class ScratchWorkspace {
public:
    ScratchWorkspace()
    {
        directory_ = std::filesystem::path("build") / ("coordination-test-" + core::generateUuidV4());
        std::filesystem::create_directories(directory_);
        path_ = (directory_ / "workspace.db").string();
    }

    ~ScratchWorkspace()
    {
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }

    ScratchWorkspace(const ScratchWorkspace&) = delete;
    ScratchWorkspace& operator=(const ScratchWorkspace&) = delete;

    [[nodiscard]] const std::string& path() const { return path_; }

private:
    std::filesystem::path directory_;
    std::string path_;
};

std::string addParticipant(Workspace& workspace, const std::string& name)
{
    const auto added = workspace.addParticipant(name, "UTC");
    if (!added) {
        return {};
    }
    return added.value().id;
}

} // namespace

TEST(coordination_profiles_and_tutoring_lifecycle)
{
    ScratchWorkspace scratch;
    auto created = Workspace::createNew(scratch.path());
    EXPECT_TRUE(created.hasValue());
    if (!created) {
        return;
    }
    Workspace& workspace = *created.value();
    const std::string tutor = addParticipant(workspace, "Tina");
    const std::string student = addParticipant(workspace, "Sam");
    EXPECT_FALSE(tutor.empty());
    EXPECT_FALSE(student.empty());

    EXPECT_TRUE(workspace.addParticipantSkill(tutor, "math", 4).hasValue());
    EXPECT_TRUE(workspace.addParticipantRole(tutor, "tutor").ok());

    persistence::ParticipantCommitmentRecord commitment;
    commitment.participantId = tutor;
    commitment.description = "Club";
    commitment.weekday = 1;
    commitment.startMinute = 16 * 60;
    commitment.endMinute = 18 * 60;
    EXPECT_TRUE(workspace.addCommitment(commitment).hasValue());

    persistence::ParticipantPreferenceRecord preference;
    preference.participantId = tutor;
    preference.maxWeeklySessions = 2;
    preference.preferredSubject = "math";
    EXPECT_TRUE(workspace.setParticipantPreference(preference).hasValue());

    persistence::StudentRequestRecord request;
    request.studentId = student;
    request.subject = "math";
    request.preferredMinutes = 60;
    request.minimumMinutes = 30;
    auto storedRequest = workspace.addStudentRequest(request);
    EXPECT_TRUE(storedRequest.hasValue());
    if (!storedRequest) {
        return;
    }

    persistence::TutoringAssignmentRecord assignment;
    assignment.tutorId = tutor;
    assignment.studentId = student;
    assignment.requestId = storedRequest.value().id;
    assignment.subject = "math";
    assignment.startsAt = at(3600);
    assignment.endsAt = at(7200);
    assignment.minutes = 60;
    assignment.score = 101.0;

    persistence::FairnessObservationRecord observation;
    observation.participantId = tutor;
    observation.metricKey = "declared_burden";
    observation.metricValue = 1.0;
    observation.observedAt = at(3600);

    auto applied = workspace.applyTutoringAssignment(assignment, {observation});
    EXPECT_TRUE(applied.hasValue());
    if (!applied) {
        return;
    }

    const auto requests = workspace.listStudentRequests();
    EXPECT_TRUE(requests.hasValue());
    if (requests) {
        EXPECT_EQ(requests.value().front().status, std::string("scheduled"));
    }
    EXPECT_EQ(workspace.listFairnessObservations().value().size(), std::size_t{1});

    // Cancellation reopens the request; the assignment itself stays as history.
    EXPECT_TRUE(workspace.cancelTutoringAssignment(applied.value().id).ok());
    if (requests) {
        const auto reopened = workspace.listStudentRequests();
        EXPECT_TRUE(reopened.hasValue());
        EXPECT_EQ(reopened.value().front().status, std::string("open"));
    }
    const auto history = workspace.listTutoringAssignments();
    EXPECT_TRUE(history.hasValue());
    EXPECT_EQ(history.value().front().state, std::string("canceled"));

    // Reassignment keeps the cancellation and adds an applied session.
    auto reassigned =
        workspace.reassignTutoringSession(applied.value().id, at(10800), at(12600), 30, "shorter replacement");
    EXPECT_TRUE(reassigned.hasValue());
    if (reassigned) {
        EXPECT_EQ(reassigned.value().state, std::string("applied"));
        EXPECT_EQ(reassigned.value().minutes, 30);
    }
    const auto all = workspace.listTutoringAssignments();
    EXPECT_TRUE(all.hasValue());
    EXPECT_EQ(all.value().size(), std::size_t{2});

    // Cancelling while a newer open request exists must not violate the
    // one-open-request rule: the old request is superseded, the new one stays.
    persistence::StudentRequestRecord second;
    second.studentId = student;
    second.subject = "physics";
    second.preferredMinutes = 45;
    second.minimumMinutes = 30;
    EXPECT_TRUE(workspace.addStudentRequest(second).hasValue());
    if (reassigned) {
        EXPECT_TRUE(workspace.cancelTutoringAssignment(reassigned.value().id).ok());
    }
    const auto finalRequests = workspace.listStudentRequests();
    EXPECT_TRUE(finalRequests.hasValue());
    int openRequests = 0;
    for (const auto& entry : finalRequests.value()) {
        if (entry.status == "open") {
            ++openRequests;
        }
    }
    EXPECT_EQ(openRequests, 1);
}

TEST(coordination_resources_groups_and_bookings)
{
    ScratchWorkspace scratch;
    auto created = Workspace::createNew(scratch.path());
    EXPECT_TRUE(created.hasValue());
    if (!created) {
        return;
    }
    Workspace& workspace = *created.value();
    const std::string first = addParticipant(workspace, "First");
    const std::string second = addParticipant(workspace, "Second");

    persistence::ResourceRecord resource;
    resource.name = "Room A";
    resource.capacity = 10;
    resource.features = "projector";
    resource.setupMinutes = 5;
    auto storedResource = workspace.addResource(resource);
    EXPECT_TRUE(storedResource.hasValue());
    if (!storedResource) {
        return;
    }

    persistence::ResourceAvailabilityRecord window;
    window.resourceId = storedResource.value().id;
    window.startsAt = at(0);
    window.endsAt = at(86400);
    EXPECT_TRUE(workspace.addResourceAvailability(window).hasValue());

    persistence::ResourceBookingRecord booking;
    booking.resourceId = storedResource.value().id;
    booking.startsAt = at(3600);
    booking.endsAt = at(7200);
    EXPECT_TRUE(workspace.addResourceBookings({booking}).ok());
    const auto bookings = workspace.listResourceBookings(at(0), at(86400));
    EXPECT_TRUE(bookings.hasValue());
    EXPECT_EQ(bookings.value().size(), std::size_t{1});

    persistence::CoordinationGroupRecord group;
    group.name = "Group 1";
    group.leaderId = first;
    group.memberIds = {first, second};
    EXPECT_TRUE(workspace.replaceCoordinationGroups({group}).ok());
    const auto groups = workspace.listCoordinationGroups();
    EXPECT_TRUE(groups.hasValue());
    EXPECT_EQ(groups.value().size(), std::size_t{1});
    if (groups && !groups.value().empty()) {
        EXPECT_EQ(groups.value().front().memberIds.size(), std::size_t{2});
    }
}

TEST(read_only_workspace_rejects_coordination_writes)
{
    ScratchWorkspace scratch;
    EXPECT_TRUE(Workspace::createNew(scratch.path()).hasValue());
    auto readOnly = Workspace::open(scratch.path(), true);
    EXPECT_TRUE(readOnly.hasValue());
    if (!readOnly) {
        return;
    }
    const auto refused = readOnly.value()->addParticipantSkill("00000000-0000-4000-8000-000000000000", "math", 3);
    EXPECT_FALSE(refused.hasValue());
    EXPECT_TRUE(refused.error().code == core::ErrorCode::Unsupported);
}
