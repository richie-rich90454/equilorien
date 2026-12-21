#include "Scenarios/Dependencies.h"
#include "TestHarness.h"

#include <string>

using namespace equilorien::scenarios;

namespace {

EntityRef course(const std::string& id) { return EntityRef{"course", id}; }
EntityRef assessment(const std::string& id) { return EntityRef{"assessment", id}; }
EntityRef topic(const std::string& id) { return EntityRef{"topic", id}; }

BaselineSnapshot baseline()
{
    BaselineSnapshot snapshot(3);
    snapshot.set(course("c1"), "title", Value::text("AP Chemistry"));
    snapshot.set(assessment("a1"), "weight", Value::decimal(18.0));
    snapshot.set(topic("t1"), "mastery", Value::decimal(0.4));
    return snapshot;
}

EntityDependencyGraph graph()
{
    EntityDependencyGraph graph;
    graph.addEdge(DomainEdge{course("c1"), assessment("a1"), "course owns assessment", false});
    graph.addEdge(DomainEdge{assessment("a1"), topic("t1"), "assessment covers topic", true});
    graph.addEdge(DomainEdge{assessment("a1"), course("missing"), "graded in course", false});
    return graph;
}

} // namespace

TEST(scenario_effects_are_classified_by_relationship_kind)
{
    Scenario scenario("Weight change", 3);
    EXPECT_TRUE(scenario
                    .edit(ScenarioChange{course("c1"), "title", Value::text("AP Chemistry"),
                                         Value::text("Chemistry Honors")})
                    .ok());

    const auto effects = analyzeScenarioEffects(scenario, baseline(), graph());

    int direct = 0;
    int propagated = 0;
    int inferred = 0;
    int unavailable = 0;
    for (const auto& effect : effects) {
        switch (effect.kind) {
        case EffectKind::Direct:
            ++direct;
            EXPECT_EQ(effect.entity.id, std::string("c1"));
            EXPECT_EQ(effect.field, std::string("title"));
            EXPECT_EQ(effect.newValue, Value::text("Chemistry Honors"));
            break;
        case EffectKind::Propagated:
            ++propagated;
            EXPECT_EQ(effect.entity.id, std::string("a1"));
            EXPECT_EQ(effect.causalPath.size(), std::size_t{1});
            EXPECT_TRUE(effect.explanation.find("course owns assessment") != std::string::npos);
            break;
        case EffectKind::Inferred:
            ++inferred;
            EXPECT_EQ(effect.entity.id, std::string("t1"));
            EXPECT_EQ(effect.causalPath.size(), std::size_t{2});
            EXPECT_TRUE(effect.explanation.find("soft relationship") != std::string::npos);
            break;
        case EffectKind::Unavailable:
            ++unavailable;
            EXPECT_EQ(effect.entity.id, std::string("missing"));
            EXPECT_TRUE(effect.explanation.find("not present in the baseline") != std::string::npos);
            break;
        }
    }
    EXPECT_EQ(direct, 1);
    EXPECT_EQ(propagated, 1);
    EXPECT_EQ(inferred, 1);
    EXPECT_EQ(unavailable, 1);
}

TEST(scenario_effects_without_relationships_stay_direct)
{
    Scenario scenario("Plain", 0);
    EXPECT_TRUE(scenario
                    .edit(ScenarioChange{assessment("a9"), "weight", Value::decimal(10.0),
                                         Value::decimal(12.0)})
                    .ok());
    const auto effects = analyzeScenarioEffects(scenario, BaselineSnapshot{}, EntityDependencyGraph{});
    EXPECT_EQ(effects.size(), std::size_t{1});
    EXPECT_TRUE(effects.front().kind == EffectKind::Direct);
}
