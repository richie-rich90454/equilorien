#pragma once

#include "Core/Result.h"

#include <string>
#include <vector>

namespace equilorien::platform {

// A lexically normalized path. This type deliberately performs no filesystem
// access: symlinks, short names and case sensitivity are properties of the
// operating system, not of this parser.
struct NormalizedPath {
    std::string text;
    std::string root; // "", "/", "C:/", "//server/share/"
    std::vector<std::string> components;

    [[nodiscard]] bool isAbsolute() const noexcept { return !root.empty(); }
    [[nodiscard]] bool empty() const noexcept { return root.empty() && components.empty(); }
};

// Splits a path written with either '/' or '\\'. Rejects empty input, NUL
// bytes and every ".." component. "." components and repeated separators are
// collapsed. A drive prefix is normalized to an upper-case drive letter.
[[nodiscard]] core::Result<NormalizedPath> parsePath(const std::string& input);

// Convenience wrapper around parsePath that returns the canonical text form.
[[nodiscard]] core::Result<std::string> normalizePath(const std::string& input);

// True when child is parent itself or lies below it. Comparison is
// component-wise, so "C:/application" is not inside "C:/app". Windows-style
// roots compare case-insensitively; POSIX-style roots compare exactly.
[[nodiscard]] bool isWithin(const NormalizedPath& child, const NormalizedPath& parent);

// Joins a base path with a relative child. The child may not be absolute and
// may not contain traversal components.
[[nodiscard]] core::Result<std::string> joinPath(const std::string& base, const std::string& child);

enum class DatabaseAccessMode {
    ReadWrite,
    ReadOnly
};

struct DatabasePathDecision {
    std::string normalizedPath;
    DatabaseAccessMode accessMode{DatabaseAccessMode::ReadWrite};
    bool insideApplicationDirectory{false};
    bool readOnlyBecauseOfApplicationDirectory{false};
};

// Validates a user-selected database location against the application
// directory. A database inside a read-only application directory is rejected
// for read-write access; opening it read-only is allowed only when the caller
// explicitly asks for it. The function never redirects to another location.
[[nodiscard]] core::Result<DatabasePathDecision> validateDatabasePath(
    const std::string& databasePath,
    const std::string& applicationDirectory,
    bool applicationDirectoryWritable,
    DatabaseAccessMode requestedMode);

} // namespace equilorien::platform
