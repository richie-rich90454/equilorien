#include "Responsibilities/ModelFamilies.h"
#include "Responsibilities/Registry.h"

#include "TestHarness.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace equilorien::responsibilities;

namespace {

bool hasFamily(const std::vector<ModelFamily>& families, ModelFamily family)
{
    return std::find(families.begin(), families.end(), family) != families.end();
}

} // namespace

TEST(ModelFamilyRegistryDeclaresAllReusableFamilies)
{
    const ModelFamilyRegistry& registry = ModelFamilyRegistry::builtIn();
    EXPECT_EQ(registry.families().size(), std::size_t{15});
    for (const ModelFamilyDescriptor& descriptor : registry.families()) {
        EXPECT_FALSE(descriptor.id.empty());
        EXPECT_EQ(descriptor.id, std::string(toString(descriptor.family)));
        EXPECT_TRUE(registry.descriptor(descriptor.family) != nullptr);
    }
}

TEST(ModelFamilyRegistryResolvesDeclaredBindings)
{
    const ModelFamilyRegistry& registry = ModelFamilyRegistry::builtIn();

    const ModelBindingResolution gradeImpact = registry.resolve("benefit.grade-impact");
    EXPECT_TRUE(gradeImpact.resolved);
    EXPECT_TRUE(hasFamily(gradeImpact.families, ModelFamily::AcademicAssessment));
    EXPECT_TRUE(hasFamily(gradeImpact.families, ModelFamily::PartialCreditWork));

    const ModelBindingResolution spacing = registry.resolve("scheduling.spaced-repetition");
    EXPECT_TRUE(spacing.resolved);
    EXPECT_TRUE(hasFamily(spacing.families, ModelFamily::RecurringMaintenance));
    EXPECT_TRUE(hasFamily(spacing.families, ModelFamily::HabitAndCumulativeProgress));
}

TEST(ModelFamilyRegistryReportsUnknownBindings)
{
    const ModelFamilyRegistry& registry = ModelFamilyRegistry::builtIn();

    const ModelBindingResolution unknown = registry.resolve("bogus.model");
    EXPECT_FALSE(unknown.resolved);
    EXPECT_TRUE(unknown.families.empty());
    EXPECT_TRUE(unknown.rationale.find("no declared") != std::string::npos);

    const ModelBindingResolution malformed = registry.resolve("nodot");
    EXPECT_FALSE(malformed.resolved);
    EXPECT_TRUE(malformed.rationale.find("<group>.<model>") != std::string::npos);

    const ModelBindingResolution doubled = registry.resolve("a.b.c");
    EXPECT_FALSE(doubled.resolved);
}

TEST(ModelFamilyRegistryEveryBuiltInProfileResolves)
{
    const ModelFamilyRegistry& registry = ModelFamilyRegistry::builtIn();
    for (const ResponsibilityProfile& profile : TypeRegistry::builtIn().all()) {
        const ProfileModelComposition composition = registry.compose(profile);
        EXPECT_TRUE(composition.unresolvedBindings.empty());
        EXPECT_FALSE(composition.families.empty());
        EXPECT_FALSE(composition.bindings.empty());
    }
}

TEST(ModelFamilyRegistryParsesBindings)
{
    const ParsedModelBinding parsed = parseModelBinding("scheduling.fixed-time");
    EXPECT_TRUE(parsed.wellFormed);
    EXPECT_EQ(parsed.group, std::string("scheduling"));
    EXPECT_EQ(parsed.model, std::string("fixed-time"));

    EXPECT_FALSE(parseModelBinding("").wellFormed);
    EXPECT_FALSE(parseModelBinding(".model").wellFormed);
    EXPECT_FALSE(parseModelBinding("group.").wellFormed);
    EXPECT_FALSE(parseModelBinding("group.model.extra").wellFormed);
}

TEST(ModelFamilyRegistryCompositionIsDeduplicated)
{
    ResponsibilityProfile profile;
    profile.modelBindings = {"scheduling.fixed-time", "scheduling.calendar", "duration.fixed-event"};
    const ProfileModelComposition composition = ModelFamilyRegistry::builtIn().compose(profile);
    EXPECT_TRUE(composition.unresolvedBindings.empty());
    const auto count = std::count(composition.families.begin(), composition.families.end(),
        ModelFamily::FixedDurationCommitment);
    EXPECT_EQ(count, 1);
}
