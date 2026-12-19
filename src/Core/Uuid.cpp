#include "Core/Uuid.h"

#include <array>
#include <cstdint>
#include <random>

namespace equilorien::core {

namespace {

std::uint64_t randomU64()
{
    static thread_local std::mt19937_64 engine{std::random_device{}()};
    return engine();
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

} // namespace

std::string generateUuidV4()
{
    std::array<std::uint8_t, 16> bytes{};
    const std::uint64_t a = randomU64();
    const std::uint64_t b = randomU64();
    for (int i = 0; i < 8; ++i) {
        bytes[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((a >> (8 * i)) & 0xFF);
        bytes[static_cast<std::size_t>(i + 8)] = static_cast<std::uint8_t>((b >> (8 * i)) & 0xFF);
    }
    bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0F) | 0x40); // version 4
    bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3F) | 0x80); // RFC 4122 variant

    static constexpr char kHex[] = "0123456789abcdef";
    std::string result;
    result.reserve(36);
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) {
            result.push_back('-');
        }
        result.push_back(kHex[bytes[static_cast<std::size_t>(i)] >> 4]);
        result.push_back(kHex[bytes[static_cast<std::size_t>(i)] & 0x0F]);
    }
    return result;
}

bool isUuid(const std::string& value)
{
    if (value.size() != 36) {
        return false;
    }
    for (std::size_t i = 0; i < value.size(); ++i) {
        const bool dash = (i == 8 || i == 13 || i == 18 || i == 23);
        if (dash) {
            if (value[i] != '-') {
                return false;
            }
        } else if (hexValue(value[i]) < 0) {
            return false;
        }
    }
    return true;
}

} // namespace equilorien::core
