#pragma once

// Manifest-driven scenario corpus. Every scenario declares the family it
// belongs to, the assumptions its inputs rest on and the invariants it checks,
// and may carry an independently computed reference value. The manifest is
// populated at static-initialisation time; each scenario is also a normal
// harness TEST so a failure names the scenario.

#include "TestHarness.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::corpus {

struct ScenarioRecord {
    std::string name;
    std::string family;
    std::vector<std::string> assumptions;
    std::vector<std::string> invariants;
    // A reference value or description computed independently of the
    // implementation under test (specification fixture, hand calculation or
    // brute-force enumeration inside the scenario).
    std::optional<std::string> reference;
    std::function<void()> run;
};

inline std::vector<std::string> splitNotes(const std::string& text)
{
    std::vector<std::string> notes;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find(';', start);
        std::string item = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const std::size_t first = item.find_first_not_of(" \t\n");
        const std::size_t last = item.find_last_not_of(" \t\n");
        if (first != std::string::npos) {
            notes.push_back(item.substr(first, last - first + 1));
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return notes;
}

inline std::vector<ScenarioRecord>& manifest()
{
    static std::vector<ScenarioRecord> records;
    return records;
}

struct ScenarioRegistrar {
    ScenarioRegistrar(const char* name, const char* family, const char* assumptions, const char* invariants,
                      std::optional<std::string> reference, std::function<void()> run)
    {
        ScenarioRecord record;
        record.name = name;
        record.family = family;
        record.assumptions = splitNotes(assumptions);
        record.invariants = splitNotes(invariants);
        record.reference = std::move(reference);
        if (record.reference.has_value() && record.reference->empty()) {
            record.reference.reset();
        }
        record.run = std::move(run);
        manifest().push_back(std::move(record));
    }
};

inline const ScenarioRecord* findScenario(const std::string& name)
{
    const auto& records = manifest();
    const auto found = std::find_if(records.begin(), records.end(),
                                    [&](const ScenarioRecord& record) { return record.name == name; });
    return found == records.end() ? nullptr : &*found;
}

inline void runScenario(const std::string& name)
{
    const ScenarioRecord* record = findScenario(name);
    EXPECT_TRUE(record != nullptr);
    if (record != nullptr) {
        record->run();
    }
}

} // namespace equilorien::corpus

#define CORPUS_SCENARIO(testName, familyName, assumptionsText, invariantsText, referenceText, ...) \
    static void testName##_corpusBody();                                                          \
    [[maybe_unused]] static const ::equilorien::corpus::ScenarioRegistrar testName##_corpusRegistrar( \
        #testName, familyName, assumptionsText, invariantsText, referenceText, &testName##_corpusBody); \
    TEST(testName) { ::equilorien::corpus::runScenario(#testName); }                              \
    static void testName##_corpusBody() __VA_ARGS__
