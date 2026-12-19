#include "Academics/Grading.h"

#include "Academics/Formula.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::academics {
namespace {

core::Error gradingError(core::ErrorCode code, std::string message)
{
    return core::makeError(code, std::move(message), "grading");
}

// One entry as it participates in one scenario. percent is in 0..100 (extra
// credit can push the aggregate above 100, not a single percent).
struct ScenarioEntry {
    std::size_t sourceIndex{0};
    double percent{0.0};
    double maxScore{100.0};
    double weight{1.0};
    std::vector<std::string> categoryPath;
    std::string standard;
    AssessmentClassification classification{AssessmentClassification::Major};
    bool extraCredit{false};
};

struct Counts {
    std::size_t graded{0};
    std::size_t ungraded{0};
    std::size_t missing{0};
    std::size_t exempt{0};
    std::size_t notYetDue{0};
    std::size_t projected{0};
};

struct Resolution {
    std::vector<ScenarioEntry> current;
    std::vector<std::size_t> pending;
    Counts counts;
};

std::optional<double> effectivePercent(const GradeEntry& entry)
{
    if (!(entry.maxScore > 0.0)) {
        return std::nullopt;
    }
    double percent = entry.score / entry.maxScore * 100.0;
    if (entry.replacedPercent.has_value()) {
        percent = *entry.replacedPercent;
    }
    if (entry.capPercent.has_value()) {
        percent = std::min(percent, *entry.capPercent);
    }
    return percent;
}

ScenarioEntry scenarioEntry(const GradeEntry& entry, double percent)
{
    ScenarioEntry result;
    result.sourceIndex = 0;
    result.percent = percent;
    result.maxScore = entry.maxScore;
    result.weight = entry.weight.value();
    result.categoryPath = entry.categoryPath;
    result.standard = entry.standard;
    result.classification = entry.classification;
    result.extraCredit = entry.extraCredit;
    return result;
}

bool inSubtree(const std::vector<std::string>& path, const std::vector<std::string>& subtree)
{
    if (path.size() < subtree.size()) {
        return false;
    }
    for (std::size_t i = 0; i < subtree.size(); ++i) {
        if (path[i] != subtree[i]) {
            return false;
        }
    }
    return true;
}

const CategoryNode* findNode(const std::vector<CategoryNode>& nodes, const std::vector<std::string>& path)
{
    const std::vector<CategoryNode>* level = &nodes;
    const CategoryNode* current = nullptr;
    for (const std::string& name : path) {
        current = nullptr;
        for (const CategoryNode& node : *level) {
            if (node.name == name) {
                current = &node;
                break;
            }
        }
        if (current == nullptr) {
            return nullptr;
        }
        level = &current->children;
    }
    return current;
}

bool hasAnyEntry(const std::vector<std::string>& path, const std::vector<ScenarioEntry>& entries)
{
    for (const ScenarioEntry& entry : entries) {
        if (inSubtree(entry.categoryPath, path) || entry.categoryPath == path) {
            return true;
        }
    }
    return false;
}

double leafAggregationWeight(const GradingPolicy& policy, const ScenarioEntry& entry)
{
    switch (policy.entryAggregation) {
    case EntryAggregation::EqualWeight: return 1.0;
    case EntryAggregation::TotalPoints: return std::max(0.0, entry.maxScore);
    case EntryAggregation::WeightedByEntryWeight: return std::max(0.0, entry.weight);
    }
    return 1.0;
}

std::vector<bool> computeDrops(const GradingPolicy& policy, const std::vector<ScenarioEntry>& entries)
{
    std::vector<bool> dropped(entries.size(), false);

    auto dropLowest = [&dropped, &entries](int count, const std::function<bool(const ScenarioEntry&)>& belongs) {
        for (int k = 0; k < count; ++k) {
            // Never drop the last remaining score: a drop rule removes the
            // worst of several attempts, not the only one.
            int eligible = 0;
            std::optional<std::size_t> worst;
            for (std::size_t i = 0; i < entries.size(); ++i) {
                if (dropped[i] || entries[i].extraCredit || !belongs(entries[i])) {
                    continue;
                }
                ++eligible;
                if (!worst.has_value() || entries[i].percent < entries[*worst].percent) {
                    worst = i;
                }
            }
            if (eligible <= 1 || !worst.has_value()) {
                break;
            }
            dropped[*worst] = true;
        }
    };

    if (policy.dropLowestGlobal.has_value() && *policy.dropLowestGlobal > 0) {
        dropLowest(*policy.dropLowestGlobal, [](const ScenarioEntry&) { return true; });
    }

    if (!policy.categories.empty()) {
        std::function<void(const std::vector<CategoryNode>&, const std::vector<std::string>&)> visit =
            [&](const std::vector<CategoryNode>& nodes, const std::vector<std::string>& parentPath) {
                for (const CategoryNode& node : nodes) {
                    std::vector<std::string> path = parentPath;
                    path.push_back(node.name);
                    if (node.dropLowest.has_value() && *node.dropLowest > 0) {
                        dropLowest(*node.dropLowest, [&path](const ScenarioEntry& entry) {
                            return inSubtree(entry.categoryPath, path);
                        });
                    }
                    visit(node.children, path);
                }
            };
        visit(policy.categories, {});
    }
    return dropped;
}

struct WeightedComponent {
    double weight{0.0};
    double percent{0.0};
};

void assignLeaf(const std::vector<ScenarioEntry>& entries, const std::vector<bool>& dropped,
                const std::function<bool(const ScenarioEntry&)>& belongs, double baseShare, double allShare,
                const std::function<double(const ScenarioEntry&)>& baseWeight,
                std::vector<WeightedComponent>& out)
{
    std::vector<std::size_t> members;
    double baseSum = 0.0;
    double allSum = 0.0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (dropped[i] || !belongs(entries[i])) {
            continue;
        }
        members.push_back(i);
        const double w = std::max(0.0, baseWeight(entries[i]));
        allSum += w;
        if (!entries[i].extraCredit) {
            baseSum += w;
        }
    }
    if (members.empty()) {
        return;
    }
    if (baseSum <= 0.0 && allSum <= 0.0) {
        // Every member declares a zero weight: fall back to equal shares
        // instead of silently producing no grade at all.
        const double share = baseShare / static_cast<double>(members.size());
        for (const std::size_t i : members) {
            out.push_back(WeightedComponent{share, entries[i].percent});
        }
        return;
    }
    for (const std::size_t i : members) {
        const double w = std::max(0.0, baseWeight(entries[i]));
        double weight = 0.0;
        if (baseSum > 0.0) {
            weight = baseShare * w / baseSum;
        } else if (allSum > 0.0) {
            weight = allShare * w / allSum;
        }
        if (weight > 0.0) {
            out.push_back(WeightedComponent{weight, entries[i].percent});
        }
    }
}

