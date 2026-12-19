#include "Decisions/Comparison.h"
#include "TestHarness.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace equilorien::decisions;
using namespace equilorien::core;

ComparisonSpec baseSpec()
{
    ComparisonSpec spec;
    spec.dimensions = {
        ComparisonDimension{"quality", "Quality", "points", true, 0.0, 10.0, 1.0, true},
        ComparisonDimension{"cost", "Cost", "money", false, 0.0, 100.0, 1.0, true},
    };
    spec.lexicographicOrder = {"quality", "cost"};
    spec.protectedRequirements = {"budget"};
    return spec;
}

std::vector<PlanCandidate> baseCandidates()
{
    return {
        PlanCandidate{"A", "work", {8.0, 20.0}, {"budget"}},
        PlanCandidate{"B", "work", {8.0, 10.0}, {"budget"}},
        PlanCandidate{"C", "work", {9.0, 90.0}, {"budget"}},
        PlanCandidate{"D", "work", {10.0, 0.0}, {}}, // violates the protected requirement
    };
}

bool contains(const std::vector<std::string>& values, const std::string& value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

} // namespace

TEST(pareto_frontier_excludes_dominated_plans)
{
    const ComparisonSpec spec = baseSpec();
    const std::vector<std::string> frontier = paretoFrontier(baseCandidates(), spec);

    EXPECT_TRUE(contains(frontier, "B"));
    EXPECT_TRUE(contains(frontier, "C"));
    EXPECT_FALSE(contains(frontier, "A")); // B is at least as good and cheaper
    EXPECT_FALSE(contains(frontier, "D")); // fails a protected requirement
}

TEST(lexicographic_ordering_follows_declared_objectives)
{
    const ComparisonSpec spec = baseSpec();
    const auto ranked = rankLexicographically(baseCandidates(), spec);
    EXPECT_TRUE(ranked.hasValue());
    if (!ranked.hasValue()) {
        return;
    }
    const std::vector<RankedCandidate>& order = ranked.value();
    EXPECT_EQ(order.size(), std::size_t{3}); // D excluded

    EXPECT_EQ(order[0].id, std::string("C"));
    EXPECT_EQ(order[1].id, std::string("B"));
    EXPECT_EQ(order[2].id, std::string("A"));
    EXPECT_EQ(order[0].rank, std::size_t{0});
    EXPECT_EQ(order[1].rank, std::size_t{1});
    EXPECT_EQ(order[2].rank, std::size_t{2});
}

TEST(weighted_tradeoff_requires_user_weights)
{
    ComparisonSpec spec = baseSpec();
    spec.dimensions[1].weightProvided = false;

    const auto ranked = rankWeightedTradeoff(baseCandidates(), spec);
    EXPECT_FALSE(ranked.hasValue());
    if (!ranked.hasValue()) {
        EXPECT_EQ(ranked.error().code, ErrorCode::InvalidArgument);
    }
}

TEST(weighted_tradeoff_normalizes_declared_ranges)
{
    const ComparisonSpec spec = baseSpec();
    const auto ranked = rankWeightedTradeoff(baseCandidates(), spec);
    EXPECT_TRUE(ranked.hasValue());
    if (!ranked.hasValue()) {
        return;
    }
    const std::vector<RankedCandidate>& order = ranked.value();
    EXPECT_EQ(order.size(), std::size_t{3});
    EXPECT_EQ(order[0].id, std::string("B"));
    EXPECT_EQ(order[1].id, std::string("A"));
    EXPECT_EQ(order[2].id, std::string("C"));
    EXPECT_TRUE(order[0].score.has_value());
    if (order[0].score.has_value()) {
        EXPECT_NEAR(*order[0].score, 0.85, 1e-12);
    }
}

TEST(domain_optimization_keeps_unscored_candidates_explicit)
{
    const ComparisonSpec spec = baseSpec();
    const auto comparator = [](const PlanCandidate& candidate) -> std::optional<double> {
        if (candidate.id == "C") {
            return std::nullopt;
        }
        return candidate.dimensionValues[0];
    };

    const auto ranked = optimizeWithinDomain(baseCandidates(), spec, comparator);
    EXPECT_TRUE(ranked.hasValue());
    if (!ranked.hasValue()) {
        return;
    }
    const std::vector<RankedCandidate>& order = ranked.value();
    EXPECT_EQ(order.size(), std::size_t{3});
    EXPECT_EQ(order.back().id, std::string("C"));
    EXPECT_EQ(order.back().availability, Availability::Unknown);
    EXPECT_FALSE(order.back().score.has_value());
}

TEST(protected_requirements_are_reported_not_traded)
{
    const ComparisonSpec spec = baseSpec();
    const RequirementCheck check = checkProtectedRequirements(baseCandidates().back(), spec);
    EXPECT_FALSE(check.satisfied);
    EXPECT_EQ(check.missing.size(), std::size_t{1});
    if (!check.missing.empty()) {
        EXPECT_EQ(check.missing[0], std::string("budget"));
    }
}
