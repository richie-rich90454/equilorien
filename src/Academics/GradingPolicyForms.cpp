#include "Academics/GradingPolicyForms.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

namespace equilorien::academics {
namespace {

core::Error invalid(std::string message, std::string context = {})
{
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(message), std::move(context));
}

std::string num(double value)
{
    std::ostringstream stream;
    stream.precision(6);
    stream << std::fixed << value;
    return stream.str();
}

std::string sanitize(const std::string& text)
{
    std::string result = text;
    for (char& character : result) {
        if (character == ';' || character == '|' || character == '/' || character == '='
            || character == '[' || character == ']' || character == '{' || character == '}'
            || character == ':') {
            character = '_';
        }
    }
    return result;
}

const char* kindName(GradingKind kind)
{
    switch (kind) {
    case GradingKind::TotalPoints: return "total-points";
    case GradingKind::EqualWeight: return "equal-weight";
    case GradingKind::WeightedCategories: return "weighted-categories";
    case GradingKind::IndividuallyWeighted: return "individually-weighted";
    case GradingKind::MajorMinor: return "major-minor";
    case GradingKind::StandardsBased: return "standards-based";
    case GradingKind::CustomFormula: return "custom-formula";
    }
    return "unknown";
}

const char* aggregationName(EntryAggregation aggregation)
{
    switch (aggregation) {
    case EntryAggregation::EqualWeight: return "equal-weight";
    case EntryAggregation::TotalPoints: return "total-points";
    case EntryAggregation::WeightedByEntryWeight: return "weighted-by-entry-weight";
    }
    return "unknown";
}

const char* missingName(MissingPolicy policy)
{
    switch (policy) {
    case MissingPolicy::Exclude: return "exclude";
    case MissingPolicy::CountAsZero: return "count-as-zero";
    case MissingPolicy::Project: return "project";
    }
    return "unknown";
}

const char* ungradedName(UngradedPolicy policy)
{
    switch (policy) {
    case UngradedPolicy::Exclude: return "exclude";
    case UngradedPolicy::CountAsZero: return "count-as-zero";
    case UngradedPolicy::ProjectFromAverage: return "project-from-average";
    case UngradedPolicy::ProjectFromExpected: return "project-from-expected";
    }
    return "unknown";
}

const char* unpopulatedName(UnpopulatedCategoryPolicy policy)
{
    switch (policy) {
    case UnpopulatedCategoryPolicy::Ignore: return "ignore";
    case UnpopulatedCategoryPolicy::CountAsZero: return "count-as-zero";
    case UnpopulatedCategoryPolicy::ProjectFromCourseAverage: return "project-from-course-average";
    case UnpopulatedCategoryPolicy::ProjectFromExpected: return "project-from-expected";
    }
    return "unknown";
}

const char* roundingName(RoundingMode mode)
{
    switch (mode) {
    case RoundingMode::None: return "none";
    case RoundingMode::HalfUp: return "half-up";
    case RoundingMode::HalfEven: return "half-even";
    case RoundingMode::Floor: return "floor";
    case RoundingMode::Ceiling: return "ceiling";
    case RoundingMode::TowardZero: return "toward-zero";
    }
    return "unknown";
}

void appendCategory(std::ostringstream& stream, const CategoryNode& node)
{
    stream << '[' << sanitize(node.name) << ':' << num(node.weight.value());
    if (node.dropLowest) {
        stream << ":drop=" << *node.dropLowest;
    }
    for (const CategoryNode& child : node.children) {
        appendCategory(stream, child);
    }
    stream << ']';
}

const char* averagingName(ScoreAveragingPolicy::Mode mode)
{
    switch (mode) {
    case ScoreAveragingPolicy::Mode::ArithmeticMean: return "arithmetic-mean";
    case ScoreAveragingPolicy::Mode::WeightedMean: return "weighted-mean";
    case ScoreAveragingPolicy::Mode::BestOf: return "best-of";
    case ScoreAveragingPolicy::Mode::AverageOfAttempts: return "average-of-attempts";
    case ScoreAveragingPolicy::Mode::HighestAttempt: return "highest-attempt";
    case ScoreAveragingPolicy::Mode::LatestAttempt: return "latest-attempt";
    case ScoreAveragingPolicy::Mode::Replacement: return "replacement";
    }
    return "unknown";
}

} // namespace

core::Status WeightedAcademicTerms::validate() const
{
    std::vector<AcademicTermId> seen;
    for (const AcademicTermWeight& entry : terms) {
        if (entry.term.empty()) {
            return invalid("academic term id must be set");
        }
        if (entry.weight.value() < 0.0) {
            return invalid("academic term weight must not be negative", entry.term.value());
        }
        if (std::find(seen.begin(), seen.end(), entry.term) != seen.end()) {
            return invalid("duplicate academic term", entry.term.value());
        }
        seen.push_back(entry.term);
    }
    return {};
}

core::Result<double> combineTermGrades(const WeightedAcademicTerms& terms,
                                       const std::map<AcademicTermId, double>& termGrades,
                                       const std::map<AcademicTermId, double>& creditHours)
{
    if (const core::Status status = terms.validate(); !status.ok()) {
        return status.error();
    }
    if (terms.terms.empty()) {
        return invalid("at least one academic term is required");
    }

    double weighted = 0.0;
    double totalWeight = 0.0;
    for (const AcademicTermWeight& entry : terms.terms) {
        const auto grade = termGrades.find(entry.term);
        if (grade == termGrades.end()) {
            return core::makeError(core::ErrorCode::NotFound, "missing term grade", entry.term.value());
        }
        double weight = entry.weight.value();
        if (terms.creditWeighted) {
            const auto credits = creditHours.find(entry.term);
            if (credits == creditHours.end()) {
                return core::makeError(core::ErrorCode::NotFound, "missing term credit hours",
                    entry.term.value());
            }
            weight *= credits->second;
        }
        if (weight < 0.0) {
            return invalid("effective term weight must not be negative", entry.term.value());
        }
        weighted += weight * grade->second;
        totalWeight += weight;
    }
    if (totalWeight <= 0.0) {
        return invalid("term weights sum to zero");
    }
    return weighted / totalWeight;
}

