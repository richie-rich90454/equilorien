#pragma once

#include "Core/Result.h"
#include "Core/Types.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// Cross-domain comparison is always performed under a declared policy. No
// function here claims objective superiority: the result is relative to the
// supplied requirements and preferences.
enum class ComparisonPolicy {
    ProtectedRequirements,
    DomainSpecific,
    WeightedTradeoff,
    Lexicographic,
    Pareto
};

// One trade-off dimension. normalizationMin/Max declare the numeric range used
// before any weighted trade-off. weightProvided distinguishes a real user
// weight from a default zero.
struct ComparisonDimension {
    std::string id;
    std::string label;
    std::string unit;
    bool higherIsBetter{true};
    double normalizationMin{0.0};
    double normalizationMax{1.0};
    double weight{0.0};
    bool weightProvided{false};
};

struct PlanCandidate {
    std::string id;
    std::string domainId;
    std::vector<double> dimensionValues; // aligned with ComparisonSpec::dimensions
    std::vector<std::string> satisfiedRequirements;
};

struct ComparisonSpec {
    std::vector<ComparisonDimension> dimensions;
    // Hard requirements. A candidate that misses one is never traded away.
    std::vector<std::string> protectedRequirements;
    // Dimension ids, most important first.
    std::vector<std::string> lexicographicOrder;
};

struct RequirementCheck {
    bool satisfied{true};
    std::vector<std::string> missing;
};

struct RankedCandidate {
    std::string id;
    std::size_t rank{0};
    std::optional<double> score;
    std::vector<double> keyValues;
    core::Availability availability{core::Availability::Known};
};

[[nodiscard]] RequirementCheck checkProtectedRequirements(
    const PlanCandidate& candidate,
    const ComparisonSpec& spec);

// Lexicographic ordering under the declared objective order. Candidates that
// violate a protected requirement are excluded.
[[nodiscard]] core::Result<std::vector<RankedCandidate>> rankLexicographically(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec);

// Numeric trade-off. Requires a user-provided weight on every dimension and a
// valid normalization range; otherwise it fails instead of inventing weights.
[[nodiscard]] core::Result<std::vector<RankedCandidate>> rankWeightedTradeoff(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec);

// Returns the ids of non-dominated feasible candidates. Equal candidates do not
// dominate each other, so both are returned.
[[nodiscard]] std::vector<std::string> paretoFrontier(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec);

// Domain-specific optimization delegates scoring to a domain comparator.
// nullopt means the domain cannot score that candidate; it is ranked last with
// Availability::Unknown rather than assigned a made-up value.
[[nodiscard]] core::Result<std::vector<RankedCandidate>> optimizeWithinDomain(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec,
    const std::function<std::optional<double>(const PlanCandidate&)>& domainComparator);

} // namespace equilorien::decisions
