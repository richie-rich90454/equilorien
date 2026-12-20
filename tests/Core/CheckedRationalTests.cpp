#include "TestHarness.h"

#include "Core/Checked.h"
#include "Core/Rational.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

using namespace equilorien::core;

namespace {

constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

// Deterministic LCG: the property tests must be reproducible and seedable.
class Lcg {
public:
    explicit Lcg(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_;
    }

    std::int64_t nextInt64() { return static_cast<std::int64_t>(next()); }

    // Small non-zero magnitudes keep most generated rationals representable.
    std::int64_t nextSmall()
    {
        const std::int64_t value = static_cast<std::int64_t>(next() % 2001) - 1000;
        return value == 0 ? 1 : value;
    }

private:
    std::uint64_t state_;
};

} // namespace

TEST(checked_addition_rejects_overflow_and_underflow)
{
    EXPECT_EQ(checkedAdd<std::int64_t>(1, 2), std::optional<std::int64_t>{3});
    EXPECT_EQ(checkedAdd<std::int64_t>(kMax, 0), std::optional<std::int64_t>{kMax});
    EXPECT_EQ(checkedAdd<std::int64_t>(kMin, 0), std::optional<std::int64_t>{kMin});
    EXPECT_EQ(checkedAdd<std::int64_t>(kMax - 1, 1), std::optional<std::int64_t>{kMax});
    EXPECT_EQ(checkedAdd<std::int64_t>(kMin + 1, -1), std::optional<std::int64_t>{kMin});
    EXPECT_FALSE(checkedAdd<std::int64_t>(kMax, 1).has_value());
    EXPECT_FALSE(checkedAdd<std::int64_t>(kMin, -1).has_value());
    EXPECT_FALSE(checkedAdd<std::int64_t>(kMax, kMax).has_value());
    EXPECT_FALSE(checkedAdd<std::int64_t>(kMin, kMin).has_value());
}

TEST(checked_subtraction_rejects_overflow_and_underflow)
{
    EXPECT_EQ(checkedSub<std::int64_t>(5, 3), std::optional<std::int64_t>{2});
    EXPECT_EQ(checkedSub<std::int64_t>(kMin, 0), std::optional<std::int64_t>{kMin});
    EXPECT_EQ(checkedSub<std::int64_t>(kMax, 0), std::optional<std::int64_t>{kMax});
    EXPECT_EQ(checkedSub<std::int64_t>(kMin + 1, 1), std::optional<std::int64_t>{kMin});
    EXPECT_FALSE(checkedSub<std::int64_t>(kMin, 1).has_value());
    EXPECT_FALSE(checkedSub<std::int64_t>(kMax, -1).has_value());
    EXPECT_FALSE(checkedSub<std::int64_t>(0, kMin).has_value());
}

TEST(checked_multiplication_rejects_overflow)
{
    EXPECT_EQ(checkedMul<std::int64_t>(6, 7), std::optional<std::int64_t>{42});
    EXPECT_EQ(checkedMul<std::int64_t>(0, kMax), std::optional<std::int64_t>{0});
    EXPECT_EQ(checkedMul<std::int64_t>(kMax, 0), std::optional<std::int64_t>{0});
    EXPECT_EQ(checkedMul<std::int64_t>(kMin, 1), std::optional<std::int64_t>{kMin});
    EXPECT_EQ(checkedMul<std::int64_t>(-1, -1), std::optional<std::int64_t>{1});
    EXPECT_FALSE(checkedMul<std::int64_t>(kMax, 2).has_value());
    EXPECT_FALSE(checkedMul<std::int64_t>(kMin, 2).has_value());
    EXPECT_FALSE(checkedMul<std::int64_t>(kMin, -1).has_value());
    EXPECT_FALSE(checkedMul<std::int64_t>(kMax, kMax).has_value());
    EXPECT_FALSE(checkedMul<std::int64_t>(kMin, kMin).has_value());
    EXPECT_EQ(checkedMul<std::int64_t>(kMin, 1), std::optional<std::int64_t>{kMin});
    EXPECT_EQ(checkedMul<std::int64_t>(-3037000499LL, -3037000499LL),
              std::optional<std::int64_t>{9223372030926249001LL});
}

