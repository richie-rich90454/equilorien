#include "Scenarios/Scenario.h"
#include "TestHarness.h"

#include <cstdint>
#include <string>

using namespace equilorien::scenarios;

namespace {

EntityRef task(const std::string& id)
{
    return EntityRef{"task", id};
}

} // namespace

TEST(scenario_records_and_edits_changes)
{
    Scenario scenario("Plan A", 1);
    EXPECT_FALSE(scenario.id().empty());
    EXPECT_TRUE(scenario.empty());

    auto status = scenario.edit(
        ScenarioChange{task("t1"), "duration", Value::integer(30), Value::integer(45)});
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(scenario.changes().size(), std::size_t{1});

    // Editing the same field replaces the new value but keeps the baseline old value.
    status = scenario.edit(
        ScenarioChange{task("t1"), "duration", Value::integer(30), Value::integer(60)});
    EXPECT_TRUE(status.ok());
    EXPECT_EQ(scenario.changes().size(), std::size_t{1});
    EXPECT_EQ(scenario.changes().front().newValue, Value::integer(60));

    // A mismatching old value is a conflict, not a silent overwrite.
    status = scenario.edit(
        ScenarioChange{task("t1"), "duration", Value::integer(99), Value::integer(10)});
    EXPECT_FALSE(status.ok());

    // Editing back to the baseline removes the change.
    status = scenario.edit(
        ScenarioChange{task("t1"), "duration", Value::integer(30), Value::integer(30)});
    EXPECT_TRUE(status.ok());
    EXPECT_TRUE(scenario.empty());
}

TEST(scenario_rejects_meaningless_changes)
{
    Scenario scenario("Plan A", 1);
    EXPECT_FALSE(scenario.edit(
        ScenarioChange{task("t1"), "duration", Value::integer(30), Value::integer(30)}).ok());
    EXPECT_FALSE(scenario.edit(
        ScenarioChange{EntityRef{"", "t1"}, "duration", Value{}, Value::integer(30)}).ok());
    EXPECT_FALSE(scenario.edit(
        ScenarioChange{task("t1"), "", Value{}, Value::integer(30)}).ok());
}

TEST(scenario_duplicate_rename_reset_and_discard)
{
    Scenario scenario("Original", 2);
    scenario.edit(
        ScenarioChange{task("t1"), "duration", Value::integer(30), Value::integer(45)});
    scenario.edit(
        ScenarioChange{task("t2"), "priority", Value::text("low"), Value::text("high")});

    Scenario copy = scenario.duplicate("Copy");
    EXPECT_FALSE(copy.id() == scenario.id());
    EXPECT_EQ(copy.name(), std::string("Copy"));
    EXPECT_EQ(copy.baselineRevision(), scenario.baselineRevision());
    EXPECT_EQ(copy.changes().size(), scenario.changes().size());

    scenario.rename("Renamed");
    EXPECT_EQ(scenario.name(), std::string("Renamed"));

    EXPECT_TRUE(copy.discardChange(task("t1"), "duration").ok());
    EXPECT_EQ(copy.changes().size(), std::size_t{1});
    EXPECT_FALSE(copy.discardChange(task("t1"), "duration").ok());

    scenario.reset();
    EXPECT_TRUE(scenario.empty());
}

TEST(baseline_snapshot_holds_revision_and_values)
{
    BaselineSnapshot baseline(7);
    EXPECT_EQ(baseline.revision(), Revision{7});
    baseline.set(task("t1"), "duration", Value::integer(30));
    EXPECT_TRUE(baseline.find(task("t1"), "duration").has_value());
    EXPECT_EQ(
        baseline.find(task("t1"), "duration").value_or(Value{}), Value::integer(30));
    EXPECT_FALSE(baseline.find(task("t1"), "missing").has_value());

    baseline.advanceRevision();
    EXPECT_EQ(baseline.revision(), Revision{8});
    baseline.erase(task("t1"), "duration");
    EXPECT_FALSE(baseline.find(task("t1"), "duration").has_value());
}
