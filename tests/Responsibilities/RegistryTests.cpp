#include "TestHarness.h"

#include "Responsibilities/Registry.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace equilorien::responsibilities;

TEST(RegistryHasExactlyFiftyUniquePresets)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();
    EXPECT_EQ(registry.size(), std::size_t{50});
    EXPECT_EQ(registry.all().size(), std::size_t{50});

    std::set<std::string> ids;
    for (const ResponsibilityProfile& profile : registry.all()) {
        EXPECT_FALSE(profile.id.empty());
        ids.insert(profile.id);
    }
    EXPECT_EQ(ids.size(), std::size_t{50});
}

TEST(RegistryGroupsMatchTheSpecification)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();
    EXPECT_EQ(registry.groups().size(), std::size_t{4});
    if (registry.groups().size() != 4) {
        return;
    }
    EXPECT_EQ(registry.groups()[0].presetIds.size(), std::size_t{15}); // academic
    EXPECT_EQ(registry.groups()[1].presetIds.size(), std::size_t{10}); // development
    EXPECT_EQ(registry.groups()[2].presetIds.size(), std::size_t{10}); // organizational
    EXPECT_EQ(registry.groups()[3].presetIds.size(), std::size_t{15}); // personal

    EXPECT_EQ(registry.byCategory(PresetCategory::Academic).size(), std::size_t{15});
    EXPECT_EQ(registry.byCategory(PresetCategory::Development).size(), std::size_t{10});
    EXPECT_EQ(registry.byCategory(PresetCategory::Organizational).size(), std::size_t{10});
    EXPECT_EQ(registry.byCategory(PresetCategory::Personal).size(), std::size_t{15});

    EXPECT_EQ(std::string(toString(PresetCategory::Academic)), std::string("academic"));
}

TEST(RegistryPresetsAreRealProfiles)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();
    int fixed = 0;
    int divisible = 0;
    int recurring = 0;

    for (const ResponsibilityProfile& profile : registry.all()) {
        EXPECT_FALSE(profile.displayName.empty());
        EXPECT_FALSE(profile.category.empty());
        EXPECT_FALSE(profile.fields.empty());
        EXPECT_FALSE(profile.defaults.empty());
        EXPECT_FALSE(profile.modelBindings.empty());
        EXPECT_FALSE(profile.decisionMetrics.empty());
        EXPECT_EQ(profile.version, 1);
        EXPECT_FALSE(profile.inheritsFrom.has_value());

        std::set<std::string> fieldIds;
        for (const FieldDefinition& field : profile.fields) {
            EXPECT_FALSE(field.id.empty());
            EXPECT_FALSE(field.label.empty());
            fieldIds.insert(field.id);
        }
        EXPECT_EQ(fieldIds.size(), profile.fields.size());

        // Every default refers to a declared field.
        for (const auto& [fieldId, value] : profile.defaults) {
            (void)value;
            EXPECT_TRUE(fieldIds.contains(fieldId));
        }

        switch (profile.scheduling.defaultBehavior) {
        case SchedulingBehavior::Fixed: ++fixed; break;
        case SchedulingBehavior::Divisible: ++divisible; break;
        case SchedulingBehavior::Recurring: ++recurring; break;
        case SchedulingBehavior::Flexible:
        case SchedulingBehavior::ContiguousOnly:
            break;
        }
    }

    EXPECT_TRUE(fixed > 0);
    EXPECT_TRUE(divisible > 0);
    EXPECT_TRUE(recurring > 0);
}

TEST(RegistrySpotChecks)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();

    const ResponsibilityProfile* examination = registry.find("academic.examination");
    EXPECT_TRUE(examination != nullptr);
    if (examination != nullptr) {
        EXPECT_TRUE(examination->scheduling.defaultBehavior == SchedulingBehavior::Fixed);
        EXPECT_TRUE(examination->defaults.contains("open-book"));
        EXPECT_TRUE(std::get<bool>(examination->defaults.at("open-book")) == false);
    }

    const ResponsibilityProfile* memorization = registry.find("academic.memorization");
    EXPECT_TRUE(memorization != nullptr);
    if (memorization != nullptr) {
        EXPECT_TRUE(memorization->scheduling.defaultBehavior == SchedulingBehavior::Recurring);
        const auto binding = [&](const std::string& id) {
            return std::find(memorization->modelBindings.begin(), memorization->modelBindings.end(), id)
                != memorization->modelBindings.end();
        };
        EXPECT_TRUE(binding("scheduling.spaced-repetition"));
    }

    const ResponsibilityProfile* deployment = registry.find("development.deployment");
    EXPECT_TRUE(deployment != nullptr);
    if (deployment != nullptr) {
        EXPECT_NEAR(deployment->progress.completionThreshold, 1.0, 1e-12);
        EXPECT_TRUE(deployment->progress.thresholdBonus > 0.0);
    }

    const ResponsibilityProfile* essay = registry.find("academic.essay");
    EXPECT_TRUE(essay != nullptr);
    if (essay != nullptr) {
        const auto hasField = [&](const std::string& id) {
            return std::any_of(essay->fields.begin(), essay->fields.end(),
                [&id](const FieldDefinition& field) { return field.id == id; });
        };
        EXPECT_TRUE(hasField("word-count"));
        EXPECT_TRUE(hasField("citation-style"));
    }

    const ResponsibilityProfile* habit = registry.find("personal.habit");
    EXPECT_TRUE(habit != nullptr);
    if (habit != nullptr) {
        EXPECT_TRUE(habit->reminders.leadTimes.empty());
    }

    EXPECT_TRUE(registry.find("nope.nothing") == nullptr);
    EXPECT_TRUE(registry.find("academic.major-assessment") != nullptr);
}