TEST(checked_division_rejects_zero_and_the_min_trap)
{
    EXPECT_EQ(checkedDiv<std::int64_t>(9, 3), std::optional<std::int64_t>{3});
    EXPECT_EQ(checkedDiv<std::int64_t>(-9, 3), std::optional<std::int64_t>{-3});
    EXPECT_FALSE(checkedDiv<std::int64_t>(1, 0).has_value());
    EXPECT_FALSE(checkedDiv<std::int64_t>(kMin, -1).has_value());
    EXPECT_EQ(checkedDiv<std::int64_t>(kMin, 1), std::optional<std::int64_t>{kMin});
}

TEST(checked_negation_and_double_conversion)
{
    EXPECT_EQ(checkedNeg<std::int64_t>(5), std::optional<std::int64_t>{-5});
    EXPECT_FALSE(checkedNeg<std::int64_t>(kMin).has_value());

    EXPECT_EQ(checkedToInt64(1.9), std::optional<std::int64_t>{1});
    EXPECT_EQ(checkedToInt64(-1.9), std::optional<std::int64_t>{-1});
    EXPECT_EQ(checkedToInt64(-9223372036854775808.0), std::optional<std::int64_t>{kMin});
    EXPECT_FALSE(checkedToInt64(9223372036854775808.0).has_value());
    EXPECT_FALSE(checkedToInt64(std::nan("")).has_value());
    EXPECT_FALSE(checkedToInt64(std::numeric_limits<double>::infinity()).has_value());
    EXPECT_FALSE(checkedToInt64(-std::numeric_limits<double>::infinity()).has_value());

    EXPECT_EQ(checkedRoundToInt64(2.5), std::optional<std::int64_t>{3});
    EXPECT_EQ(checkedRoundToInt64(-2.5), std::optional<std::int64_t>{-3});
    EXPECT_EQ(checkedRoundToInt64(2.4), std::optional<std::int64_t>{2});
    EXPECT_FALSE(checkedRoundToInt64(std::nan("")).has_value());
}

TEST(rational_normalises_sign_and_terms)
{
    const auto value = Rational::make(6, -4);
    EXPECT_TRUE(value.has_value());
    EXPECT_EQ(value->numerator(), std::int64_t{-3});
    EXPECT_EQ(value->denominator(), std::int64_t{2});
    EXPECT_EQ(value->toString(), std::string("-3/2"));

    const auto zero = Rational::make(0, -7);
    EXPECT_TRUE(zero.has_value());
    EXPECT_TRUE(zero->isZero());
    EXPECT_EQ(zero->denominator(), std::int64_t{1});

    EXPECT_FALSE(Rational::make(1, 0).has_value());
    EXPECT_FALSE(Rational::make(kMin, -1).has_value());

    const auto mostNegative = Rational::make(kMin, 1);
    EXPECT_TRUE(mostNegative.has_value());
    EXPECT_EQ(mostNegative->numerator(), kMin);
}

TEST(rational_from_double_is_exact_for_dyadic_values)
{
    const auto half = Rational::fromDouble(0.5);
    EXPECT_TRUE(half.has_value());
    EXPECT_TRUE(half->isInteger() == false);
    EXPECT_EQ(half->numerator(), std::int64_t{1});
    EXPECT_EQ(half->denominator(), std::int64_t{2});

    const auto quarter = Rational::fromDouble(-0.25);
    EXPECT_TRUE(quarter.has_value());
    EXPECT_EQ(quarter->toString(), std::string("-1/4"));

    // 0.1 is not 1/10 in binary: the exact value is kept, not a rounded one.
    const auto tenth = Rational::fromDouble(0.1);
    EXPECT_TRUE(tenth.has_value());
    EXPECT_TRUE(Rational::compare(*tenth, *Rational::make(1, 10)) != std::strong_ordering::equal);
    EXPECT_EQ(tenth->toDouble(), 0.1);

    EXPECT_FALSE(Rational::fromDouble(std::nan("")).has_value());
    EXPECT_FALSE(Rational::fromDouble(std::numeric_limits<double>::infinity()).has_value());
    EXPECT_FALSE(Rational::fromDouble(1e300).has_value());
}

