#include "Platform/Paths.h"
#include "Platform/PortableMode.h"
#include "Platform/TempDirectory.h"
#include "TestHarness.h"

#include <fstream>
#include <optional>
#include <string>

using namespace equilorien::platform;

TEST(portable_flag_is_detected_next_to_the_executable)
{
    equilorien::testing::TempDirectory directory("equilorien-portable-flag");
    EXPECT_FALSE(hasPortableFlag(directory.string()));

    std::ofstream(directory.path() / kPortableFlagName) << "portable";
    EXPECT_TRUE(hasPortableFlag(directory.string()));
}

TEST(portable_layout_places_data_directories_under_the_data_location)
{
    auto layout = resolvePortableLayout("C:/portable");
    EXPECT_TRUE(layout.hasValue());
    if (!layout) {
        return;
    }
    EXPECT_EQ(layout.value().dataDirectory, "C:/portable");
    EXPECT_EQ(layout.value().settingsDirectory, "C:/portable/settings");
    EXPECT_EQ(layout.value().logsDirectory, "C:/portable/logs");
    EXPECT_EQ(layout.value().cacheDirectory, "C:/portable/cache");
    EXPECT_EQ(layout.value().backupsDirectory, "C:/portable/backups");
}

TEST(portable_layout_rejects_traversal)
{
    EXPECT_FALSE(resolvePortableLayout("C:/portable/../elsewhere").hasValue());
}

TEST(writability_probe_is_injectable)
{
    equilorien::testing::TempDirectory directory("equilorien-probe");
    const std::string executable = (directory.path() / "Equilorien.exe").string();

    const PortableEnvironment readOnly = inspectPortableEnvironment(
        executable, "C:/user/settings", [](const std::string&) { return false; });
    EXPECT_FALSE(readOnly.applicationDirectoryWritable);
    EXPECT_FALSE(readOnly.portableFlagPresent);
    EXPECT_EQ(readOnly.executableDirectory, directory.string());

    const PortableEnvironment writable = inspectPortableEnvironment(
        executable, "C:/user/settings", [](const std::string&) { return true; });
    EXPECT_TRUE(writable.applicationDirectoryWritable);

    EXPECT_TRUE(directoryIsWritable(directory.string()));
}

TEST(resolver_uses_portable_settings_when_writable)
{
    PortableEnvironment environment;
    environment.executableDirectory = "C:/portable";
    environment.portableFlagPresent = true;
    environment.applicationDirectoryWritable = true;
    environment.userSettingsDirectory = "C:/user/settings";

    auto decision = resolveSettingsLocation(environment, std::nullopt);
    EXPECT_TRUE(decision.hasValue());
    if (!decision) {
        return;
    }
    EXPECT_EQ(decision.value().kind, SettingsLocationKind::PortableWritable);
    EXPECT_EQ(decision.value().settingsDirectory, "C:/portable/settings");
    EXPECT_TRUE(decision.value().persistent);
    EXPECT_TRUE(decision.value().reason.find("portable") != std::string::npos);
}

TEST(read_only_portable_directory_never_redirects_silently)
{
    PortableEnvironment environment;
    environment.executableDirectory = "C:/portable";
    environment.portableFlagPresent = true;
    environment.applicationDirectoryWritable = false;
    environment.userSettingsDirectory = "C:/user/settings";

    auto undecided = resolveSettingsLocation(environment, std::nullopt);
    EXPECT_FALSE(undecided.hasValue());

    auto fallback = resolveSettingsLocation(
        environment, SettingsDecisionChoice::UseWritableSettingsDirectory);
    EXPECT_TRUE(fallback.hasValue());
    if (fallback) {
        EXPECT_EQ(fallback.value().kind, SettingsLocationKind::PortableReadOnlyFallback);
        EXPECT_EQ(fallback.value().settingsDirectory, "C:/user/settings");
        EXPECT_TRUE(fallback.value().persistent);
    }

    auto limited = resolveSettingsLocation(
        environment, SettingsDecisionChoice::LimitedPersistence);
    EXPECT_TRUE(limited.hasValue());
    if (limited) {
        EXPECT_EQ(limited.value().kind, SettingsLocationKind::PortableReadOnlyFallback);
        EXPECT_TRUE(limited.value().settingsDirectory.empty());
        EXPECT_FALSE(limited.value().persistent);
    }

    auto readOnlyDatabase = resolveSettingsLocation(
        environment, SettingsDecisionChoice::OpenDatabaseReadOnly);
    EXPECT_TRUE(readOnlyDatabase.hasValue());
    if (readOnlyDatabase) {
        EXPECT_EQ(readOnlyDatabase.value().kind, SettingsLocationKind::PortableReadOnlyFallback);
        EXPECT_EQ(readOnlyDatabase.value().settingsDirectory, "C:/portable/settings");
        EXPECT_FALSE(readOnlyDatabase.value().persistent);
    }
}

TEST(non_portable_installation_uses_the_conventional_location)
{
    PortableEnvironment environment;
    environment.executableDirectory = "C:/Program Files/Equilorien";
    environment.portableFlagPresent = false;
    environment.applicationDirectoryWritable = false;
    environment.userSettingsDirectory = "C:/user/settings";

    auto decision = resolveSettingsLocation(environment, std::nullopt);
    EXPECT_TRUE(decision.hasValue());
    if (!decision) {
        return;
    }
    EXPECT_EQ(decision.value().kind, SettingsLocationKind::ConventionalUser);
    EXPECT_EQ(decision.value().settingsDirectory, "C:/user/settings");
    EXPECT_TRUE(decision.value().reason.find("not portable") != std::string::npos);
}
