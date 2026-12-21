// Property-based checks for the interchange formats: generated documents must
// survive a serialize/parse round trip, and malformed, oversized or injected
// input must be rejected or neutralised rather than silently accepted.

#include "TestHarness.h"

#include "Interoperability/Csv.h"
#include "Interoperability/Json.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace equilorien::interoperability;
namespace core = equilorien::core;

namespace {

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next()
    {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return state_ >> 33;
    }

    int range(int low, int high) { return low + static_cast<int>(next() % static_cast<std::uint64_t>(high - low + 1)); }

private:
    std::uint64_t state_;
};

std::string randomString(Rng& rng)
{
    static const std::vector<std::string> pieces = {
        "a", "Z", "0", " ", "\"", "\\", "/", "\n", "\t", "\r", "\xC3\xA9", "\xF0\x9F\x98\x80", "=", "+", "-", "@"};
    std::string value;
    const int length = rng.range(0, 6);
    for (int i = 0; i < length; ++i) {
        value += pieces[static_cast<std::size_t>(rng.range(0, static_cast<int>(pieces.size()) - 1))];
    }
    return value;
}

JsonValue randomJson(Rng& rng, int depth)
{
    const int kind = depth <= 0 ? rng.range(0, 2) : rng.range(0, 5);
    switch (kind) {
    case 0:
        return JsonValue();
    case 1:
        return JsonValue(rng.range(0, 1) == 1);
    case 2: {
        const int choice = rng.range(0, 2);
        if (choice == 0) {
            return JsonValue(rng.range(-1'000'000, 1'000'000));
        }
        if (choice == 1) {
            return JsonValue(static_cast<double>(rng.range(-1'000'000, 1'000'000)) / 1000.0);
        }
        return JsonValue(randomString(rng));
    }
    case 3: {
        JsonValue array = JsonValue::array();
        const int count = rng.range(0, 4);
        for (int i = 0; i < count; ++i) {
            array.push(randomJson(rng, depth - 1));
        }
        return array;
    }
    default: {
        JsonValue object = JsonValue::object();
        const int count = rng.range(0, 4);
        for (int i = 0; i < count; ++i) {
            object.set("key-" + std::to_string(i), randomJson(rng, depth - 1));
        }
        return object;
    }
    }
}

std::string randomField(Rng& rng)
{
    static const std::vector<std::string> pieces = {"a", "b", "0", ",", "\"", "\n", "\r\n", " ", "\xC3\xBC", ";", "\t"};
    std::string value;
    const int length = rng.range(0, 6);
    for (int i = 0; i < length; ++i) {
        value += pieces[static_cast<std::size_t>(rng.range(0, static_cast<int>(pieces.size()) - 1))];
    }
    // Occasionally pad so leading/trailing spaces exercise quoting.
    if (rng.range(0, 3) == 0) {
        value = " " + value + " ";
    }
    return value;
}

} // namespace

TEST(json_round_trips_random_documents)
{
    Rng rng{0x1500};
    for (int instance = 0; instance < 300; ++instance) {
        const JsonValue original = randomJson(rng, 4);
        const std::string text = serializeJson(original);
        const auto parsed = parseJson(text);
        EXPECT_TRUE(parsed.hasValue());
        if (parsed.hasValue()) {
            EXPECT_EQ(parsed.value(), original);
        }
        const std::string pretty = serializeJson(original, true);
        const auto reparsed = parseJson(pretty);
        EXPECT_TRUE(reparsed.hasValue());
        if (reparsed.hasValue()) {
            EXPECT_EQ(reparsed.value(), original);
        }
    }
}

TEST(json_rejects_truncated_and_trailing_garbage)
{
    Rng rng{0xBAD};
    for (int instance = 0; instance < 100; ++instance) {
        JsonValue document = JsonValue::object();
        document.set("value", randomJson(rng, 3));
        const std::string text = serializeJson(document);
        EXPECT_FALSE(parseJson(text.substr(0, text.size() - 1)).hasValue());
        EXPECT_FALSE(parseJson(text + "x").hasValue());
        EXPECT_FALSE(parseJson(text + text).hasValue());
    }
}

