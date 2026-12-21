#include "Scenarios/Templates.h"
#include "TestHarness.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace equilorien::scenarios;
using equilorien::core::LocalDate;

TEST(scenario_field_definitions_are_typed)
{
    const ScenarioFieldDefinition* weight = findScenarioField("assessment", "weight");
    EXPECT_TRUE(weight != nullptr);
    EXPECT_TRUE(weight->kind == ValueKind::Decimal);
    const ScenarioFieldDefinition* due = findScenarioField("assessment", "dueAt");
    EXPECT_TRUE(due != nullptr);
    EXPECT_TRUE(due->kind == ValueKind::Date);
    EXPECT_TRUE(findScenarioField("assessment", "not-a-field") == nullptr);
}

TEST(scenario_templates_instantiate_typed_values_from_the_baseline)
{
    const auto templates = builtInScenarioTemplates();
    EXPECT_TRUE(templates.size() >= 4);
    const auto found = std::find_if(templates.begin(), templates.end(), [](const ScenarioTemplate& candidate) {
        return candidate.id == "assessment-deadline";
    });
    EXPECT_TRUE(found != templates.end());
    if (found == templates.end()) {
        return;
    }

    BaselineSnapshot baseline(2);
    baseline.set(EntityRef{"assessment", "a1"}, "dueAt", Value::date(LocalDate{2026, 1, 5}));
    const std::vector<Value> values{Value::date(LocalDate{2026, 1, 20})};
    const auto changes = instantiateScenarioTemplate(*found, {{"assessment", "a1"}}, values, baseline);
    EXPECT_EQ(changes.size(), std::size_t{1});
    EXPECT_EQ(changes.front().oldValue, Value::date(LocalDate{2026, 1, 5}));
    EXPECT_EQ(changes.front().newValue, Value::date(LocalDate{2026, 1, 20}));
    EXPECT_TRUE(changes.front().newValue.kind() == ValueKind::Date);
}

TEST(scenario_templates_skip_missing_entities_instead_of_inventing_them)
{
    const auto templates = builtInScenarioTemplates();
    const ScenarioTemplate& first = templates.front();
    const auto changes = instantiateScenarioTemplate(first, {}, {Value::integer(30)}, BaselineSnapshot{});
    EXPECT_TRUE(changes.empty());
}
