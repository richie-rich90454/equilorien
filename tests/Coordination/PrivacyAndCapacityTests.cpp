#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/AvailabilityPackage.h"
#include "Coordination/Meeting.h"
#include "Coordination/OfflineForm.h"
#include "Coordination/Tutoring.h"

#include <chrono>
#include <string>

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;
namespace core = equilorien::core;

namespace {

AvailabilityPackage makePackage(bool shareable, PrivacyRestriction privacy)
{
    AvailabilityPackage package;
    package.packageId = "pkg";
    package.requestId = "req";
    package.participant = participantId("p1");
    package.participantDisplayName = "Pat";
    package.privacy = privacy;
    package.shareable = shareable;
    package.confirmed = true;
    package.entries.push_back(
        entry(span(2026, 3, 2, 10, 0, 60), AvailabilityState::Available, "private-note-xyz"));
    return package;
}

TutorProfile tutor(std::string id, int maximum)
{
    TutorProfile profile;
    profile.id = participantId(std::move(id));
    profile.subjects = {"math"};
    profile.maxWeeklySessions = maximum;
    return profile;
}

StudentRequest student(std::string id)
{
    StudentRequest request;
    request.id = participantId(std::move(id));
    request.subject = "math";
    request.preferredDuration = Duration::fromMinutes(60);
    request.minimumDuration = Duration::fromMinutes(30);
    return request;
}

} // namespace

TEST(privacy_owner_always_reads_own_availability)
{
    const auto decision = shareAvailabilityPackage(makePackage(false, PrivacyRestriction::Private),
                                                   ShareAudience::Owner);
    EXPECT_TRUE(decision.allowed);
    EXPECT_EQ(decision.package.entries.size(), 1u);
}

TEST(privacy_unshareable_package_is_redacted_for_others)
{
    const auto decision = shareAvailabilityPackage(makePackage(false, PrivacyRestriction::Public),
                                                   ShareAudience::Organizer);
    EXPECT_FALSE(decision.allowed);
    EXPECT_TRUE(decision.package.entries.empty());
    EXPECT_TRUE(decision.package.participant.empty());
    EXPECT_TRUE(decision.package.participantDisplayName.empty());
    EXPECT_TRUE(decision.reason.find("not shareable") != std::string::npos);
}

TEST(privacy_restriction_gates_each_audience)
{
    EXPECT_FALSE(shareAvailabilityPackage(makePackage(true, PrivacyRestriction::Private),
                                          ShareAudience::Organizer).allowed);
    EXPECT_TRUE(shareAvailabilityPackage(makePackage(true, PrivacyRestriction::OrganizerOnly),
                                         ShareAudience::Organizer).allowed);
    EXPECT_FALSE(shareAvailabilityPackage(makePackage(true, PrivacyRestriction::OrganizerOnly),
                                          ShareAudience::Group).allowed);
    EXPECT_TRUE(shareAvailabilityPackage(makePackage(true, PrivacyRestriction::SharedWithGroup),
                                         ShareAudience::Group).allowed);
    EXPECT_FALSE(shareAvailabilityPackage(makePackage(true, PrivacyRestriction::SharedWithGroup),
                                          ShareAudience::Public).allowed);
    EXPECT_TRUE(shareAvailabilityPackage(makePackage(true, PrivacyRestriction::Public),
                                         ShareAudience::Public).allowed);
}

TEST(privacy_local_serialization_keeps_data_but_shared_does_not)
{
    const AvailabilityPackage package = makePackage(false, PrivacyRestriction::Private);
    const std::string local = serializeAvailabilityPackage(package);
    EXPECT_TRUE(local.find("private-note-xyz") != std::string::npos);

    const std::string shared = serializeSharedAvailabilityPackage(package, ShareAudience::Organizer);
    EXPECT_TRUE(shared.find("private-note-xyz") == std::string::npos);
    EXPECT_TRUE(shared.find("Pat") == std::string::npos);
}

TEST(privacy_offline_form_omits_identity_when_not_shareable)
{
    OfflineFormOptions options;
    options.participantDisplayName = "Pat";
    options.participantId = "p1";
    options.privacy = PrivacyRestriction::Private;
    options.shareable = false;
    std::string html = generateOfflineAvailabilityForm(options);
    EXPECT_TRUE(html.find("Pat") == std::string::npos);
    EXPECT_TRUE(html.find("local-only") != std::string::npos);

    options.privacy = PrivacyRestriction::SharedWithGroup;
    options.shareable = true;
    html = generateOfflineAvailabilityForm(options);
    EXPECT_TRUE(html.find("Pat") != std::string::npos);
}

TEST(meeting_enforces_participant_concurrency_capacity)
{
    CoordinationWorld world;
    auto ana = makeParticipant("ana", "Ana");
    ana.maxConcurrentObligations = 0;
    addParticipant(world, ana);
    markAvailable(world, ana.id, span(2026, 3, 2, 10, 0, 60));

    MeetingRequest request;
    request.searchWindow = span(2026, 3, 2, 10, 0, 60);
    request.possibleDurations = {Duration::fromMinutes(60)};
    request.required = {{ana.id, {}}};

    const auto blocked = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(blocked.status, core::SolverStatus::NoFeasibleWithinLimit);

    world.participants.front().maxConcurrentObligations = 1;
    const auto allowed = optimizeMeeting(request, world, utcZone());
    EXPECT_EQ(allowed.status, core::SolverStatus::FeasibleHeuristic);
}

TEST(tutoring_enforces_max_concurrent_obligations)
{
    CoordinationWorld world;
    const auto first = makeParticipant("s1", "Sam");
    const auto second = makeParticipant("s2", "Sara");
    const auto tina = makeParticipant("t1", "Tina");
    addParticipant(world, first);
    addParticipant(world, second);
    addParticipant(world, tina);
    markAvailable(world, first.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, second.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, tina.id, span(2026, 3, 2, 10, 0, 60));

    TutoringRequest request;
    request.planningWindow = span(2026, 3, 2, 9, 0, 240);
    request.students = {student("s1"), student("s2")};
    request.tutors = {tutor("t1", 2)};

    const TutoringPlan one = allocateTutoring(request, world, TutoringHistory{}, utcZone());
    EXPECT_EQ(one.assignments.size(), 1u);

    world.participants.back().maxConcurrentObligations = 2;
    const TutoringPlan two = allocateTutoring(request, world, TutoringHistory{}, utcZone());
    EXPECT_EQ(two.assignments.size(), 2u);
}

TEST(tutoring_respects_student_assignment_capacity)
{
    CoordinationWorld world;
    auto sam = makeParticipant("s1", "Sam");
    sam.assignmentCapacity = 0;
    const auto tina = makeParticipant("t1", "Tina");
    addParticipant(world, sam);
    addParticipant(world, tina);
    markAvailable(world, sam.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, tina.id, span(2026, 3, 2, 10, 0, 60));

    TutoringRequest request;
    request.planningWindow = span(2026, 3, 2, 9, 0, 240);
    request.students = {student("s1")};
    request.tutors = {tutor("t1", 1)};

    const TutoringPlan plan = allocateTutoring(request, world, TutoringHistory{}, utcZone());
    EXPECT_TRUE(plan.assignments.empty());
    EXPECT_EQ(plan.unassignedExplanations.size(), 1u);
    if (!plan.unassignedExplanations.empty()) {
        EXPECT_TRUE(plan.unassignedExplanations.front().find("assignment capacity") != std::string::npos);
    }
}
