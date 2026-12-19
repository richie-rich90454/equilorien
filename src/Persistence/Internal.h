#pragma once

// Shared helpers for the Persistence implementation files.

#include "Core/Result.h"
#include "Core/Time.h"

#include <chrono>
#include <cstdint>
#include <string>

struct sqlite3;

namespace equilorien::persistence::detail {

// Maps a SQLite result code to the application's error model.
core::Error sqliteError(int code, sqlite3* db, std::string context);

[[nodiscard]] std::int64_t toEpochSeconds(core::Instant instant);
[[nodiscard]] core::Instant fromEpochSeconds(std::int64_t seconds);
[[nodiscard]] core::Instant now();

} // namespace equilorien::persistence::detail
