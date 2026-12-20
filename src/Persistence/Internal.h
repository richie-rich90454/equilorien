#pragma once

// Shared helpers for the Persistence implementation files.

#include "Core/Result.h"
#include "Core/Time.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

struct sqlite3;

namespace equilorien::persistence::detail {

// Maps a SQLite result code to the application's error model.
core::Error sqliteError(int code, sqlite3* db, std::string context);

[[nodiscard]] std::int64_t toEpochSeconds(core::Instant instant);
[[nodiscard]] core::Instant fromEpochSeconds(std::int64_t seconds);
[[nodiscard]] core::Instant now();

// Equilorien stores and exchanges paths as UTF-8. On Windows, constructing a
// std::filesystem::path from a narrow string uses the ANSI code page, which
// breaks non-ASCII paths. These conversions keep the encoding explicit.
[[nodiscard]] std::filesystem::path pathFromUtf8(const std::string& utf8);
[[nodiscard]] std::string pathToUtf8(const std::filesystem::path& path);

} // namespace equilorien::persistence::detail
