#pragma once

// Exact rational arithmetic over 64-bit integers. Every operation is
// overflow-checked and returns nullopt rather than a wrong value, the value is
// always kept in lowest terms with a positive denominator, and comparison is
// exact (it never falls back to floating point).
//
// Use this where a number is authoritative and small differences matter:
// grade aggregation, rounding to a grade increment, weight normalisation.
// Floating point remains appropriate for predictions, nonlinear model
// evaluation and anything whose inputs are themselves estimates.

#include "Core/Checked.h"

#include <cmath>
#include <compare>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

namespace equilorien::core {

namespace detail {

struct Wide {
    std::uint64_t high{0};
    std::uint64_t low{0};
};

// Portable 64x64 -> 128 bit unsigned product (no compiler-specific type).
constexpr Wide multiplyWide(std::uint64_t a, std::uint64_t b)
{
    const std::uint64_t aLow = a & 0xffffffffu;
    const std::uint64_t aHigh = a >> 32;
    const std::uint64_t bLow = b & 0xffffffffu;
    const std::uint64_t bHigh = b >> 32;
    const std::uint64_t lowLow = aLow * bLow;
    const std::uint64_t lowHigh = aLow * bHigh;
    const std::uint64_t highLow = aHigh * bLow;
    const std::uint64_t highHigh = aHigh * bHigh;
    const std::uint64_t middle = (lowLow >> 32) + (lowHigh & 0xffffffffu) + (highLow & 0xffffffffu);
    Wide result;
    result.low = (middle << 32) | (lowLow & 0xffffffffu);
    result.high = highHigh + (lowHigh >> 32) + (highLow >> 32) + (middle >> 32);
    return result;
}

constexpr int compareWide(const Wide& a, const Wide& b)
{
    if (a.high != b.high) {
        return a.high < b.high ? -1 : 1;
    }
    if (a.low != b.low) {
        return a.low < b.low ? -1 : 1;
    }
    return 0;
}

constexpr std::uint64_t magnitude(std::int64_t value)
{
    return value < 0 ? std::uint64_t{0} - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);
}

constexpr std::uint64_t gcdMagnitude(std::uint64_t a, std::uint64_t b)
{
    while (b != 0) {
        const std::uint64_t remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

// Exact comparison of a*b against c*d for signed 64-bit factors.
constexpr int compareSignedProducts(std::int64_t a, std::int64_t b, std::int64_t c, std::int64_t d)
{
    const bool negativeLeft = (a < 0) != (b < 0);
    const bool negativeRight = (c < 0) != (d < 0);
    if (negativeLeft != negativeRight) {
        return negativeLeft ? -1 : 1;
    }
    const int order = compareWide(multiplyWide(magnitude(a), magnitude(b)), multiplyWide(magnitude(c), magnitude(d)));
    return negativeLeft ? -order : order;
}

} // namespace detail

class Rational {
public:
    Rational() = default;

    [[nodiscard]] static Rational integer(std::int64_t value) { return Rational{value, 1}; }

    // Builds num/den in lowest terms. Fails on a zero denominator or when the
    // normalised result is not representable.
    [[nodiscard]] static std::optional<Rational> make(std::int64_t numerator, std::int64_t denominator)
    {
        if (denominator == 0) {
            return std::nullopt;
        }
        if (numerator == 0) {
            return Rational{};
        }
        const std::uint64_t divisor =
            detail::gcdMagnitude(detail::magnitude(numerator), detail::magnitude(denominator));
        const std::uint64_t reducedNumerator = detail::magnitude(numerator) / divisor;
        const std::uint64_t reducedDenominator = detail::magnitude(denominator) / divisor;
        const bool negative = (numerator < 0) != (denominator < 0);
        constexpr std::uint64_t largest = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        if (reducedDenominator > largest || (!negative && reducedNumerator > largest)) {
            return std::nullopt;
        }
        const std::int64_t signedNumerator =
            negative ? static_cast<std::int64_t>(0 - reducedNumerator) : static_cast<std::int64_t>(reducedNumerator);
        return Rational{signedNumerator, static_cast<std::int64_t>(reducedDenominator)};
    }

    // Exact: every finite double is a dyadic rational. Fails only when the
    // exact value does not fit in 64-bit numerator and denominator.
    [[nodiscard]] static std::optional<Rational> fromDouble(double value)
    {
        if (!std::isfinite(value)) {
            return std::nullopt;
        }
        if (value == 0.0) {
            return Rational{};
        }
        int exponent = 0;
        const double mantissa = std::frexp(value, &exponent);
        // A double has a 53-bit significand, so mantissa * 2^53 is an integer.
        const std::optional<std::int64_t> significand = checkedToInt64(std::ldexp(mantissa, 53));
        if (!significand) {
            return std::nullopt;
        }
        std::int64_t numerator = *significand;
        std::int64_t denominator = 1;
        const int shift = exponent - 53;
        for (int i = 0; i < shift; ++i) {
            const std::optional<std::int64_t> scaled = checkedMul<std::int64_t>(numerator, 2);
            if (!scaled) {
                return std::nullopt;
            }
            numerator = *scaled;
        }
        for (int i = 0; i < -shift; ++i) {
            const std::optional<std::int64_t> scaled = checkedMul<std::int64_t>(denominator, 2);
            if (!scaled) {
                return std::nullopt;
            }
            denominator = *scaled;
        }
        return make(numerator, denominator);
    }

    // Captures a value on a fixed decimal grid (default 9 places), rounding to
    // the nearest grid point. This is how decimal user input such as 89.995 is
    // recovered exactly from its binary double. decimals must be in 0..9.
    [[nodiscard]] static std::optional<Rational> fromDecimal(double value, int decimals = 9)
    {
        if (!std::isfinite(value) || decimals < 0 || decimals > 9) {
            return std::nullopt;
        }
        std::int64_t scale = 1;
        for (int i = 0; i < decimals; ++i) {
            scale *= 10;
        }
        const std::optional<std::int64_t> units = checkedRoundToInt64(value * static_cast<double>(scale));
        if (!units) {
            return std::nullopt;
        }
        return make(*units, scale);
    }

    [[nodiscard]] std::int64_t numerator() const noexcept { return numerator_; }
    [[nodiscard]] std::int64_t denominator() const noexcept { return denominator_; }
    [[nodiscard]] bool isZero() const noexcept { return numerator_ == 0; }
    [[nodiscard]] bool isInteger() const noexcept { return denominator_ == 1; }
    [[nodiscard]] int sign() const noexcept { return (numerator_ > 0) - (numerator_ < 0); }

    [[nodiscard]] double toDouble() const noexcept
    {
        return static_cast<double>(numerator_) / static_cast<double>(denominator_);
    }

    [[nodiscard]] std::string toString() const
    {
        if (denominator_ == 1) {
            return std::to_string(numerator_);
        }
        return std::to_string(numerator_) + "/" + std::to_string(denominator_);
    }

    // Exact ordering: compares the cross products with 128-bit arithmetic.
    [[nodiscard]] static std::strong_ordering compare(const Rational& left, const Rational& right)
    {
        const int order =
            detail::compareSignedProducts(left.numerator_, right.denominator_, right.numerator_, left.denominator_);
        return order < 0 ? std::strong_ordering::less
                         : (order > 0 ? std::strong_ordering::greater : std::strong_ordering::equal);
    }

    friend bool operator==(const Rational&, const Rational&) = default;

    [[nodiscard]] static std::optional<Rational> add(const Rational& left, const Rational& right)
    {
        const std::uint64_t shared = detail::gcdMagnitude(static_cast<std::uint64_t>(left.denominator_),
                                                          static_cast<std::uint64_t>(right.denominator_));
        const std::int64_t leftScale = right.denominator_ / static_cast<std::int64_t>(shared);
        const std::int64_t rightScale = left.denominator_ / static_cast<std::int64_t>(shared);
        const std::optional<std::int64_t> scaledLeft = checkedMul<std::int64_t>(left.numerator_, leftScale);
        const std::optional<std::int64_t> scaledRight = checkedMul<std::int64_t>(right.numerator_, rightScale);
        if (!scaledLeft || !scaledRight) {
            return std::nullopt;
        }
        const std::optional<std::int64_t> numerator = checkedAdd<std::int64_t>(*scaledLeft, *scaledRight);
        const std::optional<std::int64_t> denominator = checkedMul<std::int64_t>(rightScale, right.denominator_);
        if (!numerator || !denominator) {
            return std::nullopt;
        }
        return make(*numerator, *denominator);
    }

    [[nodiscard]] static std::optional<Rational> subtract(const Rational& left, const Rational& right)
    {
        const std::optional<Rational> negated = negate(right);
        if (!negated) {
            return std::nullopt;
        }
        return add(left, *negated);
    }

    [[nodiscard]] static std::optional<Rational> negate(const Rational& value)
    {
        const std::optional<std::int64_t> numerator = checkedNeg<std::int64_t>(value.numerator_);
        if (!numerator) {
            return std::nullopt;
        }
        return Rational{*numerator, value.denominator_};
    }

    [[nodiscard]] static std::optional<Rational> multiply(const Rational& left, const Rational& right)
    {
        const std::uint64_t first =
            detail::gcdMagnitude(detail::magnitude(left.numerator_), static_cast<std::uint64_t>(right.denominator_));
        const std::uint64_t second =
            detail::gcdMagnitude(detail::magnitude(right.numerator_), static_cast<std::uint64_t>(left.denominator_));
        const std::optional<std::int64_t> numerator = checkedMul<std::int64_t>(
            left.numerator_ / static_cast<std::int64_t>(first), right.numerator_ / static_cast<std::int64_t>(second));
        const std::optional<std::int64_t> denominator =
            checkedMul<std::int64_t>(left.denominator_ / static_cast<std::int64_t>(second),
                                     right.denominator_ / static_cast<std::int64_t>(first));
        if (!numerator || !denominator) {
            return std::nullopt;
        }
        return make(*numerator, *denominator);
    }

    // Division by zero is rejected, as is the INT64_MIN / -1 trap.
    [[nodiscard]] static std::optional<Rational> divide(const Rational& left, const Rational& right)
    {
        if (right.isZero()) {
            return std::nullopt;
        }
        const std::optional<Rational> reciprocal = make(right.denominator_, right.numerator_);
        if (!reciprocal) {
            return std::nullopt;
        }
        return multiply(left, *reciprocal);
    }

    // Integer parts. The denominator is always positive.
    [[nodiscard]] std::int64_t truncate() const noexcept { return numerator_ / denominator_; }

    [[nodiscard]] std::int64_t floor() const noexcept
    {
        const std::int64_t quotient = numerator_ / denominator_;
        const std::int64_t remainder = numerator_ % denominator_;
        return remainder < 0 ? quotient - 1 : quotient;
    }

    [[nodiscard]] std::int64_t ceil() const noexcept
    {
        const std::int64_t quotient = numerator_ / denominator_;
        const std::int64_t remainder = numerator_ % denominator_;
        return remainder > 0 ? quotient + 1 : quotient;
    }

    enum class HalfRounding {
        TowardZero,
        AwayFromZero,
        ToEven
    };

    // Rounds to the nearest integer; ties follow the requested rule.
    [[nodiscard]] std::int64_t round(HalfRounding rule) const noexcept
    {
        const std::int64_t quotient = numerator_ / denominator_;
        const std::uint64_t remainder = detail::magnitude(numerator_ % denominator_);
        if (remainder == 0) {
            return quotient;
        }
        const std::uint64_t complement = static_cast<std::uint64_t>(denominator_) - remainder;
        bool away = remainder > complement;
        if (remainder == complement) {
            switch (rule) {
            case HalfRounding::AwayFromZero: away = true; break;
            case HalfRounding::ToEven: away = (quotient % 2) != 0; break;
            case HalfRounding::TowardZero: away = false; break;
            }
        }
        if (!away) {
            return quotient;
        }
        return numerator_ > 0 ? quotient + 1 : quotient - 1;
    }

private:
    constexpr Rational(std::int64_t numerator, std::int64_t denominator)
        : numerator_(numerator), denominator_(denominator)
    {}

    // Invariant: denominator_ > 0 and gcd(|numerator_|, denominator_) == 1.
    std::int64_t numerator_{0};
    std::int64_t denominator_{1};
};

} // namespace equilorien::core
