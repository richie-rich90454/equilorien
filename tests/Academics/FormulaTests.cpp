#include "Academics/Formula.h"

#include "TestHarness.h"

#include <map>
#include <string>

using namespace equilorien::academics;

TEST(formulaArithmeticAndReferences)
{
    const auto parsed = Formula::parse("2 + 3 * (E - 1) / 2");
    EXPECT_TRUE(parsed.hasValue());
    const std::map<std::string, double> variables{{"E", 5.0}};
    const auto value = parsed.value().evaluate(variables);
    EXPECT_TRUE(value.hasValue());
    EXPECT_NEAR(value.value(), 8.0, 1e-12);
}

TEST(formulaUnaryAndModulo)
{
    auto parsed = Formula::parse("-2 * -(3) + 7 % 4");
    EXPECT_TRUE(parsed.hasValue());
    const auto value = parsed.value().evaluate(std::map<std::string, double>{});
    EXPECT_TRUE(value.hasValue());
    EXPECT_NEAR(value.value(), 9.0, 1e-12);
}

TEST(formulaRejectsUnknownVariable)
{
    const auto parsed = Formula::parse("E + 1");
    EXPECT_TRUE(parsed.hasValue());
    const auto value = parsed.value().evaluate(std::map<std::string, double>{});
    EXPECT_FALSE(value.hasValue());
}

TEST(formulaRejectsDivisionByZero)
{
    const auto parsed = Formula::parse("10 / (3 - 3)");
    EXPECT_TRUE(parsed.hasValue());
    const auto value = parsed.value().evaluate(std::map<std::string, double>{});
    EXPECT_FALSE(value.hasValue());
}

TEST(formulaRejectsMalformedInput)
{
    EXPECT_FALSE(Formula::parse("2 $ 3").hasValue());
    EXPECT_FALSE(Formula::parse("2 * (3 + 4").hasValue());
    EXPECT_FALSE(Formula::parse("2 3").hasValue());
    EXPECT_FALSE(Formula::parse("").hasValue());
    EXPECT_FALSE(Formula::parse(")(").hasValue());
}

TEST(formulaBoundsLengthAndNesting)
{
    EXPECT_FALSE(Formula::parse(std::string(600, '1')).hasValue());

    std::string deep;
    for (int i = 0; i < 40; ++i) {
        deep += '(';
    }
    deep += '1';
    for (int i = 0; i < 40; ++i) {
        deep += ')';
    }
    EXPECT_FALSE(Formula::parse(deep).hasValue());

    const auto allowed = Formula::parse("((((1))))");
    EXPECT_TRUE(allowed.hasValue());
}
