#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"

#include "Core/Uuid.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <chrono>
#include <stdexcept>
#include <string>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

core::Instant at(std::int64_t seconds) { return core::Instant{std::chrono::seconds{seconds}}; }

class Fixture {
public:
    Fixture()
    {
        path_ = dir_.file("coordination.db");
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

std::string insertParticipant(Connection& connection, const std::string& name)
{
    ParticipantRepository repository(connection);
    ParticipantRecord record;
    record.name = name;
    auto inserted = repository.insert(record);
    if (!inserted) {
        throw std::runtime_error(inserted.error().describe());
    }
    return inserted.value().id;
}

} // namespace

TEST(participant_profile_repositories_round_trip)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string participantId = insertParticipant(connection, "Tina");

    ParticipantRoleRepository roles(connection);
    auto role = roles.ensure("tutor", "Can teach");
    EXPECT_TRUE(role.hasValue());
    if (role) {
        EXPECT_EQ(role.value().name, std::string("tutor"));
        EXPECT_TRUE(roles.assign(participantId, role.value().id).ok());
        EXPECT_TRUE(roles.assign(participantId, role.value().id).ok()); // idempotent
        const auto assigned = roles.listForParticipant(participantId);
        EXPECT_TRUE(assigned.hasValue());
        EXPECT_EQ(assigned.value().size(), std::size_t{1});
    }

    ParticipantSkillRepository skills(connection);
    ParticipantSkillRecord skill;
    skill.participantId = participantId;
    skill.skill = "math";
    skill.level = 2;
    auto stored = skills.upsert(skill);
    EXPECT_TRUE(stored.hasValue());
    if (stored) {
        EXPECT_EQ(stored.value().level, 2);
        skill.level = 5;
        auto updated = skills.upsert(skill);
        EXPECT_TRUE(updated.hasValue());
        if (updated) {
            EXPECT_EQ(updated.value().level, 5);
        }
        const auto listed = skills.listForParticipant(participantId);
        EXPECT_TRUE(listed.hasValue());
        EXPECT_EQ(listed.value().size(), std::size_t{1});
    }

    ParticipantPreferenceRepository preferences(connection);
    ParticipantPreferenceRecord preference;
    preference.participantId = participantId;
    preference.maxWeeklySessions = 3;
    preference.preferredSubject = "math";
    preference.interests = "robotics";
    EXPECT_TRUE(preferences.upsert(preference).hasValue());
    preference.maxWeeklySessions = 1;
    EXPECT_TRUE(preferences.upsert(preference).hasValue());
    const auto loaded = preferences.get(participantId);
    EXPECT_TRUE(loaded.hasValue());
    if (loaded) {
        EXPECT_TRUE(loaded.value().has_value());
        if (loaded.value()) {
            EXPECT_EQ(loaded.value()->maxWeeklySessions, 1);
            EXPECT_EQ(loaded.value()->interests, std::string("robotics"));
        }
    }

    ParticipantCommitmentRepository commitments(connection);
    ParticipantCommitmentRecord commitment;
    commitment.participantId = participantId;
    commitment.description = "Club";
    commitment.weekday = 1;
    commitment.startMinute = 16 * 60;
    commitment.endMinute = 18 * 60;
    auto storedCommitment = commitments.insert(commitment);
    EXPECT_TRUE(storedCommitment.hasValue());
    const auto listedCommitments = commitments.listForParticipant(participantId);
    EXPECT_TRUE(listedCommitments.hasValue());
    EXPECT_EQ(listedCommitments.value().size(), std::size_t{1});
    if (storedCommitment) {
        EXPECT_TRUE(commitments.remove(storedCommitment.value().id).ok());
    }
}

