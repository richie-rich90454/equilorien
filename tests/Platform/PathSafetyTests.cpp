#include "Platform/Paths.h"
#include "TestHarness.h"

using namespace equilorien::platform;

TEST(normalize_rejects_traversal)
{
    EXPECT_FALSE(normalizePath("../etc/passwd").hasValue());
    EXPECT_FALSE(normalizePath("a/../../b").hasValue());
    EXPECT_FALSE(normalizePath("C:\\Windows\\..\\..\\x").hasValue());
    EXPECT_FALSE(normalizePath("..").hasValue());
    EXPECT_FALSE(normalizePath("").hasValue());
}

TEST(normalize_collapses_dot_and_repeated_separators)
{
    auto relative = normalizePath("./a//b/./c");
    EXPECT_TRUE(relative.hasValue());
    if (relative) {
        EXPECT_EQ(relative.value(), "a/b/c");
    }

    auto windows = normalizePath("c:\\Users\\me\\Desktop\\");
    EXPECT_TRUE(windows.hasValue());
    if (windows) {
        EXPECT_EQ(windows.value(), "C:/Users/me/Desktop");
    }

    auto posix = normalizePath("/var//log/./app");
    EXPECT_TRUE(posix.hasValue());
    if (posix) {
        EXPECT_EQ(posix.value(), "/var/log/app");
    }
}

TEST(is_within_is_component_wise)
{
    auto application = parsePath("C:/app");
    auto database = parsePath("C:/app/data/db.sqlite");
    auto sibling = parsePath("C:/application/db.sqlite");
    auto otherDrive = parsePath("D:/app/data/db.sqlite");
    auto upperCase = parsePath("c:/APP/data/db.sqlite");

    EXPECT_TRUE(application.hasValue());
    EXPECT_TRUE(database.hasValue());
    EXPECT_TRUE(sibling.hasValue());
    EXPECT_TRUE(otherDrive.hasValue());
    EXPECT_TRUE(upperCase.hasValue());
    if (!application || !database || !sibling || !otherDrive || !upperCase) {
        return;
    }

    EXPECT_TRUE(isWithin(database.value(), application.value()));
    EXPECT_TRUE(isWithin(application.value(), application.value()));
    EXPECT_FALSE(isWithin(sibling.value(), application.value()));
    EXPECT_FALSE(isWithin(otherDrive.value(), application.value()));
    EXPECT_TRUE(isWithin(upperCase.value(), application.value()));
}

TEST(join_rejects_traversal_and_absolute_children)
{
    EXPECT_FALSE(joinPath("C:/app", "../escape").hasValue());
    EXPECT_FALSE(joinPath("C:/app", "C:/elsewhere").hasValue());

    auto joined = joinPath("C:/app", "settings");
    EXPECT_TRUE(joined.hasValue());
    if (joined) {
        EXPECT_EQ(joined.value(), "C:/app/settings");
    }

    auto rooted = joinPath("C:/", "settings");
    EXPECT_TRUE(rooted.hasValue());
    if (rooted) {
        EXPECT_EQ(rooted.value(), "C:/settings");
    }
}

TEST(database_in_read_only_application_directory_requires_explicit_read_only)
{
    auto rejected = validateDatabasePath(
        "C:/app/data.db", "C:/app", false, DatabaseAccessMode::ReadWrite);
    EXPECT_FALSE(rejected.hasValue());

    auto readOnly = validateDatabasePath(
        "C:/app/data.db", "C:/app", false, DatabaseAccessMode::ReadOnly);
    EXPECT_TRUE(readOnly.hasValue());
    if (readOnly) {
        EXPECT_EQ(readOnly.value().accessMode, DatabaseAccessMode::ReadOnly);
        EXPECT_TRUE(readOnly.value().insideApplicationDirectory);
        EXPECT_TRUE(readOnly.value().readOnlyBecauseOfApplicationDirectory);
    }

    auto outside = validateDatabasePath(
        "D:/data.db", "C:/app", false, DatabaseAccessMode::ReadWrite);
    EXPECT_TRUE(outside.hasValue());
    if (outside) {
        EXPECT_EQ(outside.value().accessMode, DatabaseAccessMode::ReadWrite);
        EXPECT_FALSE(outside.value().insideApplicationDirectory);
    }

    auto writable = validateDatabasePath(
        "C:/app/data.db", "C:/app", true, DatabaseAccessMode::ReadWrite);
    EXPECT_TRUE(writable.hasValue());
    if (writable) {
        EXPECT_EQ(writable.value().accessMode, DatabaseAccessMode::ReadWrite);
        EXPECT_FALSE(writable.value().readOnlyBecauseOfApplicationDirectory);
    }
}

TEST(database_path_with_traversal_is_rejected)
{
    auto decision = validateDatabasePath(
        "C:/app/../secret.db", "C:/app", true, DatabaseAccessMode::ReadWrite);
    EXPECT_FALSE(decision.hasValue());
}
