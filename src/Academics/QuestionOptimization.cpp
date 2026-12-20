#include "Academics/QuestionOptimization.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::academics {
namespace {

// Exact subset search is exponential; above this many open components the
// greedy fallback is used and the result says so.
// shortcut: 16 components, upgrade to branch-and-bound if larger sets matter.
constexpr std::size_t kExactSearchLimit = 16;
constexpr std::size_t kMaxAlternatives = 5;

struct WorkItem {
    const AssessmentComponent* component{nullptr};
    std::int64_t fullSeconds{0};
    std::int64_t verifySeconds{0};
    double pointsIfComplete{0.0};
    double learningIfComplete{0.0};
    bool required{false};
    bool partiallyCompletable{false};
};

core::Error invalid(std::string message, std::string context = {})
{
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(message), std::move(context));
}

bool cycleVisit(const std::map<QuestionId, std::vector<QuestionId>>& edges, const QuestionId& node,
                std::map<QuestionId, int>& color)
{
    color[node] = 1;
    const auto it = edges.find(node);
    if (it != edges.end()) {
        for (const QuestionId& next : it->second) {
            if (color[next] == 1) {
                return true;
            }
            if (color[next] == 0 && cycleVisit(edges, next, color)) {
                return true;
            }
        }
    }
    color[node] = 2;
    return false;
}

bool hasDependencyCycle(const std::map<QuestionId, std::vector<QuestionId>>& edges)
{
    std::map<QuestionId, int> color;
    for (const auto& [node, unused] : edges) {
        (void)unused;
        if (color[node] == 0 && cycleVisit(edges, node, color)) {
            return true;
        }
    }
    return false;
}

std::vector<QuestionId> missingRequired(const std::vector<WorkItem>& items, std::uint64_t mask)
{
    std::vector<QuestionId> missing;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].required && ((mask >> i) & 1U) == 0U) {
            missing.push_back(items[i].component->id);
        }
    }
    return missing;
}

struct Candidate {
    std::uint64_t mask{0};
    std::size_t partialIndex{0};
    double partialFraction{0.0};
    std::int64_t seconds{0};
    double points{0.0};
    double learning{0.0};
};

QuestionOptimizationAlternative makeAlternative(const Candidate& candidate, const std::vector<WorkItem>& items)
{
    QuestionOptimizationAlternative alternative;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (((candidate.mask >> i) & 1U) == 0U) {
            continue;
        }
        ComponentSelection selection;
        selection.id = items[i].component->id;
        selection.plannedFraction = 1.0;
        selection.time = core::Duration::fromSeconds(items[i].fullSeconds + items[i].verifySeconds);
        selection.expectedPoints = items[i].pointsIfComplete;
        selection.learningValue = items[i].learningIfComplete;
        selection.completesComponent = true;
        selection.fulfillsRequirement = items[i].required;
        alternative.selections.push_back(std::move(selection));
    }
    if (candidate.partialIndex < items.size() && candidate.partialFraction > 0.0) {
        const WorkItem& item = items[candidate.partialIndex];
        ComponentSelection selection;
        selection.id = item.component->id;
        selection.plannedFraction = candidate.partialFraction;
        selection.time = core::Duration::fromSeconds(
            static_cast<std::int64_t>(static_cast<double>(item.fullSeconds) * candidate.partialFraction));
        selection.expectedPoints = item.pointsIfComplete * candidate.partialFraction;
        selection.learningValue = item.learningIfComplete * candidate.partialFraction;
        selection.completesComponent = false;
        selection.fulfillsRequirement = false;
        alternative.selections.push_back(std::move(selection));
    }
    alternative.timeUsed = core::Duration::fromSeconds(candidate.seconds);
    alternative.expectedPoints = candidate.points;
    alternative.learningValue = candidate.learning;
    alternative.requiredLeftUndone = missingRequired(items, candidate.mask);
    alternative.submissionReady = alternative.requiredLeftUndone.empty();
    alternative.autoSubmits = false;
    alternative.rationale = alternative.submissionReady
        ? "all required components complete; submission is ready but is never performed automatically"
        : std::to_string(alternative.requiredLeftUndone.size()) + " required component(s) left undone";
    if (candidate.partialFraction > 0.0) {
        alternative.rationale += "; includes partial completion, which does not satisfy a requirement";
    }
    return alternative;
}

bool betterValue(const QuestionOptimizationAlternative& a, const QuestionOptimizationAlternative& b)
{
    if (a.expectedPoints != b.expectedPoints) {
        return a.expectedPoints > b.expectedPoints;
    }
    if (a.learningValue != b.learningValue) {
        return a.learningValue > b.learningValue;
    }
    if (a.timeUsed != b.timeUsed) {
        return a.timeUsed < b.timeUsed;
    }
    return a.selections.size() < b.selections.size();
}

