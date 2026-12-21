#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"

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

TEST(appointmentRoundTripsWithItsParticipants)
{
    testing::PersistenceFixture fixture;
    AppointmentRepository repository(fixture.connection());

    AppointmentRecord record;
    record.title = "Tutoring session";
    record.startsAt = at(1'000);
    record.endsAt = at(4'600);
    record.kind = "negotiable";
    record.location = "Library room 2";
    record.requiredPreparationMinutes = 30;
    record.travelMinutes = 15;
    record.cancellationNoticeMinutes = 24 * 60;
    record.reschedulable = true;
    record.participantInconvenience = 2;
    record.alternativeArrangements = "online";
    record.confirmationState = "tentative";
    record.participantIds = {"tutor", "student"};

    auto stored = repository.insert(record);
    EXPECT_TRUE(stored.hasValue());
    if (!stored.hasValue()) {
        return;
    }
    EXPECT_FALSE(stored.value().id.empty());

    auto fetched = repository.get(stored.value().id);
    EXPECT_TRUE(fetched.hasValue());
    EXPECT_TRUE(fetched.value().has_value());
    if (fetched.hasValue() && fetched.value()) {
        const AppointmentRecord& read = *fetched.value();
        EXPECT_EQ(read.title, std::string("Tutoring session"));
        EXPECT_EQ(read.startsAt, at(1'000));
        EXPECT_EQ(read.endsAt, at(4'600));
        EXPECT_EQ(read.kind, std::string("negotiable"));
        EXPECT_TRUE(read.reschedulable);
        EXPECT_EQ(read.participantIds.size(), std::size_t{2});
    }

    // Listed by overlap, not only by full containment.
    auto listed = repository.listInRange(at(2'000), at(3'000));
    EXPECT_TRUE(listed.hasValue());
    EXPECT_EQ(listed.value().size(), std::size_t{1});
    auto outside = repository.listInRange(at(5'000), at(6'000));
    EXPECT_TRUE(outside.hasValue());
    EXPECT_TRUE(outside.value().empty());

    // Update replaces the participant set instead of accumulating it.
    AppointmentRecord updated = stored.value();
    updated.location = "Online";
    updated.participantIds = {"tutor"};
    EXPECT_TRUE(repository.update(updated).ok());
    auto reread = repository.get(updated.id);
    EXPECT_TRUE(reread.hasValue() && reread.value().has_value());
    if (reread.hasValue() && reread.value()) {
        EXPECT_EQ(reread.value()->location, std::string("Online"));
        EXPECT_EQ(reread.value()->participantIds.size(), std::size_t{1});
    }

    EXPECT_TRUE(repository.remove(updated.id).ok());
    auto gone = repository.get(updated.id);
    EXPECT_TRUE(gone.hasValue());
    EXPECT_FALSE(gone.value().has_value());
}

TEST(appointmentRejectsInvalidRecords)
{
    testing::PersistenceFixture fixture;
    AppointmentRepository repository(fixture.connection());

    AppointmentRecord noTitle;
    noTitle.startsAt = at(100);
    noTitle.endsAt = at(200);
    EXPECT_FALSE(repository.insert(noTitle).hasValue());

    AppointmentRecord backwards;
    backwards.title = "Backwards";
    backwards.startsAt = at(200);
    backwards.endsAt = at(100);
    EXPECT_FALSE(repository.insert(backwards).hasValue());
}

TEST(deadlineIsAnEntityAttachedToItsSubject)
{
    testing::PersistenceFixture fixture;
    DeadlineRepository repository(fixture.connection());

    DeadlineRecord record;
    record.label = "Competition registration";
    record.at = at(10'000);
    record.kind = "hard";
    record.subjectKind = "responsibility";
    record.subjectId = "r-1";
    record.affectsEligibility = true;
    record.graceMinutes = 15;
    record.timeZone = "Europe/Berlin";

    auto stored = repository.insert(record);
    EXPECT_TRUE(stored.hasValue());
    if (!stored.hasValue()) {
        return;
    }

    auto forSubject = repository.listForSubject("responsibility", "r-1");
    EXPECT_TRUE(forSubject.hasValue());
    EXPECT_EQ(forSubject.value().size(), std::size_t{1});
    if (!forSubject.value().empty()) {
        EXPECT_TRUE(forSubject.value().front().affectsEligibility);
        EXPECT_EQ(forSubject.value().front().graceMinutes.value_or(-1), std::int64_t{15});
        EXPECT_EQ(forSubject.value().front().timeZone, std::string("Europe/Berlin"));
    }
    auto otherSubject = repository.listForSubject("assessment", "r-1");
    EXPECT_TRUE(otherSubject.hasValue());
    EXPECT_TRUE(otherSubject.value().empty());

    auto upTo = repository.listUpTo(at(10'000));
    EXPECT_TRUE(upTo.hasValue());
    EXPECT_EQ(upTo.value().size(), std::size_t{1});
    auto before = repository.listUpTo(at(9'999));
    EXPECT_TRUE(before.hasValue());
    EXPECT_TRUE(before.value().empty());

    stored.value().kind = "soft";
    stored.value().graceMinutes = std::nullopt;
    EXPECT_TRUE(repository.update(stored.value()).ok());
    auto reread = repository.get(stored.value().id);
    EXPECT_TRUE(reread.hasValue() && reread.value().has_value());
    if (reread.hasValue() && reread.value()) {
        EXPECT_EQ(reread.value()->kind, std::string("soft"));
        EXPECT_FALSE(reread.value()->graceMinutes.has_value());
    }

    EXPECT_TRUE(repository.remove(stored.value().id).ok());
    EXPECT_TRUE(repository.get(stored.value().id).hasValue());
    EXPECT_FALSE(repository.get(stored.value().id).value().has_value());
}