TEST(json_limits_are_enforced)
{
    const std::string valid = "{\"a\":[1,2,3],\"b\":\"text\"}";
    EXPECT_TRUE(parseJson(valid).hasValue());

    JsonLimits bytes;
    bytes.maxBytes = valid.size() - 1;
    EXPECT_FALSE(parseJson(valid, bytes).hasValue());

    std::string nested;
    for (int i = 0; i < 100; ++i) {
        nested += "[";
    }
    nested += "1";
    for (int i = 0; i < 100; ++i) {
        nested += "]";
    }
    JsonLimits shallow;
    shallow.maxDepth = 64;
    EXPECT_FALSE(parseJson(nested, shallow).hasValue());
    JsonLimits deep;
    deep.maxDepth = 200;
    EXPECT_TRUE(parseJson(nested, deep).hasValue());

    JsonLimits tinyString;
    tinyString.maxStringBytes = 2;
    EXPECT_FALSE(parseJson("\"longer than two\"", tinyString).hasValue());

    // Duplicate keys are rejected by default and only accepted on request.
    EXPECT_FALSE(parseJson("{\"a\":1,\"a\":2}").hasValue());
    JsonLimits permissive;
    permissive.allowDuplicateKeys = true;
    EXPECT_TRUE(parseJson("{\"a\":1,\"a\":2}", permissive).hasValue());
}

TEST(csv_round_trips_random_rows)
{
    Rng rng{0xC5F};
    for (int instance = 0; instance < 300; ++instance) {
        std::vector<std::vector<std::string>> rows;
        const int rowCount = rng.range(0, 5);
        for (int r = 0; r < rowCount; ++r) {
            std::vector<std::string> row;
            const int columnCount = rng.range(1, 4);
            for (int c = 0; c < columnCount; ++c) {
                row.push_back(randomField(rng));
            }
            rows.push_back(std::move(row));
        }
        const std::string text = writeCsvRows(rows, {}, false);
        CsvParseOptions options;
        options.firstRowIsHeader = false;
        const auto parsed = parseCsv(text, options);
        EXPECT_TRUE(parsed.hasValue());
        if (parsed.hasValue()) {
            EXPECT_EQ(parsed.value().rows, rows);
        }
    }
}

TEST(csv_formula_injection_is_neutralised)
{
    for (const std::string dangerous : {"=SUM(A1:A2)", "+1", "-5", "@cmd", "\tleading tab", "\rleading cr"}) {
        const std::vector<std::vector<std::string>> rows = {{dangerous, "safe"}};
        const std::string protectedText = writeCsvRows(rows, {}, true);
        CsvParseOptions options;
        options.firstRowIsHeader = false;
        const auto protectedTable = parseCsv(protectedText, options);
        EXPECT_TRUE(protectedTable.hasValue());
        if (protectedTable.hasValue()) {
            EXPECT_EQ(protectedTable.value().rows[0][0], "'" + dangerous);
            EXPECT_EQ(protectedTable.value().rows[0][1], std::string("safe"));
        }
        // Without protection the value is preserved exactly.
        const auto rawTable = parseCsv(writeCsvRows(rows, {}, false), options);
        EXPECT_TRUE(rawTable.hasValue());
        if (rawTable.hasValue()) {
            EXPECT_EQ(rawTable.value().rows[0][0], dangerous);
        }
    }
}

TEST(csv_limits_and_malformed_input_are_rejected)
{
    EXPECT_FALSE(parseCsv("\"unterminated").hasValue());
    EXPECT_FALSE(parseCsv("a\"b,c\n").hasValue());
    EXPECT_FALSE(parseCsv("\"closed\"x\n").hasValue());

    CsvParseOptions options;
    options.firstRowIsHeader = false;
    const std::string text = "a,b\nc,d\n";

    CsvParseOptions bytes = options;
    bytes.limits.maxBytes = text.size() - 1;
    EXPECT_FALSE(parseCsv(text, bytes).hasValue());

    CsvParseOptions rows = options;
    rows.limits.maxRows = 0;
    EXPECT_FALSE(parseCsv(text, rows).hasValue());

    CsvParseOptions columns = options;
    columns.limits.maxColumns = 1;
    EXPECT_FALSE(parseCsv(text, columns).hasValue());

    CsvParseOptions field = options;
    field.limits.maxFieldBytes = 0;
    EXPECT_FALSE(parseCsv(text, field).hasValue());
}
