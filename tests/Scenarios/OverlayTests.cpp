#include "Scenarios/Overlay.h"
#include "TestHarness.h"

#include <cstdint>

namespace core = equilorien::core;
using namespace equilorien::scenarios;

namespace {

EntityRef task(const char* id)
{
    return EntityRef{"task", id};
}

ScenarioChange durationChange(std::int64_t oldValue, std::int64_t newValue)
{
    return ScenarioChange{
        task("t1"), "duration", Value::integer(oldValue), Value::integer(newValue)};
}

} // namespace

TEST(overlay_does_not_modify_the_baseline)
{
    BaselineSnapshot baseline(7);
    baseline.set(task("t1"), "duration", Value::integer(30));

    Scenario scenario("More time", 7);
    EXPECT_TRUE(scenario.edit(durationChange(30, 45)).ok());

    const OverlayResult overlay = applyOverlay(baseline, scenario);
    EXPECT_FALSE(overlay.hasConflicts());
    EXPECT_EQ(baseline.revision(), Revision{7});
    EXPECT_EQ(
        baseline.find(task("t1"), "duration").value_or(Value{}), Value::integer(30));
    EXPECT_EQ(
        overlay.derived.find(task("t1"), "duration").value_or(Value{}), Value::integer(45));
}

TEST(overlay_detects_conflict_after_baseline_advance)
{
    BaselineSnapshot baseline(7);
    baseline.set(task("t1"), "duration", Value::integer(30));

    Scenario scenario("More time", 7);
    EXPECT_TRUE(scenario.edit(durationChange(30, 45)).ok());

    baseline.set(task("t1"), "duration", Value::integer(50));
    baseline.advanceRevision();

    const OverlayResult overlay = applyOverlay(baseline, scenario);
    EXPECT_TRUE(overlay.hasConflicts());
    if (!overlay.conflicts.empty()) {
        EXPECT_EQ(overlay.conflicts.front().kind, ConflictKind::RevisionMismatch);
        EXPECT_EQ(overlay.conflicts.front().baselineRevision, Revision{8});
        EXPECT_EQ(overlay.conflicts.front().scenarioRevision, Revision{7});
    }
    // The conflicted change was not written into the derived snapshot.
    EXPECT_EQ(
        overlay.derived.find(task("t1"), "duration").value_or(Value{}), Value::integer(50));
}

TEST(overlay_detects_value_conflict_without_revision_change)
{
    BaselineSnapshot baseline(7);
    baseline.set(task("t1"), "duration", Value::integer(30));

    Scenario scenario("More time", 7);
    EXPECT_TRUE(scenario.edit(durationChange(30, 45)).ok());

    baseline.set(task("t1"), "duration", Value::integer(35));

    const OverlayResult overlay = applyOverlay(baseline, scenario);
    EXPECT_TRUE(overlay.hasConflicts());
    if (!overlay.conflicts.empty()) {
        EXPECT_EQ(overlay.conflicts.front().kind, ConflictKind::ValueMismatch);
        EXPECT_EQ(overlay.conflicts.front().baselineValue, Value::integer(35));
    }
}

TEST(overlay_can_erase_a_field)
{
    BaselineSnapshot baseline(3);
    baseline.set(task("t1"), "deadline", Value::text("Friday"));

    Scenario scenario("Remove deadline", 3);
    EXPECT_TRUE(
        scenario.edit(ScenarioChange{
            task("t1"), "deadline", Value::text("Friday"), Value::absent()}).ok());

    const OverlayResult overlay = applyOverlay(baseline, scenario);
    EXPECT_FALSE(overlay.hasConflicts());
    EXPECT_FALSE(overlay.derived.find(task("t1"), "deadline").has_value());
    EXPECT_TRUE(baseline.find(task("t1"), "deadline").has_value());
}

TEST(prepare_apply_returns_changes_without_committing)
{
    BaselineSnapshot baseline(3);
    baseline.set(task("t1"), "duration", Value::integer(10));

    Scenario scenario("Longer", 3);
    EXPECT_TRUE(scenario.edit(durationChange(10, 20)).ok());

    auto prepared = prepareApply(baseline, scenario);
    EXPECT_TRUE(prepared.hasValue());
    if (prepared) {
        EXPECT_EQ(prepared.value().baselineRevision, Revision{3});
        EXPECT_EQ(prepared.value().changes.size(), std::size_t{1});
        EXPECT_EQ(prepared.value().changes.front().newValue, Value::integer(20));
    }

    // Nothing was committed to the baseline.
    EXPECT_EQ(baseline.revision(), Revision{3});
    EXPECT_EQ(
        baseline.find(task("t1"), "duration").value_or(Value{}), Value::integer(10));
}

TEST(prepare_apply_rejects_a_conflicting_scenario)
{
    BaselineSnapshot baseline(3);
    baseline.set(task("t1"), "duration", Value::integer(10));

    Scenario scenario("Longer", 3);
    EXPECT_TRUE(scenario.edit(durationChange(10, 20)).ok());
    baseline.advanceRevision();

    auto prepared = prepareApply(baseline, scenario);
    EXPECT_FALSE(prepared.hasValue());
    if (!prepared) {
        EXPECT_EQ(prepared.error().code, core::ErrorCode::Conflict);
    }
}
