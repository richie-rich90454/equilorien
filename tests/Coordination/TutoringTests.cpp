#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/Tutoring.h"

#include <algorithm>
#include <chrono>
#include <string>

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;
namespace core = equilorien::core;

namespace {

bool hasReason(const std::vector<std::string>& reasons, const std::string& needle)
{
    return std::any_of(reasons.begin(), reasons.end(),
                       [&](const std::string& reason) { return reason.find(needle) != std::string::npos; });
}

StudentRequest studentRequest(const ParticipantId& id, std::string subject)
{
    StudentRequest request;
    request.id = id;
    request.subject = std::move(subject);
    request.preferredDuration = Duration::fromMinutes(60);
    request.minimumDuration = Duration::fromMinutes(30);
    return request;
}

TutorProfile tutorProfile(const ParticipantId& id, std::vector<std::string> subjects, int maximum = 4)
{
    TutorProfile profile;
    profile.id = id;
    profile.subjects = std::move(subjects);
    profile.maxWeeklySessions = maximum;
    return profile;
}

} // namespace

TEST(tutoring_matching_explains_alternatives)
{
    CoordinationWorld world;
    const auto student = makeParticipant("s1", "Sam");
    const auto tina = makeParticipant("t1", "Tina");
    const auto tom = makeParticipant("t2", "Tom");
    addParticipant(world, student);
    addParticipant(world, tina);
    addParticipant(world, tom);
    markAvailable(world, student.id, span(2026, 3, 2, 10, 0, 120));
    markAvailable(world, tina.id, span(2026, 3, 2, 10, 0, 120));
    markAvailable(world, tom.id, span(2026, 3, 2, 11, 0, 60));

    TutoringRequest request;
    request.planningWindow = span(2026, 3, 2, 9, 0, 300);
    request.students.push_back(studentRequest(student.id, "math"));
    request.tutors.push_back(tutorProfile(tina.id, {"math"}, 2));
    request.tutors.push_back(tutorProfile(tom.id, {"math"}, 2));

    const TutoringPlan plan = allocateTutoring(request, world, TutoringHistory{}, utcZone());
    EXPECT_EQ(plan.status, core::SolverStatus::FeasibleHeuristic);
    EXPECT_EQ(plan.assignments.size(), 1u);
    if (!plan.assignments.empty()) {
        EXPECT_EQ(plan.assignments.front().tutor, tina.id);
        EXPECT_TRUE(hasReason(plan.assignments.front().reasons, "subject"));
        EXPECT_FALSE(plan.assignments.front().alternatives.empty());
    }
}

TEST(tutoring_tutor_with_exactly_one_slot_is_found)
{
    CoordinationWorld world;
    const auto student = makeParticipant("s1", "Sam");
    const auto tutor = makeParticipant("t1", "Tina");
    addParticipant(world, student);
    addParticipant(world, tutor);
    markAvailable(world, student.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, tutor.id, span(2026, 3, 2, 10, 0, 60));

    TutoringRequest request;
    request.planningWindow = span(2026, 3, 2, 9, 0, 240);
    StudentRequest need = studentRequest(student.id, "physics");
    need.minimumDuration = Duration::fromMinutes(60);
    request.students.push_back(need);
    request.tutors.push_back(tutorProfile(tutor.id, {"physics"}, 1));

    const TutoringPlan plan = allocateTutoring(request, world, TutoringHistory{}, utcZone());
    EXPECT_EQ(plan.assignments.size(), 1u);
    if (!plan.assignments.empty()) {
        EXPECT_EQ(plan.assignments.front().interval.begin(), utc(2026, 3, 2, 10, 0));
        EXPECT_EQ(plan.assignments.front().interval.end(), utc(2026, 3, 2, 11, 0));
        EXPECT_TRUE(hasReason(plan.assignments.front().reasons, "only one mutually available slot"));
    }
}

TEST(tutoring_reports_repeated_cancellations_factually)
{
    CoordinationWorld world;
    const auto student = makeParticipant("s1", "Sam");
    const auto tutor = makeParticipant("t1", "Tina");
    addParticipant(world, student);
    addParticipant(world, tutor);
    markAvailable(world, student.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, tutor.id, span(2026, 3, 2, 10, 0, 60));

    TutoringHistory history;
    history.cancellationsByPair[{tutor.id, student.id}] = 2;

    TutoringRequest request;
    request.planningWindow = span(2026, 3, 2, 9, 0, 240);
    request.students.push_back(studentRequest(student.id, "math"));
    request.tutors.push_back(tutorProfile(tutor.id, {"math"}, 1));

    const TutoringPlan plan = allocateTutoring(request, world, history, utcZone());
    EXPECT_EQ(plan.assignments.size(), 1u);
    if (!plan.assignments.empty()) {
        EXPECT_TRUE(hasReason(plan.assignments.front().reasons, "2 earlier cancellation"));
    }
}

TEST(tutoring_partial_reschedule_after_cancellation)
{
    CoordinationWorld world;
    const auto student = makeParticipant("s1", "Sam");
    const auto tutor = makeParticipant("t1", "Tina");
    addParticipant(world, student);
    addParticipant(world, tutor);
    markAvailable(world, tutor.id, span(2026, 3, 2, 14, 0, 60));
    markAvailable(world, student.id, span(2026, 3, 2, 14, 30, 30));

    TutoringAssignment canceled;
    canceled.tutor = tutor.id;
    canceled.student = student.id;
    canceled.subject = "math";
    canceled.interval = span(2026, 3, 2, 10, 0, 60);
    canceled.duration = Duration::fromMinutes(60);

    const auto plan = rescheduleTutoringSession(canceled, world, span(2026, 3, 2, 14, 0, 120),
                                                TutoringHistory{}, utcZone(), Duration::fromMinutes(30),
                                                std::chrono::minutes{30});
    EXPECT_FALSE(plan.options.empty());
    if (!plan.options.empty()) {
        EXPECT_TRUE(hasReason(plan.options.front().reasons, "shorter session"));
        EXPECT_EQ(plan.options.front().duration, Duration::fromMinutes(30));
        EXPECT_EQ(plan.options.front().interval.begin(), utc(2026, 3, 2, 14, 30));
    }
}

TEST(tutoring_multiple_matches_respect_workload)
{
    CoordinationWorld world;
    const auto first = makeParticipant("s1", "Sam");
    const auto second = makeParticipant("s2", "Sara");
    const auto tutor = makeParticipant("t1", "Tina");
    addParticipant(world, first);
    addParticipant(world, second);
    addParticipant(world, tutor);
    markAvailable(world, first.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, second.id, span(2026, 3, 2, 10, 0, 60));
    markAvailable(world, tutor.id, span(2026, 3, 2, 10, 0, 60));

    TutoringRequest request;
    request.planningWindow = span(2026, 3, 2, 9, 0, 240);
    request.students.push_back(studentRequest(first.id, "math"));
    request.students.push_back(studentRequest(second.id, "math"));
    request.tutors.push_back(tutorProfile(tutor.id, {"math"}, 1));

    const TutoringPlan plan = allocateTutoring(request, world, TutoringHistory{}, utcZone());
    EXPECT_EQ(plan.assignments.size(), 1u);
    EXPECT_EQ(plan.unassignedExplanations.size(), 1u);
    if (!plan.unassignedExplanations.empty()) {
        EXPECT_TRUE(plan.unassignedExplanations.front().find("workload") != std::string::npos);
    }
}
