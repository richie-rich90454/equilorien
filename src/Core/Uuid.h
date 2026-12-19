#pragma once

#include <string>

namespace equilorien::core {

// RFC 4122 version 4 UUID. Entity identity is never a filesystem path or a
// database row number.
[[nodiscard]] std::string generateUuidV4();

// Validates the canonical 8-4-4-4-12 hexadecimal form.
[[nodiscard]] bool isUuid(const std::string& value);

} // namespace equilorien::core
