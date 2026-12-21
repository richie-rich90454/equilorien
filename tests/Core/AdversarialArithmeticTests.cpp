// Adversarial and property-based checks for the arithmetic core.
//
// Checked integer operations are compared against a 128-bit reference, rational
// operations against exact cross-multiplication, and Duration/LocalDate against
// their documented saturation and epoch-day semantics. A fixed seed keeps every
// failure reproducible.

#include "TestHarness.h"

#include "Core/Checked.h"
#include "Core/Rational.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <optional>

using namespace equilorien::core;

namespace {

constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_;
    }

    std::int64_t int64() { return static_cast<std::int64_t>(next()); }

    // Mixes full-range values with the interesting boundaries.
    std::int64_t boundary()
    {
        switch (next() % 8) {
        case 0: return kMax;
        case 1: return kMin;
        case 2: return kMax - 1;
        case 3: return kMin + 1;
        case 4: return 0;
        case 5: return 1;
        case 6: return -1;
        default: return int64();
        }
    }

    std::int64_t small() { return static_cast<std::int64_t>(next() % 2001) - 1000; }

private:
    std::uint64_t state_;
};

// Independent references computed portably: overflow predicates for addition
// and subtraction, unsigned-magnitude arithmetic for multiplication. No
// compiler-specific wide integer is required, so every platform runs the same
// differential test.
std::optional<std::int64_t> referenceAdd(std::int64_t a, std::int64_t b)
{
    if ((b > 0 && a > kMax - b) || (b < 0 && a < kMin - b)) {
        return std::nullopt;
    }
    return a + b;
}

std::optional<std::int64_t> referenceSub(std::int64_t a, std::int64_t b)
{
    if ((b < 0 && a > kMax + b) || (b > 0 && a < kMin + b)) {
        return std::nullopt;
    }
    return a - b;
}

std::optional<std::int64_t> referenceMul(std::int64_t a, std::int64_t b)
{
    const auto magnitude = [](std::int64_t value) {
        return value < 0 ? std::uint64_t{0} - static_cast<std::uint64_t>(value)
                         : static_cast<std::uint64_t>(value);
    };
    const std::uint64_t ua = magnitude(a);
    const std::uint64_t ub = magnitude(b);
    if (ua != 0 && ub > std::numeric_limits<std::uint64_t>::max() / ua) {
        return std::nullopt;
    }
    const std::uint64_t product = ua * ub;
    if ((a < 0) != (b < 0)) {
        if (product > (std::uint64_t{1} << 63)) {
            return std::nullopt;
        }
        if (product == (std::uint64_t{1} << 63)) {
            return kMin;
        }
        return -static_cast<std::int64_t>(product);
    }
    if (product > static_cast<std::uint64_t>(kMax)) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(product);
}

template <typename Operation, typename Reference>
void checkAgainstReference(Operation operation, Reference reference)
{
    Rng rng{0xC0FFEEULL};
    for (int i = 0; i < 5000; ++i) {
        const std::int64_t a = rng.boundary();
        const std::int64_t b = rng.boundary();
        const std::optional<std::int64_t> actual = operation(a, b);
        const std::optional<std::int64_t> expected = reference(a, b);
        EXPECT_EQ(actual.has_value(), expected.has_value());
        if (actual.has_value() && expected.has_value()) {
            EXPECT_EQ(*actual, *expected);
        }
    }
}

} // namespace

TEST(checked_add_matches_reference)
{
    checkAgainstReference([](std::int64_t a, std::int64_t b) { return checkedAdd<std::int64_t>(a, b); },
                          [](std::int64_t a, std::int64_t b) { return referenceAdd(a, b); });
}

TEST(checked_sub_matches_reference)
{
    checkAgainstReference([](std::int64_t a, std::int64_t b) { return checkedSub<std::int64_t>(a, b); },
                          [](std::int64_t a, std::int64_t b) { return referenceSub(a, b); });
}

TEST(checked_mul_matches_reference)
{
    checkAgainstReference([](std::int64_t a, std::int64_t b) { return checkedMul<std::int64_t>(a, b); },
                          [](std::int64_t a, std::int64_t b) { return referenceMul(a, b); });
}

TEST(checked_div_rejects_zero_and_min_negated)
{
    Rng rng{0xD1DDE};
    for (int i = 0; i < 3000; ++i) {
        const std::int64_t a = rng.boundary();
        const std::int64_t b = rng.boundary();
        const std::optional<std::int64_t> actual = checkedDiv<std::int64_t>(a, b);
        if (b == 0) {
            EXPECT_FALSE(actual.has_value());
            continue;
        }
        if (a == kMin && b == -1) {
            EXPECT_FALSE(actual.has_value());
            continue;
        }
        EXPECT_TRUE(actual.has_value());
        if (actual.has_value()) {
            EXPECT_EQ(*actual, a / b);
        }
    }
}