struct CategoryContext {
    const GradingPolicy& policy;
    const std::vector<ScenarioEntry>& entries;
    const std::vector<bool>& dropped;
    std::optional<double> averageFallback;
    std::optional<double> expectedFallback;
    std::vector<WeightedComponent>& out;
};

void assignCategory(const CategoryNode& node, const std::vector<std::string>& path, double baseShare,
                    double allShare, CategoryContext& context)
{
    auto inBranch = [&path](const ScenarioEntry& entry) { return inSubtree(entry.categoryPath, path); };

    if (node.children.empty()) {
        assignLeaf(context.entries, context.dropped, inBranch, baseShare, allShare,
                   [&context](const ScenarioEntry& entry) {
                       return leafAggregationWeight(context.policy, entry);
                   },
                   context.out);
        return;
    }

    double baseChildSum = 0.0;
    double allChildSum = 0.0;
    std::vector<std::pair<const CategoryNode*, bool>> children;
    children.reserve(node.children.size());
    for (const CategoryNode& child : node.children) {
        std::vector<std::string> childPath = path;
        childPath.push_back(child.name);
        const bool populated = hasAnyEntry(childPath, context.entries);
        const bool counted = populated || context.policy.unpopulatedPolicy != UnpopulatedCategoryPolicy::Ignore;
        const double weight = std::max(0.0, child.weight.value());
        if (populated) {
            allChildSum += weight;
        }
        if (counted) {
            baseChildSum += weight;
        }
        children.emplace_back(&child, populated);
    }
    if (baseChildSum <= 0.0) {
        baseChildSum = allChildSum;
    }
    if (allChildSum <= 0.0) {
        allChildSum = baseChildSum;
    }
    if (baseChildSum <= 0.0) {
        return;
    }

    for (const auto& [child, populated] : children) {
        const double weight = std::max(0.0, child->weight.value());
        std::vector<std::string> childPath = path;
        childPath.push_back(child->name);
        if (!populated) {
            double percent = 0.0;
            switch (context.policy.unpopulatedPolicy) {
            case UnpopulatedCategoryPolicy::Ignore:
                continue;
            case UnpopulatedCategoryPolicy::CountAsZero:
                percent = 0.0;
                break;
            case UnpopulatedCategoryPolicy::ProjectFromCourseAverage:
                if (!context.averageFallback.has_value()) {
                    continue;
                }
                percent = *context.averageFallback;
                break;
            case UnpopulatedCategoryPolicy::ProjectFromExpected:
                if (!context.expectedFallback.has_value()) {
                    continue;
                }
                percent = *context.expectedFallback;
                break;
            }
            context.out.push_back(WeightedComponent{baseShare * weight / baseChildSum, percent});
            continue;
        }
        const double childBase = baseShare * weight / baseChildSum;
        const double childAll = allChildSum > 0.0 ? allShare * weight / allChildSum : childBase;
        assignCategory(*child, childPath, childBase, childAll, context);
    }
}