TEST(rational_from_decimal_recovers_decimal_input)
{
    const auto rounded = Rational::fromDecimal(89.995);
    EXPECT_TRUE(rounded.has_value());
    EXPECT_TRUE(Rational::compare(*rounded, *Rational::make(89995, 1000)) == std::strong_ordering::equal);

    const auto tenth = Rational::fromDecimal(0.1);
    EXPECT_TRUE(tenth.has_value());
    EXPECT_TRUE(Rational::compare(*tenth, *Rational::make(1, 10)) == std::strong_ordering::equal);

    EXPECT_FALSE(Rational::fromDecimal(std::nan("")).has_value());
    EXPECT_FALSE(Rational::fromDecimal(1.0, -1).has_value());
    EXPECT_FALSE(Rational::fromDecimal(1.0, 10).has_value());
}

TEST(rational_arithmetic_is_exact)
{
    const Rational third = *Rational::make(1, 3);
    const Rational sixth = *Rational::make(1, 6);

    const auto sum = Rational::add(third, sixth);
    EXPECT_TRUE(sum.has_value());
    EXPECT_TRUE(Rational::compare(*sum, *Rational::make(1, 2)) == std::strong_ordering::equal);

    const auto difference = Rational::subtract(third, sixth);
    EXPECT_TRUE(difference.has_value());
    EXPECT_TRUE(Rational::compare(*difference, *Rational::make(1, 6)) == std::strong_ordering::equal);

    const auto product = Rational::multiply(*Rational::make(2, 3), *Rational::make(9, 4));
    EXPECT_TRUE(product.has_value());
    EXPECT_TRUE(Rational::compare(*product, *Rational::make(3, 2)) == std::strong_ordering::equal);

    const auto quotient = Rational::divide(*Rational::make(1, 2), *Rational::make(-3, 4));
    EXPECT_TRUE(quotient.has_value());
    EXPECT_TRUE(Rational::compare(*quotient, *Rational::make(-2, 3)) == std::strong_ordering::equal);

    EXPECT_FALSE(Rational::divide(third, Rational{}).has_value());
}

TEST(rational_arithmetic_reports_overflow)
{
    const Rational largest = *Rational::make(kMax, 1);
    EXPECT_FALSE(Rational::add(largest, *Rational::make(1, 2)).has_value());
    EXPECT_FALSE(Rational::multiply(largest, *Rational::make(2, 1)).has_value());
    EXPECT_FALSE(Rational::subtract(*Rational::make(kMin, 1), *Rational::make(1, 2)).has_value());
}

TEST(rational_comparison_is_exact_beyond_int64_products)
{
    // Cross products of these fractions exceed int64; the comparison must
    // still be exact. M/(M-1) < (M-1)/(M-2) since M(M-2) < (M-1)^2.
    const std::int64_t m = kMax;
    const Rational left = *Rational::make(m, m - 1);
    const Rational right = *Rational::make(m - 1, m - 2);
    EXPECT_TRUE(Rational::compare(left, right) == std::strong_ordering::less);
    EXPECT_TRUE(Rational::compare(right, left) == std::strong_ordering::greater);

    EXPECT_TRUE(Rational::compare(*Rational::make(1, 3), *Rational::make(2, 6)) == std::strong_ordering::equal);
    EXPECT_TRUE(Rational::compare(*Rational::make(-1, 3), *Rational::make(-1, 2)) == std::strong_ordering::greater);
    EXPECT_TRUE(Rational::compare(*Rational::make(kMin, 1), *Rational::make(kMin + 1, 1)) ==
                std::strong_ordering::less);
}