TEST(student_request_open_state_is_unique_and_transitions)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string studentId = insertParticipant(connection, "Sam");
    StudentRequestRepository requests(connection);

    StudentRequestRecord request;
    request.studentId = studentId;
    request.subject = "physics";
    request.preferredMinutes = 60;
    request.minimumMinutes = 30;
    auto first = requests.insert(request);
    EXPECT_TRUE(first.hasValue());
    EXPECT_FALSE(requests.insert(request).hasValue()); // one open request per student

    if (first) {
        StudentRequestRecord scheduled = first.value();
        scheduled.status = "scheduled";
        EXPECT_TRUE(requests.update(scheduled).ok());
        // Once scheduled, a new open request is allowed.
        EXPECT_TRUE(requests.insert(request).hasValue());
        const auto open = requests.findOpenForStudent(studentId);
        EXPECT_TRUE(open.hasValue());
        EXPECT_TRUE(open.value().has_value());
    }
}

TEST(tutoring_assignment_history_keeps_cancellations)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string tutorId = insertParticipant(connection, "Tina");
    const std::string studentId = insertParticipant(connection, "Sam");
    TutoringAssignmentRepository assignments(connection);

    TutoringAssignmentRecord record;
    record.tutorId = tutorId;
    record.studentId = studentId;
    record.subject = "math";
    record.startsAt = at(1000);
    record.endsAt = at(4600);
    record.minutes = 60;
    auto stored = assignments.insert(record);
    EXPECT_TRUE(stored.hasValue());
    if (!stored) {
        return;
    }
    const auto applied = assignments.listByState("applied");
    EXPECT_TRUE(applied.hasValue());
    EXPECT_EQ(applied.value().size(), std::size_t{1});

    TutoringAssignmentRecord canceled = stored.value();
    canceled.state = "canceled";
    EXPECT_TRUE(assignments.update(canceled).ok());
    const auto after = assignments.listByState("applied");
    EXPECT_TRUE(after.hasValue());
    EXPECT_EQ(after.value().size(), std::size_t{0});
    const auto pair = assignments.listForPair(tutorId, studentId);
    EXPECT_TRUE(pair.hasValue());
    EXPECT_EQ(pair.value().size(), std::size_t{1});
    EXPECT_EQ(pair.value().front().state, std::string("canceled"));
}

TEST(resources_bookings_and_groups_round_trip)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string first = insertParticipant(connection, "First");
    const std::string second = insertParticipant(connection, "Second");

    ResourceRepository resources(connection);
    ResourceRecord resource;
    resource.name = "Room A";
    resource.capacity = 12;
    resource.location = "Main building";
    resource.features = "projector,whiteboard";
    resource.setupMinutes = 5;
    auto storedResource = resources.insert(resource);
    EXPECT_TRUE(storedResource.hasValue());
    if (!storedResource) {
        return;
    }

    ResourceAvailabilityRepository availability(connection);
    ResourceAvailabilityRecord window;
    window.resourceId = storedResource.value().id;
    window.startsAt = at(0);
    window.endsAt = at(86400);
    EXPECT_TRUE(availability.insert(window).hasValue());

    ResourceBookingRepository bookings(connection);
    ResourceBookingRecord booking;
    booking.resourceId = storedResource.value().id;
    booking.startsAt = at(3600);
    booking.endsAt = at(7200);
    booking.purpose = "Club";
    EXPECT_TRUE(bookings.insert(booking).hasValue());
    const auto overlapping = bookings.listOverlapping(at(0), at(86400));
    EXPECT_TRUE(overlapping.hasValue());
    EXPECT_EQ(overlapping.value().size(), std::size_t{1});

    CoordinationGroupRepository groups(connection);
    CoordinationGroupRecord group;
    group.name = "Group 1";
    group.leaderId = first;
    group.memberIds = {first, second};
    EXPECT_TRUE(groups.replaceAll({group}).ok());
    const auto listed = groups.list();
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value().size(), std::size_t{1});
    if (!listed.value().empty()) {
        EXPECT_EQ(listed.value().front().memberIds.size(), std::size_t{2});
        EXPECT_TRUE(listed.value().front().leaderId.has_value());
    }
    EXPECT_TRUE(groups.replaceAll({}).ok());
    const auto empty = groups.list();
    EXPECT_TRUE(empty.hasValue());
    EXPECT_EQ(empty.value().size(), std::size_t{0});
}