void assignFlat(const std::vector<ScenarioEntry>& entries, const std::vector<bool>& dropped,
                const std::function<double(const ScenarioEntry&)>& baseWeight,
                std::vector<WeightedComponent>& out)
{
    assignLeaf(entries, dropped, [](const ScenarioEntry&) { return true; }, 1.0, 1.0, baseWeight, out);
}

bool isMajor(AssessmentClassification classification)
{
    return classification == AssessmentClassification::Major
        || classification == AssessmentClassification::Summative;
}

void assignMajorMinor(const GradingPolicy& policy, const std::vector<ScenarioEntry>& entries,
                      const std::vector<bool>& dropped, std::vector<WeightedComponent>& out)
{
    double baseGroupSum = 0.0;
    double allGroupSum = 0.0;
    for (const bool major : {true, false}) {
        const double groupWeight = major ? policy.majorWeight : policy.minorWeight;
        bool any = false;
        bool anyBase = false;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (dropped[i] || isMajor(entries[i].classification) != major) {
                continue;
            }
            any = true;
            if (!entries[i].extraCredit) {
                anyBase = true;
            }
        }
        if (any) {
            allGroupSum += std::max(0.0, groupWeight);
        }
        if (anyBase) {
            baseGroupSum += std::max(0.0, groupWeight);
        }
    }
    if (baseGroupSum <= 0.0) {
        baseGroupSum = allGroupSum;
    }
    if (allGroupSum <= 0.0) {
        allGroupSum = baseGroupSum;
    }
    for (const bool major : {true, false}) {
        const double groupWeight = std::max(0.0, major ? policy.majorWeight : policy.minorWeight);
        if (groupWeight <= 0.0) {
            continue;
        }
        const double baseShare = baseGroupSum > 0.0 ? groupWeight / baseGroupSum : 0.0;
        const double allShare = allGroupSum > 0.0 ? groupWeight / allGroupSum : baseShare;
        assignLeaf(entries, dropped,
                   [major](const ScenarioEntry& entry) { return isMajor(entry.classification) == major; },
                   baseShare, allShare, [](const ScenarioEntry& entry) { return entry.maxScore; }, out);
    }
}

void assignStandards(const StandardsBasedPolicy& standards, const std::vector<ScenarioEntry>& entries,
                     const std::vector<bool>& dropped, std::vector<WeightedComponent>& out)
{
    double baseStandardSum = 0.0;
    double allStandardSum = 0.0;
    for (const StandardDefinition& standard : standards.standards) {
        bool any = false;
        bool anyBase = false;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (dropped[i] || entries[i].standard != standard.name) {
                continue;
            }
            any = true;
            if (!entries[i].extraCredit) {
                anyBase = true;
            }
        }
        if (any) {
            allStandardSum += std::max(0.0, standard.weight.value());
        }
        if (anyBase) {
            baseStandardSum += std::max(0.0, standard.weight.value());
        }
    }
    if (baseStandardSum <= 0.0) {
        baseStandardSum = allStandardSum;
    }
    if (allStandardSum <= 0.0) {
        allStandardSum = baseStandardSum;
    }
    for (const StandardDefinition& standard : standards.standards) {
        const double standardWeight = std::max(0.0, standard.weight.value());
        if (standardWeight <= 0.0) {
            continue;
        }
        const double baseShare = baseStandardSum > 0.0 ? standardWeight / baseStandardSum : 0.0;
        const double allShare = allStandardSum > 0.0 ? standardWeight / allStandardSum : baseShare;
        assignLeaf(entries, dropped,
                   [&standard](const ScenarioEntry& entry) { return entry.standard == standard.name; },
                   baseShare, allShare, [](const ScenarioEntry&) { return 1.0; }, out);
    }
}

