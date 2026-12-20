#include "CorpusManifest.h"

#include "TestHarness.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace equilorien::corpus;

namespace {

const std::vector<std::string>& knownFamilies()
{
    static const std::vector<std::string> families{"academics", "scheduling", "coordination", "decisions", "data",
                                                   "projects"};
    return families;
}

} // namespace

TEST(corpus_manifest_is_well_formed)
{
    const std::vector<ScenarioRecord>& records = manifest();

    // The specification asks for a substantial corpus; 40 is the floor.
    EXPECT_TRUE(records.size() >= 40);

    std::set<std::string> names;
    std::set<std::string> families;
    for (const ScenarioRecord& record : records) {
        EXPECT_TRUE(names.insert(record.name).second); // unique names
        EXPECT_TRUE(!record.family.empty());
        EXPECT_TRUE(std::find(knownFamilies().begin(), knownFamilies().end(), record.family)
                    != knownFamilies().end());
        families.insert(record.family);
        EXPECT_TRUE(!record.assumptions.empty());
        EXPECT_TRUE(!record.invariants.empty());
        EXPECT_TRUE(static_cast<bool>(record.run));
    }

    for (const std::string& family : knownFamilies()) {
        EXPECT_TRUE(families.count(family) == 1);
    }
}