TEST(rational_normalisation_invariants_hold)
{
    Rng rng{0x5EED};
    for (int i = 0; i < 5000; ++i) {
        const std::int64_t numerator = rng.small();
        std::int64_t denominator = rng.small();
        if (denominator == 0) {
            denominator = 1;
        }
        const std::optional<Rational> value = Rational::make(numerator, denominator);
        if (!value.has_value()) {
            continue;
        }
        EXPECT_TRUE(value->denominator() > 0);
        if (value->isZero()) {
            EXPECT_EQ(value->denominator(), std::int64_t{1});
            EXPECT_EQ(value->numerator(), std::int64_t{0});
        } else {
            const std::uint64_t magnitude =
                value->numerator() < 0 ? std::uint64_t{0} - static_cast<std::uint64_t>(value->numerator())
                                      : static_cast<std::uint64_t>(value->numerator());
            EXPECT_EQ(std::gcd(magnitude, static_cast<std::uint64_t>(value->denominator())), std::uint64_t{1});
        }
        // Same value built from a non-reduced representation is identical.
        if (numerator != kMax && denominator != kMax) {
            const std::optional<Rational> scaled = Rational::make(numerator * 2, denominator * 2);
            if (scaled.has_value()) {
                EXPECT_TRUE(*scaled == *value);
            }
        }
    }
}

// The cross-product references need a 128-bit integer. MSVC has no such type,
// so these two tests run on compilers that provide one; the checked-arithmetic
// references above are portable and run everywhere.
#if defined(__SIZEOF_INT128__)
__extension__ typedef __int128 Wide;

Wide wide(std::int64_t value) { return static_cast<Wide>(value); }

TEST(rational_comparison_matches_exact_cross_product)
{
    Rng rng{0xC0A5};
    for (int i = 0; i < 5000; ++i) {
        const std::optional<Rational> a = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 97));
        const std::optional<Rational> b = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 97));
        if (!a || !b) {
            continue;
        }
        const Wide left = wide(a->numerator()) * wide(b->denominator());
        const Wide right = wide(b->numerator()) * wide(a->denominator());
        const auto order = Rational::compare(*a, *b);
        const bool equal = left == right;
        const bool less = left < right;
        EXPECT_EQ(equal, order == std::strong_ordering::equal);
        EXPECT_EQ(less, order == std::strong_ordering::less);
        // Equality and ordering agree with each other.
        EXPECT_EQ(*a == *b, equal);
    }
}

TEST(rational_arithmetic_matches_exact_reference)
{
    Rng rng{0xBEEF};
    for (int i = 0; i < 5000; ++i) {
        const std::optional<Rational> a = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 31));
        const std::optional<Rational> b = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 31));
        if (!a || !b) {
            continue;
        }

        const Wide sumNumerator = wide(a->numerator()) * wide(b->denominator()) + wide(b->numerator()) * wide(a->denominator());
        const Wide sumDenominator = wide(a->denominator()) * wide(b->denominator());
        if (const std::optional<Rational> sum = Rational::add(*a, *b)) {
            EXPECT_TRUE(wide(sum->numerator()) * sumDenominator == sumNumerator * wide(sum->denominator()));
        }

        const Wide productNumerator = wide(a->numerator()) * wide(b->numerator());
        const Wide productDenominator = wide(a->denominator()) * wide(b->denominator());
        if (const std::optional<Rational> product = Rational::multiply(*a, *b)) {
            EXPECT_TRUE(wide(product->numerator()) * productDenominator == productNumerator * wide(product->denominator()));
        }

        if (const std::optional<Rational> difference = Rational::subtract(*a, *b)) {
            const Wide differenceNumerator = sumNumerator - wide(2) * wide(b->numerator()) * wide(a->denominator());
            EXPECT_TRUE(wide(difference->numerator()) * sumDenominator == differenceNumerator * wide(difference->denominator()));
        }

        // Division by a non-zero value inverts multiplication.
        if (!b->isZero()) {
            if (const std::optional<Rational> quotient = Rational::divide(*a, *b)) {
                const std::optional<Rational> back = Rational::multiply(*quotient, *b);
                EXPECT_TRUE(back.has_value());
                if (back.has_value()) {
                    EXPECT_TRUE(*back == *a);
                }
            }
        } else {
            EXPECT_FALSE(Rational::divide(*a, *b).has_value());
        }
    }
}
#endif