std::vector<WeightedComponent> assignWeights(const GradingPolicy& policy,
                                             const std::vector<ScenarioEntry>& entries,
                                             const std::vector<bool>& dropped,
                                             std::optional<double> averageFallback,
                                             std::optional<double> expectedFallback)
{
    std::vector<WeightedComponent> out;
    switch (policy.kind) {
    case GradingKind::TotalPoints:
        assignFlat(entries, dropped, [](const ScenarioEntry& entry) { return entry.maxScore; }, out);
        break;
    case GradingKind::EqualWeight:
        assignFlat(entries, dropped, [](const ScenarioEntry&) { return 1.0; }, out);
        break;
    case GradingKind::IndividuallyWeighted:
        assignFlat(entries, dropped, [](const ScenarioEntry& entry) { return entry.weight; }, out);
        break;
    case GradingKind::MajorMinor:
        assignMajorMinor(policy, entries, dropped, out);
        break;
    case GradingKind::StandardsBased:
        assignStandards(policy.standards, entries, dropped, out);
        break;
    case GradingKind::WeightedCategories:
    case GradingKind::CustomFormula: {
        CategoryNode root;
        root.name = "";
        root.weight = core::Weight(1.0);
        root.children = policy.categories;
        CategoryContext context{policy, entries, dropped, averageFallback, expectedFallback, out};
        assignCategory(root, {}, 1.0, 1.0, context);
        break;
    }
    }
    return out;
}

std::optional<double> aggregatePercent(const GradingPolicy& policy,
                                       const std::vector<ScenarioEntry>& entries,
                                       std::optional<double> averageFallback,
                                       std::optional<double> expectedFallback)
{
    if (entries.empty() && policy.categories.empty()) {
        return std::nullopt;
    }
    const std::vector<bool> dropped = computeDrops(policy, entries);

    if (policy.kind == GradingKind::CustomFormula) {
        std::map<std::string, double> variables;
        for (const FormulaComponent& component : policy.formulaComponents) {
            const CategoryNode* node = findNode(policy.categories, component.categoryPath);
            if (node == nullptr) {
                return std::nullopt;
            }
            std::vector<WeightedComponent> components;
            CategoryContext context{policy, entries, dropped, averageFallback, expectedFallback, components};
            assignCategory(*node, component.categoryPath, 1.0, 1.0, context);
            double value = 0.0;
            for (const WeightedComponent& part : components) {
                value += part.weight * part.percent;
            }
            variables[component.name] = value;
        }
        const core::Result<Formula> formula = Formula::parse(policy.formula);
        if (!formula) {
            return std::nullopt;
        }
        const core::Result<double> value = formula.value().evaluate(variables);
        if (!value) {
            return std::nullopt;
        }
        return value.value();
    }

    const std::vector<WeightedComponent> components =
        assignWeights(policy, entries, dropped, averageFallback, expectedFallback);
    if (components.empty()) {
        return std::nullopt;
    }
    double total = 0.0;
    for (const WeightedComponent& component : components) {
        total += component.weight * component.percent;
    }
    return total;
}

std::optional<double> aggregateWithFallback(const GradingPolicy& policy,
                                            const std::vector<ScenarioEntry>& entries,
                                            std::optional<double> expectedFallback)
{
    std::optional<double> value = aggregatePercent(policy, entries, std::nullopt, expectedFallback);
    if (policy.unpopulatedPolicy == UnpopulatedCategoryPolicy::ProjectFromCourseAverage
        && value.has_value()) {
        value = aggregatePercent(policy, entries, value, expectedFallback);
    }
    return value;
}

Resolution resolveCurrent(const CourseGradebook& book, std::optional<core::Instant> now)
{
    Resolution resolution;
    for (std::size_t i = 0; i < book.entries.size(); ++i) {
        const GradeEntry& entry = book.entries[i];
        switch (entry.status) {
        case ScoreStatus::Exempt:
            ++resolution.counts.exempt;
            break;
        case ScoreStatus::Graded: {
            const std::optional<double> percent = effectivePercent(entry);
            if (percent.has_value()) {
                ScenarioEntry scenario = scenarioEntry(entry, *percent);
                scenario.sourceIndex = i;
                resolution.current.push_back(std::move(scenario));
            }
            ++resolution.counts.graded;
            break;
        }
        case ScoreStatus::Missing: {
            ++resolution.counts.missing;
            switch (book.policy.missingPolicy) {
            case MissingPolicy::Exclude:
                break;
            case MissingPolicy::CountAsZero: {
                ScenarioEntry scenario = scenarioEntry(entry, 0.0);
                scenario.sourceIndex = i;
                resolution.current.push_back(std::move(scenario));
                break;
            }
            case MissingPolicy::Project:
                if (entry.expectedPercent.has_value()) {
                    ScenarioEntry scenario = scenarioEntry(entry, *entry.expectedPercent);
                    scenario.sourceIndex = i;
                    resolution.current.push_back(std::move(scenario));
                }
                break;
            }
            break;
        }
        case ScoreStatus::Ungraded:
        case ScoreStatus::NotYetDue:
        case ScoreStatus::Projected:
            if (entry.status == ScoreStatus::NotYetDue
                || (entry.dueAt.has_value() && now.has_value() && *now < *entry.dueAt)) {
                ++resolution.counts.notYetDue;
            } else {
                ++resolution.counts.ungraded;
            }
            resolution.pending.push_back(i);
            break;
        }
    }
    return resolution;
}