TEST(coordination_requests_responses_and_assignments_round_trip)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string participantId = insertParticipant(connection, "P");

    CoordinationRequestRepository requests(connection);
    CoordinationRequestRecord request;
    request.title = "Team sync";
    request.startsAt = at(1000);
    request.endsAt = at(4600);
    auto storedRequest = requests.insert(request);
    EXPECT_TRUE(storedRequest.hasValue());
    if (!storedRequest) {
        return;
    }
    CoordinationRequestRecord updated = storedRequest.value();
    updated.status = "closed";
    EXPECT_TRUE(requests.update(updated).ok());
    const auto loaded = requests.get(storedRequest.value().id);
    EXPECT_TRUE(loaded.hasValue());
    EXPECT_TRUE(loaded.value().has_value());

    CoordinationResponseRepository responses(connection);
    CoordinationResponseRecord response;
    response.requestId = storedRequest.value().id;
    response.participantId = participantId;
    response.response = "pending";
    EXPECT_TRUE(responses.upsert(response).hasValue());
    response.response = "accepted";
    EXPECT_TRUE(responses.upsert(response).hasValue());
    const auto listedResponses = responses.listForRequest(storedRequest.value().id);
    EXPECT_TRUE(listedResponses.hasValue());
    EXPECT_EQ(listedResponses.value().size(), std::size_t{1});
    if (!listedResponses.value().empty()) {
        EXPECT_EQ(listedResponses.value().front().response, std::string("accepted"));
    }

    MeetingRequirementRepository requirements(connection);
    MeetingRequirementRecord requirement;
    requirement.requestId = storedRequest.value().id;
    requirement.requirementKind = "quorum";
    requirement.value = "2";
    EXPECT_TRUE(requirements.insert(requirement).hasValue());
    EXPECT_EQ(requirements.listForRequest(storedRequest.value().id).value().size(), std::size_t{1});

    ParticipantAssignmentRepository assignments(connection);
    ParticipantAssignmentRecord assignment;
    assignment.requestId = storedRequest.value().id;
    assignment.participantId = participantId;
    EXPECT_TRUE(assignments.insert(assignment).hasValue());
    EXPECT_EQ(assignments.listForRequest(storedRequest.value().id).value().size(), std::size_t{1});
    // (request, participant) is unique.
    EXPECT_FALSE(assignments.insert(assignment).hasValue());
}

TEST(invalid_coordination_records_are_rejected)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string participantId = insertParticipant(connection, "P");

    ParticipantSkillRepository skills(connection);
    ParticipantSkillRecord skill;
    skill.participantId = participantId;
    skill.skill = "math";
    skill.level = 0; // out of range
    EXPECT_FALSE(skills.upsert(skill).hasValue());

    ParticipantCommitmentRepository commitments(connection);
    ParticipantCommitmentRecord commitment;
    commitment.participantId = participantId;
    commitment.weekday = 1;
    commitment.startMinute = 600;
    commitment.endMinute = 600; // empty window
    EXPECT_FALSE(commitments.insert(commitment).hasValue());

    StudentRequestRepository requests(connection);
    StudentRequestRecord request;
    request.studentId = participantId;
    request.subject = "math";
    request.preferredMinutes = 30;
    request.minimumMinutes = 60; // minimum above preferred
    EXPECT_FALSE(requests.insert(request).hasValue());

    ResourceRepository resources(connection);
    ResourceRecord resource;
    resource.name = "Bad room";
    resource.capacity = 0;
    EXPECT_FALSE(resources.insert(resource).hasValue());

    ResourceBookingRepository bookings(connection);
    ResourceBookingRecord booking;
    booking.resourceId = "not-a-uuid";
    booking.startsAt = at(100);
    booking.endsAt = at(100);
    EXPECT_FALSE(bookings.insert(booking).hasValue());
}
