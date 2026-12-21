#include "Scenarios/Dependencies.h"

#include <algorithm>
#include <deque>
#include <map>
#include <set>

namespace equilorien::scenarios {

namespace {

bool sameEntity(const EntityRef& left, const EntityRef& right)
{
    return left.kind == right.kind && left.id == right.id;
}

struct PathEntry {
    EntityRef entity;
    std::vector<std::string> relationships;
    bool inferred{false};
};

std::string entityLabel(const EntityRef& entity)
{
    return entity.kind + " " + entity.id;
}

std::string joinPath(const std::vector<std::string>& path)
{
    std::string joined;
    for (const std::string& step : path) {
        if (!joined.empty()) {
            joined += " -> ";
        }
        joined += step;
    }
    return joined;
}

} // namespace

void EntityDependencyGraph::addEntity(EntityRef entity)
{
    if (!contains(entity)) {
        entities_.push_back(std::move(entity));
    }
}

void EntityDependencyGraph::addEdge(DomainEdge edge)
{
    addEntity(edge.from);
    addEntity(edge.to);
    edges_.push_back(std::move(edge));
}

std::vector<DomainEdge> EntityDependencyGraph::outgoing(const EntityRef& entity) const
{
    std::vector<DomainEdge> result;
    for (const DomainEdge& edge : edges_) {
        if (sameEntity(edge.from, entity)) {
            result.push_back(edge);
        }
    }
    return result;
}

bool EntityDependencyGraph::contains(const EntityRef& entity) const
{
    return std::any_of(entities_.begin(), entities_.end(),
                       [&entity](const EntityRef& candidate) { return sameEntity(candidate, entity); });
}

const char* toString(EffectKind kind) noexcept
{
    switch (kind) {
    case EffectKind::Direct: return "direct change";
    case EffectKind::Propagated: return "propagated consequence";
    case EffectKind::Inferred: return "inferred effect";
    case EffectKind::Unavailable: return "unavailable information";
    }
    return "unknown";
}

std::vector<ScenarioEffect> analyzeScenarioEffects(const Scenario& scenario, const BaselineSnapshot& baseline,
                                                   const EntityDependencyGraph& graph)
{
    std::vector<ScenarioEffect> effects;

    std::set<std::string> baselineEntities;
    for (const auto& [key, value] : baseline.entries()) {
        baselineEntities.insert(key.entity.kind + "\x1f" + key.entity.id);
    }
    const auto inBaseline = [&baselineEntities](const EntityRef& entity) {
        return baselineEntities.count(entity.kind + "\x1f" + entity.id) > 0;
    };

    std::set<std::string> directlyChanged;
    for (const ScenarioChange& change : scenario.changes()) {
        ScenarioEffect effect;
        effect.entity = change.entity;
        effect.kind = EffectKind::Direct;
        effect.field = change.field;
        effect.oldValue = change.oldValue;
        effect.newValue = change.newValue;
        effect.causalPath = {change.field};
        effect.explanation = "The scenario explicitly changes " + change.field + " of " + entityLabel(change.entity) +
                             " from " + change.oldValue.describe() + " to " + change.newValue.describe() + ".";
        effects.push_back(std::move(effect));
        directlyChanged.insert(change.entity.kind + "\x1f" + change.entity.id);
    }

    // Breadth-first traversal of the real domain edges. The first path that
    // reaches an entity is the shortest one and is kept.
    std::map<std::string, PathEntry> reached;
    std::deque<PathEntry> queue;
    for (const ScenarioChange& change : scenario.changes()) {
        queue.push_back(PathEntry{change.entity, {}, false});
    }
    int guard = 0;
    while (!queue.empty() && guard < 10000) {
        ++guard;
        PathEntry current = queue.front();
        queue.pop_front();
        for (const DomainEdge& edge : graph.outgoing(current.entity)) {
            PathEntry next;
            next.entity = edge.to;
            next.relationships = current.relationships;
            next.relationships.push_back(edge.relationship);
            next.inferred = current.inferred || edge.inferred;
            const std::string key = next.entity.kind + "\x1f" + next.entity.id;
            if (reached.count(key) > 0) {
                continue;
            }
            reached[key] = next;
            if (next.relationships.size() < 4) {
                queue.push_back(next);
            }
        }
    }

    for (const auto& [key, path] : reached) {
        if (directlyChanged.count(key) > 0) {
            continue;
        }
        ScenarioEffect effect;
        effect.entity = path.entity;
        effect.causalPath = path.relationships;
        if (!inBaseline(path.entity)) {
            effect.kind = EffectKind::Unavailable;
            effect.explanation = entityLabel(path.entity) + " is referenced through " + joinPath(path.relationships) +
                                 " but is not present in the baseline, so its effect cannot be computed.";
            effects.push_back(std::move(effect));
            continue;
        }
        effect.kind = path.inferred ? EffectKind::Inferred : EffectKind::Propagated;
        effect.explanation = entityLabel(path.entity) + " is affected through " + joinPath(path.relationships) +
                             "; its stored values are derived from the changed entity and must be re-evaluated" +
                             (path.inferred ? " (soft relationship, not a hard dependency)." : ".");
        effects.push_back(std::move(effect));
    }

    return effects;
}

} // namespace equilorien::scenarios
