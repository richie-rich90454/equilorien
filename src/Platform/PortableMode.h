#pragma once

#include "Core/Result.h"

#include <functional>
#include <optional>
#include <string>

namespace equilorien::platform {

inline constexpr const char* kPortableFlagName = "portable.flag";

// Data directories used in portable mode. The database directory is
// deliberately absent: the database location stays independently user-selected
// and is never forced next to the executable.
struct PortableLayout {
    std::string dataDirectory;
    std::string settingsDirectory;
    std::string logsDirectory;
    std::string cacheDirectory;
    std::string backupsDirectory;
};

[[nodiscard]] core::Result<PortableLayout> resolvePortableLayout(const std::string& dataDirectory);

// Injection point for tests and for platforms whose writability cannot be
// determined by creating a probe file.
using WritabilityProbe = std::function<bool(const std::string& directory)>;

// True when a portable.flag marker exists directly next to the executable.
[[nodiscard]] bool hasPortableFlag(const std::string& executableDirectory);

// Attempts to create and remove a probe file in the directory.
[[nodiscard]] bool directoryIsWritable(const std::string& directory);

struct PortableEnvironment {
    std::string executableDirectory;
    bool portableFlagPresent{false};
    bool applicationDirectoryWritable{true};
    std::string userSettingsDirectory;
};

// Inspects the executable location. The conventional settings directory is
// carried along but never selected implicitly.
[[nodiscard]] PortableEnvironment inspectPortableEnvironment(
    const std::string& executablePath,
    const std::string& userSettingsDirectory);

[[nodiscard]] PortableEnvironment inspectPortableEnvironment(
    const std::string& executablePath,
    const std::string& userSettingsDirectory,
    const WritabilityProbe& probe);

enum class SettingsLocationKind {
    PortableWritable,
    PortableReadOnlyFallback,
    ConventionalUser
};

enum class SettingsDecisionChoice {
    UseWritableSettingsDirectory,
    LimitedPersistence,
    OpenDatabaseReadOnly
};

struct SettingsLocationDecision {
    SettingsLocationKind kind{SettingsLocationKind::ConventionalUser};
    SettingsDecisionChoice choice{SettingsDecisionChoice::UseWritableSettingsDirectory};
    std::string settingsDirectory;
    std::string reason;
    bool persistent{true};
};

// Resolves where settings live and records why. When the portable directory is
// read-only, no choice is made on the user's behalf: the call fails until an
// explicit choice is supplied.
[[nodiscard]] core::Result<SettingsLocationDecision> resolveSettingsLocation(
    const PortableEnvironment& environment,
    std::optional<SettingsDecisionChoice> choice);

} // namespace equilorien::platform
