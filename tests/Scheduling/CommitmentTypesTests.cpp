#include "TestHarness.h"

#include "Scheduling/Entities.h"

#include <chrono>

using namespace equilorien;
using namespace equilorien::scheduling;

namespace {

core::Instant at(std::int64_t hours)
{
    return core::Instant(std::chrono::hours(hours));
}

} // namespace

TEST(appointmentIsACommitmentNotAResponsibility)
{
    Appointment appointment;
    appointment.title = "Tutoring";
    appointment.agreedTime = core::Interval(at(10), at(11));
    appointment.kind = AppointmentKind::Fixed;
    appointment.confirmation = ConfirmationState::Confirmed;
    EXPECT_FALSE(appointment.isMovable());

    appointment.kind = AppointmentKind::Negotiable;
    appointment.reschedulable = true;
    appointment.confirmation = ConfirmationState::Tentative;
    EXPECT_TRUE(appointment.isMovable());
    // A movable appointment is not silently frozen into the calendar.
    EXPECT_FALSE(appointment.asConstraint().has_value());

    const auto fixed = [&appointment] {
        Appointment copy = appointment;
        copy.kind = AppointmentKind::Fixed;
        return copy.asConstraint();
    }();
    EXPECT_TRUE(fixed.has_value());
    if (fixed) {
        EXPECT_EQ(fixed->interval.begin(), appointment.agreedTime.begin());
        EXPECT_EQ(fixed->interval.end(), appointment.agreedTime.end());
        EXPECT_EQ(fixed->participantIds.size(), appointment.participantIds.size());
    }

    // A confirmed agreement is no longer a free decision variable even when it
    // is formally negotiable.
    appointment.confirmation = ConfirmationState::Confirmed;
    EXPECT_FALSE(appointment.isMovable());
}

TEST(deadlineIsATemporalConditionOnASubject)
{
    Deadline deadline;
    deadline.id = "d1";
    deadline.at = at(10);
    deadline.kind = DeadlineKind::Hard;
    deadline.subjectKind = "responsibility";
    deadline.subjectId = "r1";
    deadline.gracePeriod = core::Duration::fromMinutes(30);

    EXPECT_TRUE(deadline.isLate(at(10) + std::chrono::minutes(31)));
    EXPECT_FALSE(deadline.isLate(at(10) + std::chrono::minutes(30)));
    EXPECT_EQ(std::string(toString(deadline.kind)), std::string("hard"));

    // A deadline without a declared grace period tolerates no lateness.
    deadline.gracePeriod = std::nullopt;
    EXPECT_TRUE(deadline.isLate(at(10) + std::chrono::seconds(1)));
}

TEST(sessionShapeDefaultsLeaveTheSchedulerUnchanged)
{
    SessionShape shape;
    EXPECT_TRUE(shape.isDefault());
    shape.preferredLength = core::Duration::fromMinutes(25);
    EXPECT_FALSE(shape.isDefault());
}
