#include "TestHarness.h"

#include "Interoperability/Json.h"

#include <cstdint>
#include <string>

using namespace equilorien::interoperability;
namespace core = equilorien::core;

namespace {

JsonValue sampleDocument()
{
    JsonValue root = JsonValue::object();
    root.set("name", "Equilorien \"quoted\"");
    root.set("count", 42);
    root.set("ratio", 0.5);
    root.set("enabled", true);
    root.set("nothing", JsonValue());
    JsonValue list = JsonValue::array();
    list.push(1);
    list.push("two\nlines");
    list.push(JsonValue::object().set("nested", false));
    root.set("list", std::move(list));
    return root;
}

} // namespace

TEST(jsonRoundTrip)
{
    const JsonValue original = sampleDocument();
    const std::string text = serializeJson(original);
    const auto parsed = parseJson(text);
    EXPECT_TRUE(parsed.hasValue());
    if (!parsed.hasValue()) {
        return;
    }
    EXPECT_EQ(parsed.value(), original);

    const std::string pretty = serializeJson(parsed.value(), true);
    EXPECT_TRUE(pretty.find('\n') != std::string::npos);
    const auto reparsed = parseJson(pretty);
    EXPECT_TRUE(reparsed.hasValue());
    if (reparsed.hasValue()) {
        EXPECT_EQ(reparsed.value(), original);
    }
}

TEST(jsonUnicodeEscapes)
{
    const auto parsed = parseJson("\"\\u00e9 \\uD834\\uDD1E\"");
    EXPECT_TRUE(parsed.hasValue());
    if (parsed.hasValue() && parsed.value().asString() != nullptr) {
        EXPECT_EQ(*parsed.value().asString(), std::string("\xC3\xA9 \xF0\x9D\x84\x9E"));
    }
}

TEST(jsonInvalidInputsAreRejected)
{
    const char* invalid[] = {
        "{}x",
        "[1,]",
        "{\"a\":1,}",
        "\"unterminated",
        "\"\\uD800\"",
        "\"\\uDC00\"",
        "\"\\q\"",
        "01",
        "1.",
        "tru",
        "\"a\nb\"",
        "\"a\x01b\"",
        "\"\xFF\"",
        "{\"a\":1 \"b\":2}",
    };
    for (const char* text : invalid) {
        const auto result = parseJson(text);
        EXPECT_FALSE(result.hasValue());
        if (!result.hasValue()) {
            EXPECT_EQ(result.error().code, core::ErrorCode::Parse);
        }
    }
}

TEST(jsonDuplicateKeysRejectedByDefault)
{
    const auto rejected = parseJson("{\"a\":1,\"a\":2}");
    EXPECT_FALSE(rejected.hasValue());

    JsonLimits limits;
    limits.allowDuplicateKeys = true;
    const auto allowed = parseJson("{\"a\":1,\"a\":2}", limits);
    EXPECT_TRUE(allowed.hasValue());
    if (allowed.hasValue()) {
        const JsonValue* first = allowed.value().find("a");
        EXPECT_TRUE(first != nullptr);
        if (first != nullptr) {
            EXPECT_EQ(first->asInteger().value_or(0), std::int64_t{1});
        }
    }
}

TEST(jsonNumbers)
{
    const auto value = parseJson("1.5e2");
    EXPECT_TRUE(value.hasValue());
    if (value.hasValue()) {
        EXPECT_EQ(value.value().asNumber().value_or(0.0), 150.0);
    }

    const auto integer = parseJson("42");
    EXPECT_TRUE(integer.hasValue());
    if (integer.hasValue()) {
        EXPECT_EQ(integer.value().asInteger().value_or(0), std::int64_t{42});
    }

    const auto fraction = parseJson("42.5");
    EXPECT_TRUE(fraction.hasValue());
    if (fraction.hasValue()) {
        EXPECT_FALSE(fraction.value().asInteger().has_value());
    }

    EXPECT_FALSE(parseJson("1e999").hasValue());
    EXPECT_FALSE(parseJson("-").hasValue());
}

TEST(jsonOversizedDocumentRejected)
{
    JsonLimits limits;
    limits.maxBytes = 8;
    const auto result = parseJson("{\"long\": 1}", limits);
    EXPECT_FALSE(result.hasValue());
    if (!result.hasValue()) {
        EXPECT_EQ(result.error().code, core::ErrorCode::ResourceExhausted);
    }
}

TEST(jsonDeepDocumentRejected)
{
    std::string deep;
    for (int i = 0; i < 20; ++i) {
        deep.push_back('[');
    }
    for (int i = 0; i < 20; ++i) {
        deep.push_back(']');
    }
    JsonLimits limits;
    limits.maxDepth = 5;
    const auto result = parseJson(deep, limits);
    EXPECT_FALSE(result.hasValue());
    if (!result.hasValue()) {
        EXPECT_EQ(result.error().code, core::ErrorCode::ResourceExhausted);
    }
}
