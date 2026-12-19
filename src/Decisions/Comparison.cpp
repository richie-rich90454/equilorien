#include "Decisions/Comparison.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {
namespace {

bool dimensionsAligned(const std::vector<PlanCandidate>& candidates, const ComparisonSpec& spec)
{
    return std::all_of(candidates.begin(), candidates.end(), [&spec](const PlanCandidate& candidate) {
        return candidate.dimensionValues.size() == spec.dimensions.size();
    });
}

bool satisfiesProtected(const PlanCandidate& candidate, const ComparisonSpec& spec)
{
    return checkProtectedRequirements(candidate, spec).satisfied;
}

// Negative when a orders before b, positive when b orders before a.
int compareValues(double a, double b, bool higherIsBetter)
{
    if (a == b) {
        return 0;
    }
    const bool aBetter = higherIsBetter ? a > b : a < b;
    return aBetter ? -1 : 1;
}

bool dominates(const PlanCandidate& a, const PlanCandidate& b, const ComparisonSpec& spec)
{
    bool strictlyBetter = false;
    for (std::size_t d = 0; d < spec.dimensions.size(); ++d) {
        const bool higherIsBetter = spec.dimensions[d].higherIsBetter;
        const double av = a.dimensionValues[d];
        const double bv = b.dimensionValues[d];
        const bool aWorse = higherIsBetter ? av < bv : av > bv;
        if (aWorse) {
            return false;
        }
        const bool aBetter = higherIsBetter ? av > bv : av < bv;
        strictlyBetter = strictlyBetter || aBetter;
    }
    return strictlyBetter;
}

} // namespace

RequirementCheck checkProtectedRequirements(const PlanCandidate& candidate, const ComparisonSpec& spec)
{
    RequirementCheck check;
    for (const std::string& requirement : spec.protectedRequirements) {
        if (std::find(candidate.satisfiedRequirements.begin(), candidate.satisfiedRequirements.end(), requirement)
            == candidate.satisfiedRequirements.end()) {
            check.satisfied = false;
            check.missing.push_back(requirement);
        }
    }
    return check;
}

core::Result<std::vector<RankedCandidate>> rankLexicographically(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec)
{
    if (!dimensionsAligned(candidates, spec)) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "candidate dimension values are not aligned with the comparison dimensions",
            "decisions.lexicographic");
    }
    if (spec.lexicographicOrder.empty()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "lexicographic ranking requires at least one objective in priority order",
            "decisions.lexicographic");
    }

    std::vector<std::size_t> order;
    order.reserve(spec.lexicographicOrder.size());
    for (const std::string& id : spec.lexicographicOrder) {
        const auto it = std::find_if(spec.dimensions.begin(), spec.dimensions.end(), [&id](const ComparisonDimension& dimension) {
            return dimension.id == id;
        });
        if (it == spec.dimensions.end()) {
            return core::makeError(
                core::ErrorCode::NotFound,
                "lexicographic objective '" + id + "' is not a declared dimension",
                "decisions.lexicographic");
        }
        order.push_back(static_cast<std::size_t>(std::distance(spec.dimensions.begin(), it)));
    }

    std::vector<PlanCandidate> feasible;
    for (const PlanCandidate& candidate : candidates) {
        if (satisfiesProtected(candidate, spec)) {
            feasible.push_back(candidate);
        }
    }

    std::stable_sort(feasible.begin(), feasible.end(), [&](const PlanCandidate& a, const PlanCandidate& b) {
        for (const std::size_t index : order) {
            const int cmp = compareValues(
                a.dimensionValues[index], b.dimensionValues[index], spec.dimensions[index].higherIsBetter);
            if (cmp != 0) {
                return cmp < 0;
            }
        }
        return a.id < b.id;
    });

    std::vector<RankedCandidate> ranked;
    ranked.reserve(feasible.size());
    std::size_t denseRank = 0;
    for (std::size_t i = 0; i < feasible.size(); ++i) {
        if (i > 0) {
            bool same = true;
            for (const std::size_t index : order) {
                same = same && feasible[i - 1].dimensionValues[index] == feasible[i].dimensionValues[index];
            }
            if (!same) {
                ++denseRank;
            }
        }
        RankedCandidate entry;
        entry.id = feasible[i].id;
        entry.rank = denseRank;
        entry.availability = core::Availability::Known;
        for (const std::size_t index : order) {
            entry.keyValues.push_back(feasible[i].dimensionValues[index]);
        }
        ranked.push_back(std::move(entry));
    }
    return ranked;
}