enum class ScenarioKind { Projected, Expected, Potential, Maximum };

std::optional<double> scenarioPercent(const GradeEntry& entry, ScenarioKind kind, const GradingPolicy& policy,
                                      std::optional<double> currentAverage,
                                      std::optional<double> expectedAverage)
{
    switch (kind) {
    case ScenarioKind::Projected:
        if (entry.status == ScoreStatus::Projected) {
            return effectivePercent(entry);
        }
        if (entry.expectedPercent.has_value()) {
            return entry.expectedPercent;
        }
        switch (policy.ungradedPolicy) {
        case UngradedPolicy::Exclude: return std::nullopt;
        case UngradedPolicy::CountAsZero: return 0.0;
        case UngradedPolicy::ProjectFromAverage: return currentAverage;
        case UngradedPolicy::ProjectFromExpected: return expectedAverage;
        }
        return std::nullopt;
    case ScenarioKind::Expected:
        if (entry.expectedPercent.has_value()) {
            return entry.expectedPercent;
        }
        if (entry.status == ScoreStatus::Projected) {
            return effectivePercent(entry);
        }
        return std::nullopt;
    case ScenarioKind::Potential:
        return entry.ceilingPercent.value_or(100.0);
    case ScenarioKind::Maximum:
        return 100.0;
    }
    return std::nullopt;
}

struct ScenarioBuild {
    std::vector<ScenarioEntry> entries;
    bool complete{true};
    std::size_t projectedCount{0};
};

ScenarioBuild buildScenario(const Resolution& resolution, const CourseGradebook& book, ScenarioKind kind,
                            std::optional<double> currentAverage, std::optional<double> expectedAverage)
{
    ScenarioBuild build;
    build.entries = resolution.current;
    for (const std::size_t index : resolution.pending) {
        const GradeEntry& entry = book.entries[index];
        const std::optional<double> percent =
            scenarioPercent(entry, kind, book.policy, currentAverage, expectedAverage);
        if (!percent.has_value()) {
            if (kind == ScenarioKind::Expected) {
                build.complete = false;
            }
            continue;
        }
        ScenarioEntry scenario = scenarioEntry(entry, *percent);
        scenario.sourceIndex = index;
        build.entries.push_back(std::move(scenario));
        if (kind == ScenarioKind::Projected) {
            ++build.projectedCount;
        }
    }
    return build;
}

std::optional<double> meanExpectedPercent(const std::vector<GradeEntry>& entries,
                                          const std::vector<std::size_t>& pending)
{
    double sum = 0.0;
    std::size_t count = 0;
    for (const std::size_t index : pending) {
        if (entries[index].expectedPercent.has_value()) {
            sum += *entries[index].expectedPercent;
            ++count;
        }
    }
    if (count == 0) {
        return std::nullopt;
    }
    return sum / static_cast<double>(count);
}

struct CoreEvaluation {
    std::optional<double> current;
    std::optional<double> projected;
    std::optional<double> expected;
    std::optional<double> potential;
    std::optional<double> maximum;
    std::optional<RequiredScore> required;
    std::optional<StandardsGrade> standards;
    Counts counts;
};