core::Result<double> averageScores(const std::vector<double>& scores,
                                   const ScoreAveragingPolicy& policy)
{
    if (scores.empty()) {
        return invalid("at least one score is required");
    }
    for (const double score : scores) {
        if (!std::isfinite(score)) {
            return invalid("scores must be finite");
        }
    }

    double result = 0.0;
    switch (policy.mode) {
    case ScoreAveragingPolicy::Mode::ArithmeticMean:
        result = std::accumulate(scores.begin(), scores.end(), 0.0)
            / static_cast<double>(scores.size());
        break;
    case ScoreAveragingPolicy::Mode::WeightedMean:
    case ScoreAveragingPolicy::Mode::AverageOfAttempts: {
        double weighted = 0.0;
        double total = 0.0;
        for (std::size_t i = 0; i < scores.size(); ++i) {
            const double weight = i < policy.attemptWeights.size() ? policy.attemptWeights[i] : 1.0;
            if (weight < 0.0) {
                return invalid("attempt weights must not be negative");
            }
            weighted += weight * scores[i];
            total += weight;
        }
        if (total <= 0.0) {
            return invalid("attempt weights sum to zero");
        }
        result = weighted / total;
        break;
    }
    case ScoreAveragingPolicy::Mode::BestOf: {
        std::vector<double> sorted = scores;
        std::sort(sorted.begin(), sorted.end(), std::greater<double>());
        const std::size_t keep = policy.bestOfCount == 0
            ? sorted.size()
            : std::min(policy.bestOfCount, sorted.size());
        result = std::accumulate(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(keep), 0.0)
            / static_cast<double>(keep);
        break;
    }
    case ScoreAveragingPolicy::Mode::HighestAttempt:
        result = *std::max_element(scores.begin(), scores.end());
        break;
    case ScoreAveragingPolicy::Mode::LatestAttempt:
        result = scores.back();
        break;
    case ScoreAveragingPolicy::Mode::Replacement:
        result = policy.replacementUsesLatest ? scores.back()
                                              : *std::max_element(scores.begin(), scores.end());
        break;
    }

    if (policy.retakeCapPercent) {
        result = std::min(result, *policy.retakeCapPercent);
    }
    return result;
}

std::string describeGradingPolicy(const GradingPolicy& policy)
{
    std::ostringstream stream;
    stream << "kind=" << kindName(policy.kind)
           << ";entry=" << aggregationName(policy.entryAggregation)
           << ";missing=" << missingName(policy.missingPolicy)
           << ";ungraded=" << ungradedName(policy.ungradedPolicy)
           << ";unpopulated=" << unpopulatedName(policy.unpopulatedPolicy)
           << ";rounding=" << roundingName(policy.rounding.mode) << '/' << num(policy.rounding.increment)
           << ";drop=" << (policy.dropLowestGlobal ? std::to_string(*policy.dropLowestGlobal) : "none")
           << ";major=" << num(policy.majorWeight)
           << ";minor=" << num(policy.minorWeight)
           << ";categories=";
    for (const CategoryNode& category : policy.categories) {
        appendCategory(stream, category);
    }
    stream << ";standards=";
    for (const StandardDefinition& standard : policy.standards.standards) {
        stream << '[' << sanitize(standard.name) << ':' << num(standard.weight.value()) << ']';
    }
    stream << ";levels=";
    for (const ProficiencyLevel& level : policy.standards.proficiencyLevels) {
        stream << '[' << sanitize(level.name) << ':' << num(level.minimumPercent) << ']';
    }
    stream << ";formula=" << sanitize(policy.formula) << ";components=";
    for (const FormulaComponent& component : policy.formulaComponents) {
        stream << '[' << sanitize(component.name) << '=';
        for (std::size_t i = 0; i < component.categoryPath.size(); ++i) {
            if (i != 0) {
                stream << '>';
            }
            stream << sanitize(component.categoryPath[i]);
        }
        stream << ']';
    }
    return stream.str();
}

std::string describePolicyIdentity(const CompositeGradingPolicy& policy)
{
    std::ostringstream stream;
    stream << "course{" << describeGradingPolicy(policy.coursePolicy) << "};terms{";
    std::vector<AcademicTermWeight> sorted = policy.terms.terms;
    std::sort(sorted.begin(), sorted.end(),
        [](const AcademicTermWeight& a, const AcademicTermWeight& b) { return a.term.value() < b.term.value(); });
    for (const AcademicTermWeight& entry : sorted) {
        stream << '[' << sanitize(entry.term.value()) << ':' << num(entry.weight.value()) << ']';
    }
    stream << ";credit-weighted=" << (policy.terms.creditWeighted ? "true" : "false") << "};averaging{"
           << averagingName(policy.averaging.mode)
           << ";best-of=" << policy.averaging.bestOfCount
           << ";replacement=" << (policy.averaging.replacementUsesLatest ? "latest" : "highest")
           << ";cap=" << (policy.averaging.retakeCapPercent
                              ? num(*policy.averaging.retakeCapPercent)
                              : std::string("none"))
           << ";weights=";
    for (const double weight : policy.averaging.attemptWeights) {
        stream << '[' << num(weight) << ']';
    }
    stream << '}';
    return stream.str();
}

} // namespace equilorien::academics