core::Result<std::vector<RankedCandidate>> rankWeightedTradeoff(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec)
{
    if (spec.dimensions.empty()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "weighted trade-off requires at least one dimension",
            "decisions.weighted-tradeoff");
    }
    if (!dimensionsAligned(candidates, spec)) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "candidate dimension values are not aligned with the comparison dimensions",
            "decisions.weighted-tradeoff");
    }

    double totalWeight = 0.0;
    for (const ComparisonDimension& dimension : spec.dimensions) {
        if (!dimension.weightProvided) {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                "numeric trade-off requires an explicit user weight for '" + dimension.id + "'",
                "decisions.weighted-tradeoff");
        }
        if (dimension.weight < 0.0) {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                "weight for '" + dimension.id + "' is negative; use higherIsBetter to reverse the direction",
                "decisions.weighted-tradeoff");
        }
        if (!(dimension.normalizationMax > dimension.normalizationMin)) {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                "normalization range for '" + dimension.id + "' must have max > min",
                "decisions.weighted-tradeoff");
        }
        totalWeight += dimension.weight;
    }
    if (!(totalWeight > 0.0)) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "at least one supplied weight must be positive",
            "decisions.weighted-tradeoff");
    }

    struct Scored {
        PlanCandidate candidate;
        double score{0.0};
        std::vector<double> normalized;
    };

    std::vector<Scored> scored;
    for (const PlanCandidate& candidate : candidates) {
        if (!satisfiesProtected(candidate, spec)) {
            continue;
        }
        Scored entry;
        entry.candidate = candidate;
        double weighted = 0.0;
        for (std::size_t d = 0; d < spec.dimensions.size(); ++d) {
            const ComparisonDimension& dimension = spec.dimensions[d];
            double normalized = (candidate.dimensionValues[d] - dimension.normalizationMin)
                / (dimension.normalizationMax - dimension.normalizationMin);
            if (!dimension.higherIsBetter) {
                normalized = 1.0 - normalized;
            }
            entry.normalized.push_back(normalized);
            weighted += dimension.weight * normalized;
        }
        entry.score = weighted / totalWeight;
        scored.push_back(std::move(entry));
    }

    std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return a.candidate.id < b.candidate.id;
    });

    std::vector<RankedCandidate> ranked;
    ranked.reserve(scored.size());
    std::size_t denseRank = 0;
    for (std::size_t i = 0; i < scored.size(); ++i) {
        if (i > 0 && scored[i - 1].score != scored[i].score) {
            ++denseRank;
        }
        RankedCandidate entry;
        entry.id = scored[i].candidate.id;
        entry.rank = denseRank;
        entry.score = scored[i].score;
        entry.keyValues = scored[i].normalized;
        entry.availability = core::Availability::Known;
        ranked.push_back(std::move(entry));
    }
    return ranked;
}

std::vector<std::string> paretoFrontier(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec)
{
    std::vector<std::string> frontier;
    if (!dimensionsAligned(candidates, spec)) {
        return frontier;
    }

    std::vector<const PlanCandidate*> feasible;
    for (const PlanCandidate& candidate : candidates) {
        if (satisfiesProtected(candidate, spec)) {
            feasible.push_back(&candidate);
        }
    }

    for (std::size_t i = 0; i < feasible.size(); ++i) {
        bool dominated = false;
        for (std::size_t j = 0; j < feasible.size() && !dominated; ++j) {
            if (i != j && dominates(*feasible[j], *feasible[i], spec)) {
                dominated = true;
            }
        }
        if (!dominated) {
            frontier.push_back(feasible[i]->id);
        }
    }
    return frontier;
}

core::Result<std::vector<RankedCandidate>> optimizeWithinDomain(
    const std::vector<PlanCandidate>& candidates,
    const ComparisonSpec& spec,
    const std::function<std::optional<double>(const PlanCandidate&)>& domainComparator)
{
    if (!domainComparator) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "domain optimization requires a domain comparator",
            "decisions.domain-optimization");
    }
    if (!dimensionsAligned(candidates, spec)) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "candidate dimension values are not aligned with the comparison dimensions",
            "decisions.domain-optimization");
    }

    struct Scored {
        PlanCandidate candidate;
        double score{0.0};
    };
    std::vector<Scored> scored;
    std::vector<PlanCandidate> unscored;
    for (const PlanCandidate& candidate : candidates) {
        if (!satisfiesProtected(candidate, spec)) {
            continue;
        }
        if (const std::optional<double> score = domainComparator(candidate)) {
            scored.push_back(Scored{candidate, *score});
        } else {
            unscored.push_back(candidate);
        }
    }

    std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return a.candidate.id < b.candidate.id;
    });

    std::vector<RankedCandidate> ranked;
    ranked.reserve(scored.size() + unscored.size());
    std::size_t denseRank = 0;
    for (std::size_t i = 0; i < scored.size(); ++i) {
        if (i > 0 && scored[i - 1].score != scored[i].score) {
            ++denseRank;
        }
        RankedCandidate entry;
        entry.id = scored[i].candidate.id;
        entry.rank = denseRank;
        entry.score = scored[i].score;
        entry.availability = core::Availability::Known;
        ranked.push_back(std::move(entry));
    }
    for (std::size_t i = 0; i < unscored.size(); ++i) {
        RankedCandidate entry;
        entry.id = unscored[i].id;
        entry.rank = scored.size() + i;
        entry.availability = core::Availability::Unknown;
        ranked.push_back(std::move(entry));
    }
    return ranked;
}

} // namespace equilorien::decisions
