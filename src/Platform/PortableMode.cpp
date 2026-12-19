#include "Platform/PortableMode.h"

#include "Platform/Paths.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace equilorien::platform {
namespace {

std::atomic<unsigned> probeCounter{0};

} // namespace

core::Result<PortableLayout> resolvePortableLayout(const std::string& dataDirectory)
{
    auto normalized = normalizePath(dataDirectory);
    if (!normalized) {
        return normalized.error();
    }

    auto settings = joinPath(normalized.value(), "settings");
    if (!settings) {
        return settings.error();
    }
    auto logs = joinPath(normalized.value(), "logs");
    if (!logs) {
        return logs.error();
    }
    auto cache = joinPath(normalized.value(), "cache");
    if (!cache) {
        return cache.error();
    }
    auto backups = joinPath(normalized.value(), "backups");
    if (!backups) {
        return backups.error();
    }

    PortableLayout layout;
    layout.dataDirectory = normalized.value();
    layout.settingsDirectory = settings.take();
    layout.logsDirectory = logs.take();
    layout.cacheDirectory = cache.take();
    layout.backupsDirectory = backups.take();
    return layout;
}

bool hasPortableFlag(const std::string& executableDirectory)
{
    if (executableDirectory.empty()) {
        return false;
    }
    std::error_code error;
    const std::filesystem::path marker =
        std::filesystem::path(executableDirectory) / kPortableFlagName;
    const bool exists = std::filesystem::exists(marker, error);
    return exists && !error;
}

bool directoryIsWritable(const std::string& directory)
{
    if (directory.empty()) {
        return false;
    }
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error) || error) {
        return false;
    }

    const std::filesystem::path probe = std::filesystem::path(directory)
        / (".equilorien-write-probe-" + std::to_string(probeCounter.fetch_add(1)));

    std::ofstream stream(probe, std::ios::out | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream << "probe";
    stream.close();
    const bool written = !stream.fail();

    std::error_code removeError;
    std::filesystem::remove(probe, removeError);
    return written;
}

PortableEnvironment inspectPortableEnvironment(
    const std::string& executablePath,
    const std::string& userSettingsDirectory)
{
    return inspectPortableEnvironment(
        executablePath,
        userSettingsDirectory,
        WritabilityProbe(directoryIsWritable));
}

PortableEnvironment inspectPortableEnvironment(
    const std::string& executablePath,
    const std::string& userSettingsDirectory,
    const WritabilityProbe& probe)
{
    PortableEnvironment environment;
    std::filesystem::path executable(executablePath);
    std::string directory = executable.parent_path().string();
    if (directory.empty()) {
        directory = ".";
    }
    environment.executableDirectory = directory;
    environment.portableFlagPresent = hasPortableFlag(directory);
    environment.applicationDirectoryWritable = probe ? probe(directory) : true;
    environment.userSettingsDirectory = userSettingsDirectory;
    return environment;
}

core::Result<SettingsLocationDecision> resolveSettingsLocation(
    const PortableEnvironment& environment,
    std::optional<SettingsDecisionChoice> choice)
{
    if (!environment.portableFlagPresent) {
        if (environment.userSettingsDirectory.empty()) {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                "no conventional user settings directory is configured");
        }
        SettingsLocationDecision decision;
        decision.kind = SettingsLocationKind::ConventionalUser;
        decision.choice = SettingsDecisionChoice::UseWritableSettingsDirectory;
        decision.settingsDirectory = environment.userSettingsDirectory;
        decision.reason =
            "not portable: portable.flag was not found next to the executable; "
            "using the conventional user settings directory";
        decision.persistent = true;
        return decision;
    }

    auto portableSettings = joinPath(environment.executableDirectory, "settings");
    if (!portableSettings) {
        return portableSettings.error();
    }

    if (environment.applicationDirectoryWritable) {
        SettingsLocationDecision decision;
        decision.kind = SettingsLocationKind::PortableWritable;
        decision.choice = SettingsDecisionChoice::UseWritableSettingsDirectory;
        decision.settingsDirectory = portableSettings.value();
        decision.reason =
            "portable mode: portable.flag was found and the application directory is writable";
        decision.persistent = true;
        return decision;
    }

    if (!choice.has_value()) {
        return core::makeError(
            core::ErrorCode::Validation,
            "the portable application directory is read-only; an explicit choice is required: "
            "writable settings directory, limited persistence, or read-only database access");
    }

    SettingsLocationDecision decision;
    decision.kind = SettingsLocationKind::PortableReadOnlyFallback;
    decision.choice = *choice;

    switch (*choice) {
    case SettingsDecisionChoice::UseWritableSettingsDirectory:
        if (environment.userSettingsDirectory.empty()) {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                "no writable settings directory was provided for the fallback");
        }
        decision.settingsDirectory = environment.userSettingsDirectory;
        decision.reason =
            "portable application directory is read-only; "
            "using the explicitly chosen writable settings directory";
        decision.persistent = true;
        break;
    case SettingsDecisionChoice::LimitedPersistence:
        decision.settingsDirectory.clear();
        decision.reason =
            "portable application directory is read-only; operating with limited persistence: "
            "changes last for this session only";
        decision.persistent = false;
        break;
    case SettingsDecisionChoice::OpenDatabaseReadOnly:
        decision.settingsDirectory = portableSettings.value();
        decision.reason =
            "portable application directory is read-only; "
            "the database will be opened read-only and settings will not be persisted";
        decision.persistent = false;
        break;
    }
    return decision;
}

} // namespace equilorien::platform
