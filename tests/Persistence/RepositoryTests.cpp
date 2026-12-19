#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include "Core/Uuid.h"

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

TEST(preferenceRepositoryRoundTrip)
{
    testing::TempDir dir;
    const std::string path = dir.file("preferences.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    PreferenceRepository repository(connection.value());

    PreferenceRecord record;
    record.key = "ui.theme";
    record.value = "dark";
    EXPECT_TRUE(repository.upsert(record).ok());
    EXPECT_EQ(record.revision, std::int64_t{1});

    record.value = "light";
    EXPECT_TRUE(repository.upsert(record).ok());
    EXPECT_EQ(record.revision, std::int64_t{2});

    auto fetched = repository.get("ui.theme");
    EXPECT_TRUE(fetched.hasValue());
    EXPECT_TRUE(fetched.value().has_value());
    EXPECT_EQ(fetched.value()->value, std::string("light"));
    EXPECT_EQ(fetched.value()->revision, std::int64_t{2});

    auto all = repository.list();
    EXPECT_TRUE(all.hasValue());
    EXPECT_EQ(all.value().size(), std::size_t{1});

    EXPECT_TRUE(repository.remove("ui.theme").ok());
    auto gone = repository.get("ui.theme");
    EXPECT_TRUE(gone.hasValue());
    EXPECT_FALSE(gone.value().has_value());
    EXPECT_FALSE(repository.remove("ui.theme").ok());
}

TEST(responsibilityRepositoryCrudAndOptimisticUpdate)
{
    testing::TempDir dir;
    const std::string path = dir.file("responsibilities.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    ResponsibilityRepository repository(connection.value());

    ResponsibilityRecord record;
    record.title = "Write thesis chapter";
    record.description = "First draft";
    record.ownerId = "owner-1";
    record.status = "active";
    record.deadline = at(1'800'000'000);

    auto inserted = repository.insert(record);
    EXPECT_TRUE(inserted.hasValue());
    EXPECT_TRUE(core::isUuid(inserted.value().id));
    EXPECT_EQ(inserted.value().revision, std::int64_t{1});
    EXPECT_TRUE(inserted.value().deadline.has_value());
    EXPECT_EQ(inserted.value().deadline.value(), at(1'800'000'000));

    const std::string id = inserted.value().id;
    ResponsibilityRecord stored = inserted.value();

    stored.title = "Write thesis chapter (revised)";
    EXPECT_TRUE(repository.update(stored).ok());

    auto reread = repository.get(id);
    EXPECT_TRUE(reread.hasValue());
    EXPECT_TRUE(reread.value().has_value());
    EXPECT_EQ(reread.value()->title, std::string("Write thesis chapter (revised)"));
    EXPECT_EQ(reread.value()->revision, std::int64_t{2});

    // A stale copy (revision 1) must be rejected, not silently overwrite.
    auto stale = repository.update(inserted.value());
    EXPECT_FALSE(stale.ok());
    EXPECT_TRUE(stale.error().code == core::ErrorCode::Conflict);

    ResponsibilityRecord second;
    second.title = "Prepare slides";
    second.status = "planned";
    auto secondInserted = repository.insert(second);
    EXPECT_TRUE(secondInserted.hasValue());

    auto active = repository.list("active");
    EXPECT_TRUE(active.hasValue());
    EXPECT_EQ(active.value().total, std::int64_t{1});
    EXPECT_EQ(active.value().items.size(), std::size_t{1});
    EXPECT_EQ(active.value().items[0].id, id);

    auto all = repository.list();
    EXPECT_TRUE(all.hasValue());
    EXPECT_EQ(all.value().total, std::int64_t{2});

    EXPECT_TRUE(repository.archive(id).ok());
    auto archived = repository.get(id);
    EXPECT_TRUE(archived.hasValue());
    EXPECT_TRUE(archived.value().has_value());
    EXPECT_EQ(archived.value()->status, std::string("archived"));
    EXPECT_TRUE(archived.value()->archivedAt.has_value());

    EXPECT_TRUE(repository.remove(id).ok());
    auto removed = repository.get(id);
    EXPECT_TRUE(removed.hasValue());
    EXPECT_FALSE(removed.value().has_value());
    EXPECT_FALSE(repository.remove(id).ok());
}

TEST(courseRepositoryRoundTrip)
{
    testing::TempDir dir;
    const std::string path = dir.file("courses.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    CourseRepository repository(connection.value());

    CourseRecord record;
    record.code = "CS-101";
    record.title = "Introduction to Computer Science";
    record.instructor = "Prof. Ada";
    record.credits = 6.0;

    auto inserted = repository.insert(record);
    EXPECT_TRUE(inserted.hasValue());
    const std::string id = inserted.value().id;

    auto fetched = repository.get(id);
    EXPECT_TRUE(fetched.hasValue());
    EXPECT_TRUE(fetched.value().has_value());
    EXPECT_NEAR(fetched.value()->credits, 6.0, 1e-9);

    CourseRecord changed = inserted.value();
    changed.instructor = "Prof. Grace";
    EXPECT_TRUE(repository.update(changed).ok());

    auto reread = repository.get(id);
    EXPECT_TRUE(reread.hasValue());
    EXPECT_TRUE(reread.value().has_value());
    EXPECT_EQ(reread.value()->instructor, std::string("Prof. Grace"));
    EXPECT_EQ(reread.value()->revision, std::int64_t{2});

    auto page = repository.list();
    EXPECT_TRUE(page.hasValue());
    EXPECT_EQ(page.value().total, std::int64_t{1});

    EXPECT_TRUE(repository.archive(id).ok());
    auto archived = repository.get(id);
    EXPECT_TRUE(archived.hasValue());
    EXPECT_TRUE(archived.value().has_value());
    EXPECT_EQ(archived.value()->status, std::string("archived"));

    EXPECT_TRUE(repository.remove(id).ok());
    EXPECT_FALSE(repository.remove(id).ok());
}

TEST(calendarEventRepositoryUsesDefaultCalendar)
{
    testing::TempDir dir;
    const std::string path = dir.file("events.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    CalendarEventRepository repository(connection.value());

    CalendarEventRecord event;
    event.title = "Study block";
    event.startsAt = at(1'700'000'000);
    event.endsAt = at(1'700'003'600);
    // calendarId deliberately empty: the default calendar is created on demand.

    auto inserted = repository.insert(event);
    EXPECT_TRUE(inserted.hasValue());
    EXPECT_FALSE(inserted.value().calendarId.empty());
    const std::string id = inserted.value().id;

    auto inRange = repository.listInRange(at(1'700'001'800), at(1'700'007'200));
    EXPECT_TRUE(inRange.hasValue());
    EXPECT_EQ(inRange.value().total, std::int64_t{1});
    EXPECT_EQ(inRange.value().items[0].id, id);

    auto outside = repository.listInRange(at(1'700'100'000), at(1'700'200'000));
    EXPECT_TRUE(outside.hasValue());
    EXPECT_EQ(outside.value().total, std::int64_t{0});

    CalendarEventRecord changed = inserted.value();
    changed.title = "Study block (moved)";
    changed.startsAt = at(1'700'007'200);
    changed.endsAt = at(1'700'010'800);
    EXPECT_TRUE(repository.update(changed).ok());

    auto reread = repository.get(id);
    EXPECT_TRUE(reread.hasValue());
    EXPECT_TRUE(reread.value().has_value());
    EXPECT_EQ(reread.value()->title, std::string("Study block (moved)"));

    // Soft delete: the row survives, but repositories stop returning it.
    EXPECT_TRUE(repository.remove(id).ok());
    auto gone = repository.get(id);
    EXPECT_TRUE(gone.hasValue());
    EXPECT_FALSE(gone.value().has_value());
    auto afterDelete = repository.listInRange(at(0), at(2'000'000'000));
    EXPECT_TRUE(afterDelete.hasValue());
    EXPECT_EQ(afterDelete.value().total, std::int64_t{0});
}

TEST(repositoriesShareTransactions)
{
    testing::TempDir dir;
    const std::string path = dir.file("shared-tx.db");
    EXPECT_TRUE(createNewDatabase(path).ok());
    auto connection = Connection::open(path, OpenMode::ReadWrite);
    EXPECT_TRUE(connection.hasValue());

    ResponsibilityRepository responsibilities(connection.value());
    PreferenceRepository preferences(connection.value());

    {
        auto transaction = Transaction::begin(connection.value());
        EXPECT_TRUE(transaction.hasValue());

        ResponsibilityRecord record;
        record.title = "Atomic work";
        EXPECT_TRUE(responsibilities.insert(record).hasValue());

        PreferenceRecord preference;
        preference.key = "atomic";
        preference.value = "yes";
        EXPECT_TRUE(preferences.upsert(preference).ok());

        EXPECT_TRUE(transaction.value().rollback().ok());
    }

    auto page = responsibilities.list();
    EXPECT_TRUE(page.hasValue());
    EXPECT_EQ(page.value().total, std::int64_t{0});
    auto preference = preferences.get("atomic");
    EXPECT_TRUE(preference.hasValue());
    EXPECT_FALSE(preference.value().has_value());
}