void appendDistinct(std::vector<QuestionOptimizationAlternative>& target,
                    QuestionOptimizationAlternative candidate)
{
    for (const QuestionOptimizationAlternative& existing : target) {
        if (existing.selections.size() != candidate.selections.size()) {
            continue;
        }
        bool same = true;
        for (std::size_t i = 0; i < existing.selections.size(); ++i) {
            if (existing.selections[i].id != candidate.selections[i].id
                || existing.selections[i].plannedFraction != candidate.selections[i].plannedFraction) {
                same = false;
                break;
            }
        }
        if (same) {
            return;
        }
    }
    target.push_back(std::move(candidate));
}

struct SearchContext {
    const std::vector<WorkItem>& items;
    const std::set<QuestionId>& completedIds;
    std::int64_t budgetSeconds{0};

    [[nodiscard]] bool dependencySatisfied(const QuestionId& dependency, std::uint64_t mask) const
    {
        if (completedIds.find(dependency) != completedIds.end()) {
            return true;
        }
        for (std::size_t j = 0; j < items.size(); ++j) {
            if (items[j].component->id == dependency && ((mask >> j) & 1U) != 0U) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool available(std::size_t index, std::uint64_t mask) const
    {
        for (const QuestionId& dependency : items[index].component->dependsOn) {
            if (!dependencySatisfied(dependency, mask)) {
                return false;
            }
        }
        return true;
    }
};

QuestionOptimizationAlternative greedyAlternative(const SearchContext& context)
{
    std::uint64_t mask = 0;
    std::int64_t used = 0;
    double points = 0.0;
    double learning = 0.0;

    for (;;) {
        std::size_t best = context.items.size();
        double bestDensity = -1.0;
        for (std::size_t i = 0; i < context.items.size(); ++i) {
            if (((mask >> i) & 1U) != 0U || !context.available(i, mask)) {
                continue;
            }
            const std::int64_t cost = context.items[i].fullSeconds + context.items[i].verifySeconds;
            if (used + cost > context.budgetSeconds) {
                continue;
            }
            const double density = cost > 0
                ? (context.items[i].pointsIfComplete + context.items[i].learningIfComplete)
                    / static_cast<double>(cost)
                : context.items[i].pointsIfComplete + context.items[i].learningIfComplete;
            if (density > bestDensity) {
                bestDensity = density;
                best = i;
            }
        }
        if (best == context.items.size()) {
            break;
        }
        mask |= (1ULL << best);
        used += context.items[best].fullSeconds + context.items[best].verifySeconds;
        points += context.items[best].pointsIfComplete;
        learning += context.items[best].learningIfComplete;
    }

    Candidate candidate{mask, context.items.size(), 0.0, used, points, learning};
    std::int64_t leftover = context.budgetSeconds - used;
    double bestDensity = -1.0;
    for (std::size_t i = 0; i < context.items.size(); ++i) {
        if (!context.items[i].partiallyCompletable || context.items[i].fullSeconds <= 0
            || !context.available(i, mask)) {
            continue;
        }
        const double density = (context.items[i].pointsIfComplete + context.items[i].learningIfComplete)
            / static_cast<double>(context.items[i].fullSeconds);
        if (density > bestDensity && leftover > 0) {
            bestDensity = density;
            candidate.partialIndex = i;
            candidate.partialFraction = std::min(
                1.0, static_cast<double>(leftover) / static_cast<double>(context.items[i].fullSeconds));
        }
    }
    if (candidate.partialFraction >= 1.0) {
        candidate.partialFraction = 0.0;
        candidate.partialIndex = context.items.size();
    }
    if (candidate.partialFraction > 0.0) {
        const WorkItem& item = context.items[candidate.partialIndex];
        candidate.seconds += static_cast<std::int64_t>(
            static_cast<double>(item.fullSeconds) * candidate.partialFraction);
        candidate.points += item.pointsIfComplete * candidate.partialFraction;
        candidate.learning += item.learningIfComplete * candidate.partialFraction;
    }
    return makeAlternative(candidate, context.items);
}

} // namespace

core::Result<QuestionOptimizationResult> optimizeQuestionWork(const QuestionOptimizationRequest& request)
{
    if (request.timeBudget.isNegative()) {
        return invalid("time budget must not be negative");
    }

    std::map<QuestionId, const AssessmentComponent*> byId;
    std::map<QuestionId, std::vector<QuestionId>> edges;
    for (const AssessmentComponent& component : request.components) {
        if (component.id.empty()) {
            return invalid("assessment component id must be set");
        }
        if (!byId.emplace(component.id, &component).second) {
            return invalid("duplicate assessment component id", component.id.value());
        }
        if (!(component.points >= 0.0) || !std::isfinite(component.points)) {
            return invalid("points must be a finite non-negative number", component.id.value());
        }
        if (component.estimatedTime.isNegative() || component.verificationEffort.isNegative()) {
            return invalid("durations must not be negative", component.id.value());
        }
        if (!std::isfinite(component.learningValue)) {
            return invalid("learning value must be finite", component.id.value());
        }
        if (component.successLikelihood
            && !(*component.successLikelihood >= 0.0 && *component.successLikelihood <= 1.0)) {
            return invalid("success likelihood must be in [0, 1]", component.id.value());
        }
        edges[component.id] = component.dependsOn;
    }
    for (const auto& [id, component] : byId) {
        (void)component;
        for (const QuestionId& dependency : edges[id]) {
            if (dependency == id) {
                return invalid("a component cannot depend on itself", id.value());
            }
            if (byId.find(dependency) == byId.end()) {
                return invalid("unknown dependency", dependency.value());
            }
        }
    }
    if (hasDependencyCycle(edges)) {
        return invalid("component dependencies contain a cycle");
    }

    std::map<QuestionId, ComponentProgress> progressById;
    for (const ComponentProgress& entry : request.progress) {
        if (byId.find(entry.id) == byId.end()) {
            return invalid("progress for unknown component", entry.id.value());
        }
        // Written as a positive range check so that NaN is rejected too.
        if (!(entry.completedFraction >= 0.0 && entry.completedFraction <= 1.0)) {
            return invalid("completed fraction must be in [0, 1]", entry.id.value());
        }
        progressById[entry.id] = entry;
    }

    std::vector<WorkItem> items;
    std::set<QuestionId> completedIds;
    for (const AssessmentComponent& component : request.components) {
        const auto progress = progressById.find(component.id);
        double done = 0.0;
        if (progress != progressById.end()) {
            done = progress->second.state == ComponentState::Done
                ? 1.0
                : progress->second.completedFraction;
        }
        if (done >= 1.0) {
            completedIds.insert(component.id);
            continue;
        }
        const double remaining = 1.0 - done;
        const double likelihood = component.successLikelihood.value_or(1.0);
        WorkItem item;
        item.component = &component;
        item.fullSeconds = static_cast<std::int64_t>(component.estimatedTime.seconds() * remaining);
        item.verifySeconds = component.verificationEffort.seconds();
        item.pointsIfComplete = component.points * remaining * likelihood;
        item.learningIfComplete = component.learningValue * remaining;
        item.required = component.requiredForSubmission;
        item.partiallyCompletable = component.partiallyCompletable;
        items.push_back(item);
    }

    QuestionOptimizationResult result;
    const SearchContext context{items, completedIds, request.timeBudget.seconds()};

    // A required component whose dependency closure cannot fit in the budget is
    // an unavoidable gap; it is reported even when nothing is selected.
    auto dependencyClosureSeconds = [&](std::size_t index) {
        std::set<std::size_t> closure;
        std::vector<std::size_t> stack{index};
        while (!stack.empty()) {
            const std::size_t current = stack.back();
            stack.pop_back();
            if (!closure.insert(current).second) {
                continue;
            }
            for (const QuestionId& dependency : items[current].component->dependsOn) {
                if (completedIds.find(dependency) != completedIds.end()) {
                    continue;
                }
                for (std::size_t j = 0; j < items.size(); ++j) {
                    if (items[j].component->id == dependency) {
                        stack.push_back(j);
                    }
                }
            }
        }
        std::int64_t total = 0;
        for (const std::size_t member : closure) {
            total += items[member].fullSeconds + items[member].verifySeconds;
        }
        return total;
    };

    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].required && dependencyClosureSeconds(i) > context.budgetSeconds) {
            result.unavoidableGaps.push_back(items[i].component->id);
        }
    }

    if (items.size() > kExactSearchLimit) {
        result.exactSearch = false;
        QuestionOptimizationAlternative greedy = greedyAlternative(context);
        result.anyFeasible = !greedy.selections.empty();
        appendDistinct(result.alternatives, std::move(greedy));
        return result;
    }

    result.exactSearch = true;
    const std::size_t count = items.size();
    const std::uint64_t total = 1ULL << count;
    std::vector<std::int64_t> time(total, 0);
    std::vector<double> points(total, 0.0);
    std::vector<double> learning(total, 0.0);
    std::vector<char> valid(total, 0);
    valid[0] = 1;

    // A subset is feasible when every member's dependencies are also in it.
    // The check uses the whole mask, because a dependency may be added after
    // the member that needs it in bit order.
    auto closed = [&](std::uint64_t mask) {
        for (std::size_t i = 0; i < count; ++i) {
            if (((mask >> i) & 1U) == 0U) {
                continue;
            }
            for (const QuestionId& dependency : items[i].component->dependsOn) {
                if (!context.dependencySatisfied(dependency, mask)) {
                    return false;
                }
            }
        }
        return true;
    };

    for (std::uint64_t mask = 1; mask < total; ++mask) {
        const std::uint64_t lowBit = mask & (~mask + 1ULL);
        const std::size_t index = static_cast<std::size_t>(std::countr_zero(lowBit));
        const std::uint64_t rest = mask ^ lowBit;
        time[mask] = time[rest] + items[index].fullSeconds + items[index].verifySeconds;
        points[mask] = points[rest] + items[index].pointsIfComplete;
        learning[mask] = learning[rest] + items[index].learningIfComplete;
        valid[mask] = time[mask] <= context.budgetSeconds && closed(mask) ? 1 : 0;
    }

    std::optional<Candidate> bestValue;
    std::optional<Candidate> bestReady;
    std::optional<Candidate> cheapestReady;
    std::optional<Candidate> bestPartial;

    for (std::uint64_t mask = 0; mask < total; ++mask) {
        if (!valid[mask]) {
            continue;
        }
        const std::int64_t leftover = context.budgetSeconds - time[mask];
        Candidate candidate{mask, items.size(), 0.0, time[mask], points[mask], learning[mask]};
        if (mask != 0) {
            result.anyFeasible = true;
        }

        if (request.includePartialCompletion && leftover > 0) {
            double bestDensity = -1.0;
            for (std::size_t i = 0; i < count; ++i) {
                if (((mask >> i) & 1U) != 0U || !items[i].partiallyCompletable
                    || items[i].fullSeconds <= 0 || !context.available(i, mask)) {
                    continue;
                }
                const double density = (items[i].pointsIfComplete + items[i].learningIfComplete)
                    / static_cast<double>(items[i].fullSeconds);
                if (density > bestDensity) {
                    bestDensity = density;
                    candidate.partialIndex = i;
                    candidate.partialFraction = std::min(
                        1.0, static_cast<double>(leftover) / static_cast<double>(items[i].fullSeconds));
                }
            }
            if (candidate.partialFraction >= 1.0) {
                candidate.partialFraction = 0.0;
                candidate.partialIndex = items.size();
            }
            if (candidate.partialFraction > 0.0) {
                const WorkItem& item = items[candidate.partialIndex];
                candidate.seconds += static_cast<std::int64_t>(
                    static_cast<double>(item.fullSeconds) * candidate.partialFraction);
                candidate.points += item.pointsIfComplete * candidate.partialFraction;
                candidate.learning += item.learningIfComplete * candidate.partialFraction;
            }
        }

        const bool ready = missingRequired(items, mask).empty();
        if (!bestValue || betterValue(makeAlternative(candidate, items),
                                      makeAlternative(*bestValue, items))) {
            bestValue = candidate;
        }
        if (ready) {
            if (!bestReady || betterValue(makeAlternative(candidate, items),
                                          makeAlternative(*bestReady, items))) {
                bestReady = candidate;
            }
            if (!cheapestReady || candidate.seconds < cheapestReady->seconds) {
                cheapestReady = candidate;
            }
        }
        if (candidate.partialFraction > 0.0 && (!bestPartial || candidate.points > bestPartial->points)) {
            bestPartial = candidate;
        }
    }

    if (bestValue) {
        appendDistinct(result.alternatives, makeAlternative(*bestValue, items));
    }
    if (bestReady) {
        appendDistinct(result.alternatives, makeAlternative(*bestReady, items));
    }
    if (cheapestReady) {
        appendDistinct(result.alternatives, makeAlternative(*cheapestReady, items));
    }
    if (bestPartial) {
        appendDistinct(result.alternatives, makeAlternative(*bestPartial, items));
    }
    if (result.alternatives.empty()) {
        appendDistinct(result.alternatives, makeAlternative(Candidate{}, items));
    }

    std::sort(result.alternatives.begin(), result.alternatives.end(), betterValue);
    if (result.alternatives.size() > kMaxAlternatives) {
        result.alternatives.resize(kMaxAlternatives);
    }
    return result;
}

} // namespace equilorien::academics
