#include "Scenarios/Value.h"
#include "TestHarness.h"

#include <cstdint>
#include <string>

namespace core = equilorien::core;
using namespace equilorien::scenarios;

TEST(value_kinds_are_distinct)
{
    EXPECT_EQ(Value{}.kind(), ValueKind::Absent);
    EXPECT_TRUE(Value{}.isAbsent());

    EXPECT_EQ(Value::boolean(true).kind(), ValueKind::Boolean);
    EXPECT_EQ(Value::integer(3).kind(), ValueKind::Integer);
    EXPECT_EQ(Value::decimal(3.5).kind(), ValueKind::Decimal);
    EXPECT_EQ(Value::text("three").kind(), ValueKind::String);
    EXPECT_EQ(
        Value::duration(core::Duration::fromMinutes(5)).kind(), ValueKind::Duration);
}

TEST(value_accessors_do_not_coerce_between_kinds)
{
    EXPECT_TRUE(Value::boolean(true).asBoolean().value_or(false));
    EXPECT_FALSE(Value::boolean(true).asNumber().has_value());
    EXPECT_FALSE(Value::text("3").asNumber().has_value());

    const auto integer = Value::integer(3).asNumber();
    EXPECT_TRUE(integer.has_value());
    EXPECT_NEAR(integer.value_or(0.0), 3.0, 1e-9);

    const auto decimal = Value::decimal(2.5).asNumber();
    EXPECT_TRUE(decimal.has_value());
    EXPECT_NEAR(decimal.value_or(0.0), 2.5, 1e-9);

    const auto duration = Value::duration(core::Duration::fromMinutes(5)).asDuration();
    EXPECT_TRUE(duration.has_value());
    EXPECT_EQ(duration.value_or(core::Duration{}).seconds(), std::int64_t{300});
}

TEST(value_equality_is_type_sensitive)
{
    EXPECT_TRUE(Value::integer(1) == Value::integer(1));
    EXPECT_FALSE(Value::integer(1) == Value::decimal(1.0));
    EXPECT_FALSE(Value{} == Value::integer(0));
    EXPECT_TRUE(Value::text("a") == Value::text("a"));
}

TEST(value_description_keeps_absence_visible)
{
    EXPECT_EQ(Value{}.describe(), std::string("absent"));
    EXPECT_EQ(Value::boolean(false).describe(), std::string("false"));
    EXPECT_EQ(Value::integer(7).describe(), std::string("7"));
    EXPECT_EQ(Value::text("hello").describe(), std::string("hello"));
}