TEST(rational_associativity_where_defined)
{
    Rng rng{0xA550C};
    for (int i = 0; i < 3000; ++i) {
        const std::optional<Rational> a = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 13));
        const std::optional<Rational> b = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 13));
        const std::optional<Rational> c = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 13));
        if (!a || !b || !c) {
            continue;
        }
        const auto leftSum = Rational::add(*a, *b);
        const auto rightSum = Rational::add(*b, *c);
        if (!leftSum || !rightSum) {
            continue;
        }
        const auto left = Rational::add(*leftSum, *c);
        const auto right = Rational::add(*a, *rightSum);
        if (left && right) {
            EXPECT_TRUE(*left == *right);
        }
    }
}

TEST(rational_double_conversion_is_within_rounding_tolerance)
{
    Rng rng{0xD0B1E};
    for (int i = 0; i < 3000; ++i) {
        const std::optional<Rational> value = Rational::make(rng.small(), std::max<std::int64_t>(1, std::llabs(rng.small()) % 1000));
        if (!value) {
            continue;
        }
        const double converted = value->toDouble();
        const long double exact = static_cast<long double>(value->numerator()) / static_cast<long double>(value->denominator());
        const long double error = std::fabs(static_cast<long double>(converted) - exact);
        const long double scale = std::fabs(exact) > 1.0L ? std::fabs(exact) : 1.0L;
        EXPECT_TRUE(error <= scale * 1e-15L);
        // Recovering the double as an exact rational yields exactly the same
        // double, never a different one.
        if (const std::optional<Rational> recovered = Rational::fromDouble(converted)) {
            EXPECT_NEAR(recovered->toDouble(), converted, 0.0);
        }
    }
}

TEST(rational_rejects_division_by_zero_and_min_negation)
{
    const Rational zero = Rational{};
    EXPECT_FALSE(Rational::divide(Rational::integer(1), zero).has_value());
    EXPECT_FALSE(Rational::negate(Rational::integer(kMin)).has_value());
    EXPECT_FALSE(Rational::divide(Rational::integer(kMin), Rational::integer(-1)).has_value());
    EXPECT_FALSE(Rational::make(1, 0).has_value());
    // A denominator that cannot be represented after normalisation is rejected.
    EXPECT_FALSE(Rational::make(kMin, -1).has_value());
}

TEST(duration_saturation_is_order_preserving)
{
    const Duration largest = Duration::fromSeconds(kMax);
    const Duration smallest = Duration::fromSeconds(kMin);
    EXPECT_EQ((largest + Duration::fromSeconds(1)).seconds(), kMax);
    EXPECT_EQ((smallest - Duration::fromSeconds(1)).seconds(), kMin);
    EXPECT_EQ((smallest + Duration::fromSeconds(-1)).seconds(), kMin);
    EXPECT_EQ((largest - Duration::fromSeconds(-1)).seconds(), kMax);
    EXPECT_EQ((largest * 2.0).seconds(), kMax);
    EXPECT_EQ((smallest * 2.0).seconds(), kMin);

    Rng rng{0xD00D};
    for (int i = 0; i < 2000; ++i) {
        const std::int64_t a = rng.boundary();
        const std::int64_t b = rng.boundary();
        const Duration sum = Duration::fromSeconds(a) + Duration::fromSeconds(b);
        const std::optional<std::int64_t> exact = referenceAdd(a, b);
        const std::int64_t expected = exact ? *exact : (b > 0 ? kMax : kMin);
        EXPECT_EQ(sum.seconds(), expected);
    }
}

TEST(local_date_epoch_roundtrip_over_wide_range)
{
    Rng rng{0xDA7E};
    for (int i = 0; i < 20000; ++i) {
        const std::int64_t days = static_cast<std::int64_t>(rng.next() % 2'920'000) - 1'460'000;
        const LocalDate date = LocalDate::fromEpochDays(days);
        EXPECT_EQ(date.toEpochDays(), days);
        EXPECT_TRUE(date.isoWeekday() >= 1 && date.isoWeekday() <= 7);
        // The ISO text form is fixed-width (4-digit years); it round-trips for
        // the documented range, while epoch days cover the whole wide range.
        if (date.year >= 1 && date.year <= 9999) {
            const std::optional<LocalDate> parsed = LocalDate::parseIso(date.toIsoString());
            EXPECT_TRUE(parsed.has_value());
            if (parsed.has_value()) {
                EXPECT_TRUE(*parsed == date);
            }
        }
        // Adding and removing the same offset is the identity.
        const std::int64_t offset = static_cast<std::int64_t>(rng.next() % 1000) - 500;
        EXPECT_EQ(date.addDays(offset).addDays(-offset).toEpochDays(), days);
    }
    // Weekday arithmetic across a known boundary.
    EXPECT_EQ((LocalDate{2026, 12, 21}.isoWeekday()), 1);
    EXPECT_EQ((LocalDate{2026, 12, 20}.isoWeekday()), 7);
}