core::Status validateBook(const CourseGradebook& book)
{
    const GradingPolicy& policy = book.policy;
    if (policy.dropLowestGlobal.has_value() && *policy.dropLowestGlobal < 0) {
        return gradingError(core::ErrorCode::InvalidArgument, "drop count must not be negative");
    }
    const bool usesCategories = policy.kind == GradingKind::WeightedCategories
        || policy.kind == GradingKind::CustomFormula;
    for (const GradeEntry& entry : book.entries) {
        if (!(entry.maxScore > 0.0)) {
            return gradingError(core::ErrorCode::InvalidArgument,
                                "assessment '" + entry.title + "' has a non-positive maximum score");
        }
        if (usesCategories) {
            if (entry.categoryPath.empty()) {
                return gradingError(core::ErrorCode::Validation,
                                    "assessment '" + entry.title + "' has no category path");
            }
            const CategoryNode* node = findNode(policy.categories, entry.categoryPath);
            if (node == nullptr) {
                return gradingError(core::ErrorCode::NotFound,
                                    "category path of '" + entry.title + "' does not exist");
            }
            if (!node->children.empty()) {
                return gradingError(core::ErrorCode::Validation,
                                    "assessment '" + entry.title + "' is attached to a non-leaf category");
            }
        }
    }
    std::function<core::Status(const std::vector<CategoryNode>&)> validateTree =
        [&](const std::vector<CategoryNode>& nodes) -> core::Status {
        std::vector<std::string> names;
        for (const CategoryNode& node : nodes) {
            if (node.name.empty()) {
                return gradingError(core::ErrorCode::InvalidArgument, "category name must not be empty");
            }
            if (std::find(names.begin(), names.end(), node.name) != names.end()) {
                return gradingError(core::ErrorCode::Conflict, "duplicate category '" + node.name + "'");
            }
            names.push_back(node.name);
            if (node.weight.value() < 0.0) {
                return gradingError(core::ErrorCode::InvalidArgument, "category weight must not be negative");
            }
            if (node.dropLowest.has_value() && *node.dropLowest < 0) {
                return gradingError(core::ErrorCode::InvalidArgument, "drop count must not be negative");
            }
            if (const core::Status status = validateTree(node.children); !status) {
                return status;
            }
        }
        return {};
    };
    if (const core::Status status = validateTree(policy.categories); !status) {
        return status;
    }

    if (policy.kind == GradingKind::StandardsBased) {
        if (policy.standards.standards.empty()) {
            return gradingError(core::ErrorCode::InvalidArgument, "standards-based grading has no standards");
        }
        for (const GradeEntry& entry : book.entries) {
            bool found = false;
            for (const StandardDefinition& standard : policy.standards.standards) {
                if (standard.name == entry.standard) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                return gradingError(core::ErrorCode::NotFound,
                                    "assessment '" + entry.title + "' references an unknown standard");
            }
        }
    }

    if (policy.kind == GradingKind::CustomFormula) {
        if (policy.formula.empty()) {
            return gradingError(core::ErrorCode::InvalidArgument, "custom formula grading requires a formula");
        }
        const core::Result<Formula> formula = Formula::parse(policy.formula);
        if (!formula) {
            return formula.error();
        }
        for (const FormulaComponent& component : policy.formulaComponents) {
            const CategoryNode* node = findNode(policy.categories, component.categoryPath);
            if (node == nullptr) {
                return gradingError(core::ErrorCode::NotFound,
                                    "formula component '" + component.name + "' references a missing category");
            }
        }
    }
    return {};
}

std::optional<double> gradeWithRemaining(const CourseGradebook& book, const Resolution& resolution,
                                         double remainingPercent, std::optional<double> expectedAverage)
{
    std::vector<ScenarioEntry> entries = resolution.current;
    for (const std::size_t index : resolution.pending) {
        const GradeEntry& entry = book.entries[index];
        ScenarioEntry scenario = scenarioEntry(entry, remainingPercent);
        scenario.sourceIndex = index;
        entries.push_back(std::move(scenario));
    }
    const std::optional<double> current = aggregateWithFallback(book.policy, resolution.current, expectedAverage);
    return aggregatePercent(book.policy, entries, current, expectedAverage);
}