TEST(rational_integer_part_and_rounding)
{
    const Rational positive = *Rational::make(7, 3);
    EXPECT_EQ(positive.truncate(), std::int64_t{2});
    EXPECT_EQ(positive.floor(), std::int64_t{2});
    EXPECT_EQ(positive.ceil(), std::int64_t{3});

    const Rational negative = *Rational::make(-7, 3);
    EXPECT_EQ(negative.truncate(), std::int64_t{-2});
    EXPECT_EQ(negative.floor(), std::int64_t{-3});
    EXPECT_EQ(negative.ceil(), std::int64_t{-2});

    EXPECT_EQ((*Rational::make(5, 2)).round(Rational::HalfRounding::ToEven), std::int64_t{2});
    EXPECT_EQ((*Rational::make(7, 2)).round(Rational::HalfRounding::ToEven), std::int64_t{4});
    EXPECT_EQ((*Rational::make(-5, 2)).round(Rational::HalfRounding::ToEven), std::int64_t{-2});
    EXPECT_EQ((*Rational::make(-7, 2)).round(Rational::HalfRounding::ToEven), std::int64_t{-4});

    EXPECT_EQ((*Rational::make(5, 2)).round(Rational::HalfRounding::AwayFromZero), std::int64_t{3});
    EXPECT_EQ((*Rational::make(-5, 2)).round(Rational::HalfRounding::AwayFromZero), std::int64_t{-3});
    EXPECT_EQ((*Rational::make(5, 2)).round(Rational::HalfRounding::TowardZero), std::int64_t{2});
    EXPECT_EQ((*Rational::make(-5, 2)).round(Rational::HalfRounding::TowardZero), std::int64_t{-2});
}

TEST(rational_properties_hold_over_pseudorandom_inputs)
{
    Lcg random(0x5eed);
    int representable = 0;
    for (int i = 0; i < 5000; ++i) {
        const std::int64_t a = random.nextSmall();
        const std::int64_t b = random.nextSmall();
        const std::int64_t c = random.nextSmall();
        const std::int64_t d = random.nextSmall();

        const auto x = Rational::make(a, b);
        const auto y = Rational::make(c, d);
        if (!x || !y) {
            continue;
        }
        ++representable;

        // Comparison is a total order and agrees with the sign of the difference.
        const std::strong_ordering order = Rational::compare(*x, *y);
        const std::strong_ordering reverse = Rational::compare(*y, *x);
        EXPECT_TRUE((order == std::strong_ordering::less && reverse == std::strong_ordering::greater) ||
                    (order == std::strong_ordering::greater && reverse == std::strong_ordering::less) ||
                    (order == std::strong_ordering::equal && reverse == std::strong_ordering::equal));

        // x + y == y + x, and (x + y) - y == x whenever the intermediates fit.
        const auto sum = Rational::add(*x, *y);
        const auto sumReversed = Rational::add(*y, *x);
        if (sum && sumReversed) {
            EXPECT_TRUE(Rational::compare(*sum, *sumReversed) == std::strong_ordering::equal);
            const auto back = Rational::subtract(*sum, *y);
            if (back) {
                EXPECT_TRUE(Rational::compare(*back, *x) == std::strong_ordering::equal);
            }
        }

        // x * y == y * x.
        const auto product = Rational::multiply(*x, *y);
        const auto productReversed = Rational::multiply(*y, *x);
        if (product && productReversed) {
            EXPECT_TRUE(Rational::compare(*product, *productReversed) == std::strong_ordering::equal);
        }

        // Division undoes multiplication for non-zero divisors.
        if (product && !y->isZero()) {
            const auto restored = Rational::divide(*product, *y);
            if (restored) {
                EXPECT_TRUE(Rational::compare(*restored, *x) == std::strong_ordering::equal);
            }
        }

        // The double projection agrees with ordinary division for small values.
        EXPECT_NEAR(x->toDouble(), static_cast<double>(a) / static_cast<double>(b), 1e-12);
    }
    EXPECT_TRUE(representable > 4000);
}
