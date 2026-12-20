#pragma once

// Checked integral arithmetic. Every operation reports failure (nullopt)
// instead of wrapping into a silently wrong value: overflow, underflow,
// division by zero and the INT64_MIN / -1 division trap are all rejected.

#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

namespace equilorien::core {

template <std::integral T>
[[nodiscard]] constexpr std::optional<T> checkedAdd(T a, T b)
{
    if (b > T{0} && a > std::numeric_limits<T>::max() - b) {
        return std::nullopt;
    }
    if (b < T{0} && a < std::numeric_limits<T>::min() - b) {
        return std::nullopt;
    }
    return static_cast<T>(a + b);
}

template <std::integral T>
[[nodiscard]] constexpr std::optional<T> checkedSub(T a, T b)
{
    if (b > T{0} && a < std::numeric_limits<T>::min() + b) {
        return std::nullopt;
    }
    if (b < T{0} && a > std::numeric_limits<T>::max() + b) {
        return std::nullopt;
    }
    return static_cast<T>(a - b);
}

template <std::integral T>
[[nodiscard]] constexpr std::optional<T> checkedMul(T a, T b)
{
    if (a == T{0} || b == T{0}) {
        return T{0};
    }
    constexpr T max = std::numeric_limits<T>::max();
    constexpr T min = std::numeric_limits<T>::min();
    if (a > T{0}) {
        if (b > T{0}) {
            if (a > max / b) {
                return std::nullopt;
            }
        } else if (b < min / a) {
            return std::nullopt;
        }
    } else if (b > T{0}) {
        if (a < min / b) {
            return std::nullopt;
        }
    } else if (a != T{0} && b < max / a) {
        return std::nullopt;
    }
    return static_cast<T>(a * b);
}

template <std::integral T>
[[nodiscard]] constexpr std::optional<T> checkedDiv(T a, T b)
{
    if (b == T{0}) {
        return std::nullopt;
    }
    if (a == std::numeric_limits<T>::min() && b == T{-1}) {
        return std::nullopt;
    }
    return static_cast<T>(a / b);
}

template <std::integral T>
[[nodiscard]] constexpr std::optional<T> checkedNeg(T a)
{
    if (a == std::numeric_limits<T>::min()) {
        return std::nullopt;
    }
    return static_cast<T>(-a);
}

// Converts a finite double to int64 by truncation, rejecting NaN, infinities
// and values outside the int64 range. The bounds are written as exact powers
// of two because double(INT64_MAX) rounds up to 2^63.
[[nodiscard]] inline std::optional<std::int64_t> checkedToInt64(double value)
{
    constexpr double upper = 9223372036854775808.0;  // 2^63
    constexpr double lower = -9223372036854775808.0; // -2^63
    if (!std::isfinite(value) || value < lower || value >= upper) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(value);
}

// Converts a finite double to int64 by rounding to the nearest integer
// (half away from zero), rejecting NaN, infinities and out-of-range values.
[[nodiscard]] inline std::optional<std::int64_t> checkedRoundToInt64(double value)
{
    if (!std::isfinite(value)) {
        return std::nullopt;
    }
    const double rounded = value >= 0.0 ? std::floor(value + 0.5) : std::ceil(value - 0.5);
    return checkedToInt64(rounded);
}

} // namespace equilorien::core