std::optional<RequiredScore> computeRequiredScore(const CourseGradebook& book, const Resolution& resolution,
                                                  std::optional<double> expectedAverage)
{
    if (!book.targetPercent.has_value()) {
        return std::nullopt;
    }
    const double target = *book.targetPercent;
    const std::optional<double> atZero = gradeWithRemaining(book, resolution, 0.0, expectedAverage);
    if (!atZero.has_value()) {
        return RequiredScore{std::nullopt, false};
    }
    if (target <= *atZero) {
        return RequiredScore{0.0, true};
    }
    const std::optional<double> atHundred = gradeWithRemaining(book, resolution, 100.0, expectedAverage);
    if (!atHundred.has_value() || target > *atHundred) {
        return RequiredScore{std::nullopt, false};
    }
    double low = 0.0;
    double high = 100.0;
    for (int iteration = 0; iteration < 60; ++iteration) {
        const double middle = (low + high) / 2.0;
        const std::optional<double> value = gradeWithRemaining(book, resolution, middle, expectedAverage);
        if (!value.has_value() || *value < target) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return RequiredScore{high, true};
}

core::Result<CoreEvaluation> evaluateCore(const CourseGradebook& book, std::optional<core::Instant> now)
{
    if (const core::Status status = validateBook(book); !status) {
        return status.error();
    }
    const Resolution resolution = resolveCurrent(book, now);
    const std::optional<double> expectedAverage = meanExpectedPercent(book.entries, resolution.pending);

    CoreEvaluation evaluation;
    evaluation.counts = resolution.counts;

    evaluation.current = aggregateWithFallback(book.policy, resolution.current, expectedAverage);

    const ScenarioBuild projected =
        buildScenario(resolution, book, ScenarioKind::Projected, evaluation.current, expectedAverage);
    evaluation.projected = aggregateWithFallback(book.policy, projected.entries, expectedAverage);
    evaluation.counts.projected = projected.projectedCount;

    const ScenarioBuild expected =
        buildScenario(resolution, book, ScenarioKind::Expected, evaluation.current, expectedAverage);
    if (expected.complete) {
        evaluation.expected = aggregateWithFallback(book.policy, expected.entries, expectedAverage);
    }

    const ScenarioBuild potential =
        buildScenario(resolution, book, ScenarioKind::Potential, evaluation.current, expectedAverage);
    evaluation.potential = aggregateWithFallback(book.policy, potential.entries, expectedAverage);

    const ScenarioBuild maximum =
        buildScenario(resolution, book, ScenarioKind::Maximum, evaluation.current, expectedAverage);
    evaluation.maximum = aggregateWithFallback(book.policy, maximum.entries, expectedAverage);

    evaluation.required = computeRequiredScore(book, resolution, expectedAverage);

    if (book.policy.kind == GradingKind::StandardsBased) {
        const core::Result<StandardsGrade> standards =
            evaluateStandards(book.policy.standards, book.entries);
        if (standards) {
            evaluation.standards = standards.value();
        }
    }
    return evaluation;
}

template <typename Grade>
Grade makeGrade(std::optional<double> value, const RoundingPolicy& rounding)
{
    if (!value.has_value()) {
        return Grade::unavailable();
    }
    return Grade(applyRounding(*value, rounding));
}

} // namespace

double applyRounding(double value, const RoundingPolicy& policy)
{
    if (policy.mode == RoundingMode::None || !(policy.increment > 0.0)) {
        return value;
    }
    const double scaled = value / policy.increment;
    double rounded = scaled;
    switch (policy.mode) {
    case RoundingMode::None:
        return value;
    case RoundingMode::HalfUp:
        rounded = scaled >= 0.0 ? std::floor(scaled + 0.5) : std::ceil(scaled - 0.5);
        break;
    case RoundingMode::HalfEven:
        rounded = std::nearbyint(scaled);
        break;
    case RoundingMode::Floor:
        rounded = std::floor(scaled);
        break;
    case RoundingMode::Ceiling:
        rounded = std::ceil(scaled);
        break;
    case RoundingMode::TowardZero:
        rounded = std::trunc(scaled);
        break;
    }
    return rounded * policy.increment;
}

bool isLinearPolicy(const GradingPolicy& policy)
{
    if (policy.dropLowestGlobal.has_value() && *policy.dropLowestGlobal > 0) {
        return false;
    }
    std::function<bool(const std::vector<CategoryNode>&)> hasDrop = [&](const std::vector<CategoryNode>& nodes) {
        for (const CategoryNode& node : nodes) {
            if (node.dropLowest.has_value() && *node.dropLowest > 0) {
                return true;
            }
            if (hasDrop(node.children)) {
                return true;
            }
        }
        return false;
    };
    if (hasDrop(policy.categories)) {
        return false;
    }
    if (policy.missingPolicy == MissingPolicy::Project) {
        return false;
    }
    if (policy.ungradedPolicy == UngradedPolicy::ProjectFromAverage) {
        return false;
    }
    if (policy.unpopulatedPolicy == UnpopulatedCategoryPolicy::ProjectFromCourseAverage) {
        return false;
    }
    return policy.kind != GradingKind::StandardsBased && policy.kind != GradingKind::CustomFormula;
}

core::Result<StandardsGrade> evaluateStandards(const StandardsBasedPolicy& policy,
                                               const std::vector<GradeEntry>& entries)
{
    if (policy.standards.empty()) {
        return gradingError(core::ErrorCode::InvalidArgument, "no standards declared");
    }
    StandardsGrade result;
    double weightedSum = 0.0;
    double weightSum = 0.0;
    for (const StandardDefinition& standard : policy.standards) {
        double sum = 0.0;
        std::size_t count = 0;
        for (const GradeEntry& entry : entries) {
            if (entry.standard != standard.name) {
                continue;
            }
            if (entry.status != ScoreStatus::Graded) {
                continue;
            }
            const std::optional<double> percent = effectivePercent(entry);
            if (percent.has_value()) {
                sum += *percent;
                ++count;
            }
        }
        if (count == 0) {
            continue;
        }
        const double average = sum / static_cast<double>(count);
        result.standardScores.emplace_back(standard.name, average);
        weightedSum += average * std::max(0.0, standard.weight.value());
        weightSum += std::max(0.0, standard.weight.value());
    }
    if (weightSum > 0.0) {
        result.overallPercent = weightedSum / weightSum;
    }
    const ProficiencyLevel* bestLevel = nullptr;
    for (const ProficiencyLevel& level : policy.proficiencyLevels) {
        if (result.overallPercent + 1e-12 >= level.minimumPercent
            && (bestLevel == nullptr || level.minimumPercent > bestLevel->minimumPercent)) {
            bestLevel = &level;
        }
    }
    if (bestLevel != nullptr) {
        result.proficiencyLevel = bestLevel->name;
    }
    return result;
}

core::Result<GradeEvaluation> evaluateGradebook(const CourseGradebook& book, std::optional<core::Instant> now)
{
    const core::Result<CoreEvaluation> core = evaluateCore(book, now);
    if (!core) {
        return core.error();
    }
    const CoreEvaluation& value = core.value();
    GradeEvaluation evaluation;
    evaluation.current = makeGrade<CurrentGrade>(value.current, book.policy.rounding);
    evaluation.projected = makeGrade<ProjectedGrade>(value.projected, book.policy.rounding);
    evaluation.expected = makeGrade<ExpectedGrade>(value.expected, book.policy.rounding);
    evaluation.potential = makeGrade<PotentialGrade>(value.potential, book.policy.rounding);
    evaluation.maximumAttainable = makeGrade<MaximumAttainableGrade>(value.maximum, book.policy.rounding);
    if (book.targetPercent.has_value()) {
        evaluation.target = TargetGrade(*book.targetPercent);
    }
    evaluation.requiredScore = value.required;
    evaluation.standards = value.standards;
    evaluation.gradedCount = value.counts.graded;
    evaluation.ungradedCount = value.counts.ungraded;
    evaluation.missingCount = value.counts.missing;
    evaluation.exemptCount = value.counts.exempt;
    evaluation.notYetDueCount = value.counts.notYetDue;
    evaluation.projectedCount = value.counts.projected;
    return evaluation;
}

core::Result<GradeSensitivity> evaluateSensitivity(const CourseGradebook& book, std::size_t entryIndex,
                                                    double deltaPercent, std::optional<core::Instant> now)
{
    if (entryIndex >= book.entries.size()) {
        return gradingError(core::ErrorCode::InvalidArgument, "entry index is out of range");
    }
    if (!(deltaPercent > 0.0)) {
        return gradingError(core::ErrorCode::InvalidArgument, "perturbation must be positive");
    }
    const GradeEntry& entry = book.entries[entryIndex];
    const bool nonlinear =
        !isLinearPolicy(book.policy) || entry.replacedPercent.has_value() || entry.capPercent.has_value();

    const core::Result<CoreEvaluation> before = evaluateCore(book, now);
    if (!before) {
        return before.error();
    }

    CourseGradebook perturbed = book;
    perturbed.entries[entryIndex].score += deltaPercent / 100.0 * entry.maxScore;
    const core::Result<CoreEvaluation> after = evaluateCore(perturbed, now);
    if (!after) {
        return after.error();
    }

    GradeSensitivity sensitivity;
    sensitivity.nonlinear = nonlinear;
    const std::optional<double>& base = before.value().current;
    const std::optional<double>& changed = after.value().current;
    if (base.has_value() && changed.has_value()) {
        sensitivity.deltaPercent = (*changed - *base) / deltaPercent;
        if (!nonlinear) {
            sensitivity.effectiveWeight = sensitivity.deltaPercent;
        }
    } else if (!nonlinear) {
        sensitivity.effectiveWeight = 0.0;
    }
    return sensitivity;
}

} // namespace equilorien::academics
