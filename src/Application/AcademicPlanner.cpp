#include "Application/AcademicPlanner.h"

#include "Academics/Preparation.h"
#include "Allocation/Allocator.h"
#include "Allocation/Alternatives.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace equilorien::application {

namespace {

constexpr double kDefaultBaselineImprovement = 0.05;
constexpr double kDefaultTargetGrade = 0.9;

std::string formatMinutes(core::Duration duration)
{
    std::ostringstream stream;
    stream << duration.minutes() << " min";
    return stream.str();
}

std::string formatNumber(double value, int precision = 2)
{
    std::ostringstream stream;
    stream.setf(std::ios::fixed);
    stream.precision(precision);
    stream << value;
    return stream.str();
}

std::string formatPercent(double fraction, int precision = 1)
{
    return formatNumber(fraction * 100.0, precision) + "%";
}

double clamp01(double value) { return std::clamp(value, 0.0, 1.0); }

double resolvedWeight(const PreparationAssessment& assessment, const PreparationRequest& request,
                      std::vector<std::string>& assumptions)
{
    const bool known = assessment.weightAvailability == core::Availability::Known ||
                       assessment.weightAvailability == core::Availability::Derived ||
                       assessment.weightAvailability == core::Availability::Estimated;
    if (known) {
        return assessment.courseWeightPercent;
    }
    assumptions.push_back("Effective course weight for '" + assessment.title + "' is unknown; " +
                          formatNumber(request.defaultWeightPercent) +
                          "% was assumed for this preliminary allocation.");
    return request.defaultWeightPercent;
}

// Probability that a retake/recovery is actually usable. Absent data is never
// treated as certainty: an unknown policy is reported as an even chance in the
// objectives that consume it, and the assumption is listed.
double recoveryLikelihood(const PreparationAssessment& assessment)
{
    if (assessment.recoveryProbability.has_value()) {
        return clamp01(*assessment.recoveryProbability);
    }
    switch (assessment.recoveryAvailability) {
    case core::Availability::Known:
    case core::Availability::Derived:
    case core::Availability::Estimated: return 0.5;
    case core::Availability::NotApplicable: return 0.0;
    default: return 0.5;
    }
}

double topicMasteryAverage(const PreparationAssessment& assessment)
{
    if (assessment.topics.empty()) {
        return 0.0;
    }
    double total = 0.0;
    for (const auto& topic : assessment.topics) {
        total += clamp01(topic.second);
    }
    return total / static_cast<double>(assessment.topics.size());
}

// Minutes of preparation at which the curve reaches the requested score, up to
// a hard cap. Returns the cap when the score is unreachable, so callers can see
// that the target cannot be met rather than being told it costs the cap.
double minutesToReach(const academics::PreparationCurve& curve, double score)
{
    constexpr double capMinutes = 600.0;
    if (academics::scoreAt(curve, 0.0) >= score) {
        return 0.0;
    }
    if (academics::scoreAt(curve, capMinutes) < score) {
        return capMinutes;
    }
    double low = 0.0;
    double high = capMinutes;
    for (int iteration = 0; iteration < 40; ++iteration) {
        const double middle = 0.5 * (low + high);
        if (academics::scoreAt(curve, middle) >= score) {
            high = middle;
        } else {
            low = middle;
        }
    }
    return high;
}

double scoreWithSensitivity(const PreparationAssessment& assessment, double minutes, double factor)
{
    const double base = assessment.curve.baseScore;
    const double score = academics::scoreAt(assessment.curve, minutes);
    return std::clamp(base + (score - base) * factor, 0.0, std::max(base, assessment.curve.maxScore));
}

// Everything the objective needs to know about one assessment beyond its curve.
struct ObjectiveContext {
    double weight{0.0}; // percent
    double importance{1.0};
    double recovery{0.5};
    double mastery{0.0};
    double currentGrade{0.0};
    double targetGrade{0.0};
    double baseline{0.0};
    bool currentKnown{false};
    bool targetKnown{false};
};

ObjectiveContext contextFor(const PreparationAssessment& assessment, const PreparationRequest& request, double weight,
                            std::vector<std::string>& assumptions)
{
    ObjectiveContext context;
    context.weight = weight;
    context.importance = clamp01(assessment.importance);
    context.recovery = recoveryLikelihood(assessment);
    context.mastery = topicMasteryAverage(assessment);
    context.currentKnown = assessment.currentGradeFraction.has_value();
    context.currentGrade = clamp01(assessment.currentGradeFraction.value_or(academics::scoreAt(assessment.curve, 0.0)));
    context.targetKnown = assessment.targetGradeFraction.has_value();
    context.targetGrade = clamp01(assessment.targetGradeFraction.value_or(kDefaultTargetGrade));
    context.baseline = assessment.baselineImprovement.value_or(kDefaultBaselineImprovement);

    if (request.objective == PreparationObjective::MaximizeImprovementAboveBaseline &&
        !assessment.baselineImprovement.has_value()) {
        assumptions.push_back("No baseline improvement was supplied for '" + assessment.title + "'; " +
                              formatNumber(kDefaultBaselineImprovement * 100.0, 1) +
                              " score points were assumed as the already-expected improvement.");
    }
    if ((request.objective == PreparationObjective::ProtectGradeThresholds ||
         request.objective == PreparationObjective::MinimizeExpectedShortfall ||
         request.objective == PreparationObjective::MinimizeRecoveryDependence) &&
        !assessment.targetGradeFraction.has_value()) {
        assumptions.push_back("No target grade was supplied for '" + assessment.title + "'; " +
                              formatPercent(kDefaultTargetGrade, 0) + " was assumed as an exploratory threshold.");
    }
    if (request.objective == PreparationObjective::PrioritizeWeakestCourse && !context.currentKnown) {
        assumptions.push_back("No current course grade was supplied for '" + assessment.title +
                              "'; its expected score without preparation (" +
                              formatPercent(academics::scoreAt(assessment.curve, 0.0), 0) +
                              ") was used as the weakness indicator.");
    }
    if ((request.objective == PreparationObjective::PrioritizeIrrecoverableOpportunities ||
         request.objective == PreparationObjective::MinimizeRecoveryDependence) &&
        assessment.recoveryAvailability != core::Availability::Known &&
        assessment.recoveryAvailability != core::Availability::Derived && !assessment.recoveryProbability.has_value()) {
        assumptions.push_back("The recovery policy for '" + assessment.title +
                              "' is unknown; a 50% availability was used in this objective and the plan does "
                              "not depend on a retake.");
    }
    return context;
}

// Utility of giving one assessment `effort`. Always zero at zero effort so the
// allocation objective is the sum of the per-assessment utilities.
double objectiveUtility(PreparationObjective objective, const PreparationAssessment& assessment,
                        const ObjectiveContext& context, core::Duration effort)
{
    const double base = academics::scoreAt(assessment.curve, 0.0);
    const double after = academics::scoreAt(assessment.curve, effort.minutes());
    const double gain = after - base;
    const double w = context.weight;
    const double fractionWeight = context.weight / 100.0;

    switch (objective) {
    case PreparationObjective::MaximizeExpectedPerformance:
    case PreparationObjective::MaximizeWeightedImprovement:
        return gain * w * (objective == PreparationObjective::MaximizeWeightedImprovement ? context.importance : 1.0);
    case PreparationObjective::MaximizeImprovementAboveBaseline: return std::max(0.0, gain - context.baseline) * w;
    case PreparationObjective::ProtectGradeThresholds: {
        // Only the movement toward the target counts; overshooting it earns
        // nothing, because protecting a threshold is the stated objective.
        const double towardTarget = std::min(context.targetGrade, after) - std::min(context.targetGrade, base);
        return std::max(0.0, towardTarget) * w;
    }
    case PreparationObjective::PrioritizeWeakestCourse: {
        const double weakness = context.currentKnown ? (1.0 - context.currentGrade) : (1.0 - base);
        return gain * w * (1.0 + std::max(0.0, weakness));
    }
    case PreparationObjective::MinimizeExpectedShortfall: {
        // A crude but explicit scenario band around the estimate; the shortfall
        // is averaged over it instead of trusting one point estimate.
        double before = 0.0;
        double afterShortfall = 0.0;
        for (const double factor : {0.5, 1.0, 1.25}) {
            const double beforeScore = scoreWithSensitivity(assessment, 0.0, factor);
            const double afterScore = scoreWithSensitivity(assessment, effort.minutes(), factor);
            const double beforeGrade =
                context.currentKnown ? context.currentGrade : std::clamp(beforeScore * fractionWeight, 0.0, 1.0);
            before += std::max(0.0, context.targetGrade - beforeGrade);
            const double afterGrade = beforeGrade + (afterScore - beforeScore) * fractionWeight;
            afterShortfall += std::max(0.0, context.targetGrade - afterGrade);
        }
        return (before - afterShortfall) / 3.0 * 100.0;
    }
    case PreparationObjective::PrioritizeIrrecoverableOpportunities: return gain * w * (1.0 - context.recovery);
    case PreparationObjective::MinimizeRecoveryDependence: {
        // Preparation now avoids a contingent future recovery. When recovery is
        // available, reaching the target now has extra value; the plan never
        // adds the retake's benefit as if it were free.
        const double towardTarget =
            std::max(0.0, std::min(context.targetGrade, after) - std::min(context.targetGrade, base));
        return gain * w + towardTarget * context.recovery * w;
    }
    case PreparationObjective::PreserveFuturePreparationCapacity:
        // The cap lives in the allocation bounds; within it, early minutes are
        // worth more so the remaining capacity is not spread thin.
        return gain * w * (1.0 / (1.0 + effort.minutes() / 120.0));
    case PreparationObjective::BalanceMasteryAndExamPerformance: {
        const double masteryGain = gain * (1.0 - context.mastery);
        return gain * w * 0.5 + masteryGain * w * 0.5;
    }
    case PreparationObjective::RespectCourseImportance: return gain * context.importance;
    }
    return gain * w;
}

} // namespace

const char* toString(PreparationObjective objective) noexcept
{
    switch (objective) {
    case PreparationObjective::MaximizeExpectedPerformance: return "maximize expected academic performance";
    case PreparationObjective::MaximizeWeightedImprovement: return "maximize weighted academic improvement";
    case PreparationObjective::MaximizeImprovementAboveBaseline: return "maximize improvement above a baseline";
    case PreparationObjective::ProtectGradeThresholds: return "protect specified grade thresholds";
    case PreparationObjective::PrioritizeWeakestCourse: return "prioritize the weakest course";
    case PreparationObjective::MinimizeExpectedShortfall: return "minimize expected shortfall from grade targets";
    case PreparationObjective::PrioritizeIrrecoverableOpportunities: return "prioritize irrecoverable opportunities";
    case PreparationObjective::MinimizeRecoveryDependence: return "minimize recovery dependence";
    case PreparationObjective::PreserveFuturePreparationCapacity: return "preserve future preparation capacity";
    case PreparationObjective::BalanceMasteryAndExamPerformance:
        return "balance long-term mastery and immediate examination performance";
    case PreparationObjective::RespectCourseImportance: return "respect user-designated course importance";
    }
    return "unknown objective";
}

std::vector<PreparationObjective> allPreparationObjectives()
{
    return {PreparationObjective::MaximizeExpectedPerformance,
            PreparationObjective::MaximizeWeightedImprovement,
            PreparationObjective::MaximizeImprovementAboveBaseline,
            PreparationObjective::ProtectGradeThresholds,
            PreparationObjective::PrioritizeWeakestCourse,
            PreparationObjective::MinimizeExpectedShortfall,
            PreparationObjective::PrioritizeIrrecoverableOpportunities,
            PreparationObjective::MinimizeRecoveryDependence,
            PreparationObjective::PreserveFuturePreparationCapacity,
            PreparationObjective::BalanceMasteryAndExamPerformance,
            PreparationObjective::RespectCourseImportance};
}

int objectiveIndex(PreparationObjective objective) noexcept
{
    const auto objectives = allPreparationObjectives();
    const auto found = std::find(objectives.begin(), objectives.end(), objective);
    return found == objectives.end() ? 0 : static_cast<int>(std::distance(objectives.begin(), found));
}

PreparationObjective objectiveFromIndex(int index) noexcept
{
    const auto objectives = allPreparationObjectives();
    if (index < 0 || index >= static_cast<int>(objectives.size())) {
        return PreparationObjective::MaximizeExpectedPerformance;
    }
    return objectives[static_cast<std::size_t>(index)];
}

const char* toString(PreparationFeasibility feasibility) noexcept
{
    switch (feasibility) {
    case PreparationFeasibility::Feasible: return "feasible";
    case PreparationFeasibility::FeasibleWithShortfall: return "feasible with shortfall";
    case PreparationFeasibility::Infeasible: return "infeasible";
    case PreparationFeasibility::InsufficientInformation: return "insufficient information";
    }
    return "unknown";
}

namespace {

// Core allocation without the explanatory extras. Kept separate so the
// sensitivity probes can re-run it without recursing into themselves.
PreparationPlan planCore(const PreparationRequest& request)
{
    PreparationPlan plan;
    plan.objective = request.objective;
    plan.objectiveLabel = toString(request.objective);

    if (request.increment.isZero() || request.increment.isNegative()) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.statusDetail = "preparation increment must be positive";
        return plan;
    }
    if (request.availableTime.isNegative()) {
        plan.status = core::SolverStatus::InvalidInput;
        plan.statusDetail = "available time must not be negative";
        return plan;
    }
    if (request.assessments.empty()) {
        plan.status = core::SolverStatus::ProvenOptimal;
        plan.statusDetail = "no assessments to allocate";
        return plan;
    }

    std::set<std::string> ids;
    for (const auto& assessment : request.assessments) {
        if (assessment.id.empty() || !ids.insert(assessment.id).second) {
            plan.status = core::SolverStatus::InvalidInput;
            plan.statusDetail = "assessment ids must be non-empty and unique";
            return plan;
        }
        if (const auto valid = academics::validateCurve(assessment.curve); !valid) {
            plan.status = core::SolverStatus::InvalidInput;
            plan.statusDetail = valid.error().describe();
            return plan;
        }
    }

    std::map<std::string, double> weights;
    std::map<std::string, ObjectiveContext> contexts;
    for (const auto& assessment : request.assessments) {
        const double weight = resolvedWeight(assessment, request, plan.assumptions);
        weights[assessment.id] = weight;
        contexts[assessment.id] = contextFor(assessment, request, weight, plan.assumptions);
    }

    // Shared-preparation groups (§21): assessments connected by a common
    // learning topic form one group. Their group benefit is evaluated once on
    // the group total instead of summing independent per-assessment benefits.
    std::map<std::string, std::string> groupByAssessment;
    std::map<std::string, std::vector<const PreparationAssessment*>> groupMembers;
    {
        std::map<std::string, std::vector<std::string>> byTopic;
        for (const auto& assessment : request.assessments) {
            for (const auto& topic : assessment.topics) {
                byTopic[topic.first].push_back(assessment.id);
            }
        }
        std::map<std::string, std::string> parent;
        std::function<std::string(const std::string&)> root;
        root = [&parent, &root](const std::string& id) -> std::string {
            const auto found = parent.find(id);
            if (found == parent.end()) {
                parent[id] = id;
                return id;
            }
            if (found->second == id) {
                return id;
            }
            const std::string resolved = root(found->second);
            parent[id] = resolved;
            return resolved;
        };
        for (const auto& [topic, ids] : byTopic) {
            (void)topic;
            for (std::size_t index = 1; index < ids.size(); ++index) {
                const std::string left = root(ids.front());
                const std::string right = root(ids[index]);
                if (left != right) {
                    parent[right] = left;
                }
            }
        }
        std::map<std::string, int> sizes;
        for (const auto& assessment : request.assessments) {
            ++sizes[root(assessment.id)];
        }
        for (const auto& assessment : request.assessments) {
            const std::string representative = root(assessment.id);
            if (sizes[representative] >= 2) {
                const std::string groupId = "shared-topic:" + representative;
                groupByAssessment[assessment.id] = groupId;
                groupMembers[groupId].push_back(&assessment);
            }
        }
    }

    allocation::AllocationProblem problem;
    problem.budget = request.availableTime;
    problem.objectiveId = toString(request.objective);
    for (const auto& assessment : request.assessments) {
        core::Duration maximum = assessment.estimatedPreparation;
        if (maximum.isZero()) {
            maximum = core::Duration::fromMinutes(std::max(15.0, assessment.curve.minutesToMax));
        }
        if (request.objective == PreparationObjective::PreserveFuturePreparationCapacity) {
            // Half of the estimated demand stays available for later sessions.
            const core::Duration half =
                core::Duration::fromMinutes(std::max(0.0, std::floor(assessment.estimatedPreparation.minutes() / 2.0)));
            maximum = half.isZero() ? request.increment : half;
        }
        core::Duration minimum{};
        bool mandatory = false;
        // Explicit floors: a protected allocation or a goal floor applies to
        // every objective, not only to the threshold objective.
        if (!assessment.protectedPreparation.isZero()) {
            minimum = assessment.protectedPreparation;
            mandatory = true;
        }
        if (assessment.minimumGradeFraction.has_value()) {
            const core::Duration needed =
                core::Duration::fromMinutes(minutesToReach(assessment.curve, *assessment.minimumGradeFraction));
            if (needed > minimum) {
                minimum = needed;
                mandatory = true;
            }
        }
        if (request.objective == PreparationObjective::ProtectGradeThresholds) {
            const auto& context = contexts[assessment.id];
            const double needed = minutesToReach(assessment.curve, context.targetGrade);
            const core::Duration targetTime = core::Duration::fromMinutes(needed);
            if (targetTime > minimum) {
                minimum = targetTime;
                mandatory = true;
            }
        }
        if (mandatory && minimum > maximum) {
            minimum = maximum;
        }
        const auto group = groupByAssessment.find(assessment.id);
        problem.candidates.push_back(
            allocation::AllocationCandidate{assessment.id, assessment.title, "academic",
                                            group == groupByAssessment.end() ? std::string() : group->second, minimum,
                                            maximum, request.increment, mandatory, 1.0});
    }

    const auto assessmentById = [&request](const std::string& id) -> const PreparationAssessment* {
        const auto found = std::find_if(request.assessments.begin(), request.assessments.end(),
                                        [&](const PreparationAssessment& assessment) { return assessment.id == id; });
        return found == request.assessments.end() ? nullptr : &*found;
    };

    const auto benefit = [&assessmentById, &contexts, objective = request.objective](
                             const allocation::AllocationCandidate& candidate, core::Duration effort) {
        const PreparationAssessment* assessment = assessmentById(candidate.id);
        if (assessment == nullptr) {
            return 0.0;
        }
        return objectiveUtility(objective, *assessment, contexts.at(candidate.id), effort);
    };

    // The shared mastery state after `total` minutes is evaluated by every
    // group member, but the group value is produced exactly once per total.
    const auto groupBenefit = [&groupMembers, &contexts, objective = request.objective](const std::string& groupId,
                                                                                        core::Duration total) {
        const auto members = groupMembers.find(groupId);
        if (members == groupMembers.end()) {
            return 0.0;
        }
        double value = 0.0;
        for (const PreparationAssessment* assessment : members->second) {
            value += objectiveUtility(objective, *assessment, contexts.at(assessment->id), total);
        }
        return value;
    };

    allocation::AllocationResult result;
    if (groupByAssessment.empty()) {
        result = allocation::solveDynamicProgram(problem, benefit);
        if (result.status == core::SolverStatus::NoFeasibleWithinLimit) {
            result = allocation::solveMarginal(problem, benefit);
        }
    } else {
        result = allocation::solveGroupedDynamicProgram(problem, benefit, groupBenefit);
        if (result.status == core::SolverStatus::NoFeasibleWithinLimit) {
            result = allocation::solveGroupedMarginal(problem, benefit, groupBenefit);
        }
    }
    if (result.status == core::SolverStatus::InvalidInput || result.status == core::SolverStatus::Infeasible) {
        plan.status = result.status;
        plan.statusDetail = result.statusDetail;
        return plan;
    }

    plan.status = result.status;
    plan.statusDetail = result.statusDetail;
    plan.objectiveValue = result.objectiveValue;

    std::map<std::string, core::Duration> allocated;
    for (const auto& entry : result.entries) {
        allocated[entry.candidateId] = entry.allocated;
    }

    std::map<std::string, core::Duration> groupTotals;
    for (const auto& group : result.groups) {
        groupTotals[group.groupId] = group.allocated;
    }

    double bestMarginal = 0.0;
    for (const auto& assessment : request.assessments) {
        const core::Duration given = allocated[assessment.id];
        double next = 0.0;
        const auto group = groupByAssessment.find(assessment.id);
        if (group != groupByAssessment.end()) {
            // The marginal belongs to the shared investment, not to one member's
            // reporting share.
            const core::Duration total = groupTotals[group->second];
            next = (groupBenefit(group->second, total + request.increment) - groupBenefit(group->second, total)) /
                   std::max(1.0, request.increment.minutes());
        } else {
            next =
                (objectiveUtility(request.objective, assessment, contexts[assessment.id], given + request.increment) -
                 objectiveUtility(request.objective, assessment, contexts[assessment.id], given)) /
                std::max(1.0, request.increment.minutes());
        }
        bestMarginal = std::max(bestMarginal, next);

        PreparationAllocation entry;
        entry.assessmentId = assessment.id;
        entry.allocated = given;
        entry.baseScoreFraction = academics::scoreAt(assessment.curve, 0.0);
        entry.scoreFraction = academics::scoreAt(assessment.curve, given.minutes());
        entry.courseGradePoints = (entry.scoreFraction - entry.baseScoreFraction) * weights[assessment.id];
        entry.effectiveWeightPercent = weights[assessment.id];
        entry.nextMarginal = next * request.increment.minutes();
        plan.entries.push_back(entry);
    }

    // Weight threshold at which an unfunded assessment would start competing.
    // This is a local linearization under the other current assumptions.
    if (bestMarginal > 1e-12) {
        for (const auto& assessment : request.assessments) {
            if (!allocated[assessment.id].isZero()) {
                continue;
            }
            const double gain = academics::scoreAt(assessment.curve, request.increment.minutes()) -
                                academics::scoreAt(assessment.curve, 0.0);
            if (gain <= 1e-12) {
                continue;
            }
            const double threshold = bestMarginal / gain;
            if (threshold > weights[assessment.id] && threshold <= 100.0) {
                plan.weightThresholds.emplace_back(assessment.id, threshold);
            }
        }
    }

    // Missing information that would actually change this decision.
    for (const auto& assessment : request.assessments) {
        const core::Duration given = allocated[assessment.id];
        const double next =
            (objectiveUtility(request.objective, assessment, contexts[assessment.id], given + request.increment) -
             objectiveUtility(request.objective, assessment, contexts[assessment.id], given));
        const bool competitive = !given.isZero() || (bestMarginal > 1e-12 && next >= 0.5 * bestMarginal);
        if (!competitive) {
            continue;
        }
        if (assessment.weightAvailability == core::Availability::Unknown ||
            assessment.weightAvailability == core::Availability::Defaulted) {
            plan.missingInformationPrompts.push_back("The effective course weight of '" + assessment.title +
                                                     "' is not known; specifying it would improve this allocation.");
        }
        if (assessment.recoveryAvailability == core::Availability::Unknown) {
            plan.missingInformationPrompts.push_back(
                "Whether '" + assessment.title +
                "' can be retaken is unknown; a recovery policy changes the consequence of under-preparing, "
                "not the assessment's weight.");
        }
        if ((request.objective == PreparationObjective::ProtectGradeThresholds ||
             request.objective == PreparationObjective::MinimizeExpectedShortfall) &&
            !assessment.targetGradeFraction.has_value()) {
            plan.missingInformationPrompts.push_back("The target grade for '" + assessment.title +
                                                     "' is not known; the threshold is only exploratory.");
        }
    }

    core::Duration demand{};
    for (const auto& candidate : problem.candidates) {
        demand += candidate.maximum;
    }
    if (demand > request.availableTime) {
        plan.sacrificeNotes.push_back("Estimated preparation demand (" + formatMinutes(demand) +
                                      ") exceeds available time (" + formatMinutes(request.availableTime) +
                                      "); shortfall " + formatMinutes(demand - request.availableTime) + ".");
        std::vector<std::pair<double, std::string>> unfulfilled;
        for (const auto& assessment : request.assessments) {
            const auto candidate =
                std::find_if(problem.candidates.begin(), problem.candidates.end(),
                             [&](const allocation::AllocationCandidate& c) { return c.id == assessment.id; });
            if (candidate == problem.candidates.end()) {
                continue;
            }
            const core::Duration missing = candidate->maximum - allocated[assessment.id];
            if (missing.isNegative() || missing.isZero()) {
                continue;
            }
            unfulfilled.emplace_back(missing.minutes() * weights[assessment.id],
                                     "'" + assessment.title + "': " + formatMinutes(missing) +
                                         " of estimated preparation unfulfilled");
        }
        std::sort(unfulfilled.begin(), unfulfilled.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first) {
                return a.first > b.first;
            }
            return a.second < b.second;
        });
        for (const auto& item : unfulfilled) {
            plan.sacrificeNotes.push_back(item.second);
        }
    }

    const auto alternatives = allocation::generateAlternatives(problem, benefit);
    for (const auto& alternative : alternatives) {
        if (alternative.id == "objective") {
            continue;
        }
        const auto& alternativeResult = alternative.result;
        std::ostringstream stream;
        stream << alternative.label << ": objective " << formatNumber(alternativeResult.objectiveValue) << " ("
               << core::toString(alternativeResult.status) << ")";
        plan.alternativeSummaries.push_back(stream.str());
    }

    return plan;
}

// Fills the explanatory outputs of PLAN section 27 from the core result.
void describePlan(PreparationPlan& plan, const PreparationRequest& request)
{
    std::map<std::string, double> weights;
    for (const auto& assessment : request.assessments) {
        weights[assessment.id] = assessment.courseWeightPercent;
    }

    const auto findAssessment = [&request](const std::string& id) -> const PreparationAssessment* {
        const auto found = std::find_if(request.assessments.begin(), request.assessments.end(),
                                        [&](const PreparationAssessment& assessment) { return assessment.id == id; });
        return found == request.assessments.end() ? nullptr : &*found;
    };

    core::Duration allocatedTotal{};
    core::Duration demandTotal{};
    for (const auto& entry : plan.entries) {
        allocatedTotal += entry.allocated;
        const PreparationAssessment* assessment = findAssessment(entry.assessmentId);
        if (assessment == nullptr) {
            continue;
        }
        core::Duration maximum = assessment->estimatedPreparation;
        if (maximum.isZero()) {
            maximum = core::Duration::fromMinutes(std::max(15.0, assessment->curve.minutesToMax));
        }
        demandTotal += maximum;

        if (!entry.allocated.isZero()) {
            std::ostringstream action;
            action << "Prepare for '" << assessment->title << "'";
            if (!assessment->topics.empty()) {
                const auto weakest = std::min_element(assessment->topics.begin(), assessment->topics.end(),
                                                      [](const auto& a, const auto& b) { return a.second < b.second; });
                action << ", starting with '" << weakest->first << "' (mastery " << formatPercent(weakest->second, 0)
                       << ")";
            }
            action << ": " << formatMinutes(entry.allocated) << ".";
            plan.actions.push_back(PreparationAction{assessment->id, action.str(), entry.allocated});
        }

        std::ostringstream consequence;
        consequence << "Expected score on '" << assessment->title << "' moves from "
                    << formatPercent(entry.baseScoreFraction) << " to " << formatPercent(entry.scoreFraction)
                    << ", worth " << formatNumber(entry.courseGradePoints) << " course-grade points at a "
                    << formatPercent(entry.effectiveWeightPercent / 100.0) << " effective weight.";
        plan.consequences.push_back(AcademicConsequence{assessment->id, consequence.str(), entry.courseGradePoints});

        const core::Duration unallocated =
            maximum > entry.allocated ? maximum - entry.allocated : core::Duration::zero();
        if (!unallocated.isZero() || entry.allocated.isZero()) {
            std::ostringstream risk;
            risk << "'" << assessment->title << "': " << formatMinutes(unallocated)
                 << " of estimated preparation remains unfunded";
            if (entry.nextMarginal > 0.0) {
                risk << "; the next block is worth " << formatNumber(entry.nextMarginal) << " course-grade points";
            }
            risk << ".";
            plan.residualRisks.push_back(
                ResidualRisk{assessment->id, risk.str(), unallocated, entry.effectiveWeightPercent});
        }

        std::string recovery;
        bool available = false;
        switch (assessment->recoveryAvailability) {
        case core::Availability::Known:
        case core::Availability::Derived:
        case core::Availability::Estimated:
            available = true;
            recovery = "A recovery/retake policy is recorded for '" + assessment->title +
                       "'; preparation now competes with future recovery effort and is not double counted.";
            break;
        case core::Availability::NotApplicable:
            recovery = "No recovery applies to '" + assessment->title + "'; under-preparation is final.";
            break;
        default:
            recovery =
                "The recovery policy for '" + assessment->title + "' is unknown; this plan does not rely on a retake.";
            break;
        }
        plan.recoveryOpportunities.push_back(RecoveryOpportunity{assessment->id, recovery, available});
    }

    // Shared learning topics: one entry per topic, with every assessment that
    // draws on it, so overlapping preparation is visible instead of duplicated.
    std::map<std::string, std::pair<double, std::vector<std::string>>> topicMap;
    for (const auto& assessment : request.assessments) {
        for (const auto& topic : assessment.topics) {
            auto& slot = topicMap[topic.first];
            slot.first = slot.second.empty() ? topic.second : std::min(slot.first, topic.second);
            slot.second.push_back(assessment.id);
        }
    }
    for (const auto& [topic, value] : topicMap) {
        plan.learningTopics.push_back(LearningTopicLink{topic, value.first, value.second});
    }

    // Feasibility verdict.
    if (plan.status == core::SolverStatus::InvalidInput) {
        plan.feasibility = PreparationFeasibility::Infeasible;
    } else if (request.assessments.empty()) {
        plan.feasibility = PreparationFeasibility::Feasible;
    } else if (allocatedTotal.isZero() && !demandTotal.isZero()) {
        plan.feasibility = PreparationFeasibility::Infeasible;
    } else if (demandTotal > request.availableTime) {
        plan.feasibility = PreparationFeasibility::FeasibleWithShortfall;
    } else {
        bool anyKnown = false;
        for (const auto& assessment : request.assessments) {
            anyKnown = anyKnown || assessment.weightAvailability == core::Availability::Known ||
                       assessment.weightAvailability == core::Availability::Derived;
        }
        plan.feasibility =
            anyKnown ? PreparationFeasibility::Feasible : PreparationFeasibility::InsufficientInformation;
    }

    // Suggested session placement: real blocks of the requested increment, no
    // longer than an hour, ordered by hard deadline when one is recorded.
    std::vector<const PreparationAllocation*> funded;
    for (const auto& entry : plan.entries) {
        if (!entry.allocated.isZero()) {
            funded.push_back(&entry);
        }
    }
    std::sort(funded.begin(), funded.end(), [&findAssessment](const auto* a, const auto* b) {
        const PreparationAssessment* left = findAssessment(a->assessmentId);
        const PreparationAssessment* right = findAssessment(b->assessmentId);
        const bool leftHas = left != nullptr && left->deadline.has_value();
        const bool rightHas = right != nullptr && right->deadline.has_value();
        if (leftHas != rightHas) {
            return leftHas;
        }
        if (leftHas && rightHas && *left->deadline != *right->deadline) {
            return *left->deadline < *right->deadline;
        }
        return a->assessmentId < b->assessmentId;
    });
    for (const PreparationAllocation* entry : funded) {
        const PreparationAssessment* assessment = findAssessment(entry->assessmentId);
        core::Duration remaining = entry->allocated;
        int block = 1;
        while (!remaining.isZero() && block <= 8) {
            const double minutes = std::min(60.0, remaining.minutes());
            std::ostringstream rationale;
            rationale << "Block " << block << " of " << formatMinutes(entry->allocated);
            if (assessment != nullptr && assessment->deadline.has_value()) {
                rationale << " before the recorded deadline";
            } else {
                rationale << " in the earliest free window (no deadline recorded)";
            }
            plan.suggestedSessions.push_back(
                SuggestedSession{entry->assessmentId, core::Duration::fromMinutes(minutes), rationale.str()});
            remaining = remaining - core::Duration::fromMinutes(minutes);
            ++block;
        }
    }
}

} // namespace

PreparationPlan planPreparation(const PreparationRequest& request)
{
    PreparationPlan plan = planCore(request);
    if (plan.status == core::SolverStatus::InvalidInput) {
        return plan;
    }
    describePlan(plan, request);

    // Sensitivity beyond the weight thresholds: re-run the same formulation
    // with a different budget and with a lower score ceiling, and report what
    // actually moved. Small inputs only, so the extra solver runs stay cheap.
    if (!request.assessments.empty() && request.assessments.size() <= 8) {
        const auto compare = [&plan](const PreparationRequest& probe, const std::string& assumption, double from,
                                     double to) {
            const PreparationPlan alternative = planCore(probe);
            if (alternative.status == core::SolverStatus::InvalidInput) {
                return;
            }
            std::map<std::string, core::Duration> before;
            for (const auto& entry : plan.entries) {
                before[entry.assessmentId] = entry.allocated;
            }
            std::ostringstream outcome;
            bool changed = false;
            for (const auto& entry : alternative.entries) {
                if (before[entry.assessmentId] != entry.allocated) {
                    changed = true;
                    outcome << entry.assessmentId << " " << formatMinutes(before[entry.assessmentId]) << " -> "
                            << formatMinutes(entry.allocated) << "; ";
                }
            }
            plan.sensitivity.push_back(
                PreparationSensitivity{assumption, from, to, changed ? outcome.str() : "allocation unchanged"});
        };

        {
            PreparationRequest probe = request;
            probe.availableTime = core::Duration::fromMinutes(request.availableTime.minutes() * 1.25);
            compare(probe, "available preparation time", request.availableTime.minutes(),
                    probe.availableTime.minutes());
        }
        {
            PreparationRequest probe = request;
            probe.availableTime = core::Duration::fromMinutes(request.availableTime.minutes() * 0.75);
            compare(probe, "available preparation time", request.availableTime.minutes(),
                    probe.availableTime.minutes());
        }
        {
            PreparationRequest probe = request;
            for (auto& assessment : probe.assessments) {
                assessment.curve.maxScore = std::max(
                    assessment.curve.baseScore,
                    assessment.curve.baseScore + (assessment.curve.maxScore - assessment.curve.baseScore) * 0.8);
            }
            compare(probe, "attainable score ceiling", 100.0, 80.0);
        }
    }

    return plan;
}

std::vector<PreparationFrontierPoint> preparationFrontier(const PreparationRequest& request,
                                                          core::Duration maximumBudget, core::Duration step,
                                                          const std::function<bool()>& cancelled,
                                                          const std::function<void(double)>& progress)
{
    std::vector<PreparationFrontierPoint> points;
    if (step.isZero() || step.isNegative() || maximumBudget.isNegative()) {
        return points;
    }
    const auto total = static_cast<double>(maximumBudget.seconds()) / static_cast<double>(step.seconds()) + 1.0;
    for (core::Duration budget{}; budget <= maximumBudget; budget += step) {
        if (cancelled && cancelled()) {
            break;
        }
        PreparationRequest probe = request;
        probe.availableTime = budget;
        const PreparationPlan plan = planCore(probe);
        PreparationFrontierPoint point;
        point.budget = budget;
        point.objectiveValue = plan.objectiveValue;
        point.solved = plan.status != core::SolverStatus::InvalidInput;
        double nextMarginal = 0.0;
        for (const auto& entry : plan.entries) {
            point.allocatedTotal += entry.allocated;
            nextMarginal = std::max(nextMarginal, entry.nextMarginal);
        }
        point.nextMarginal = nextMarginal;
        points.push_back(point);
        if (progress && total > 0.0) {
            progress(std::min(1.0, static_cast<double>(points.size()) / total));
        }
    }
    return points;
}

} // namespace equilorien::application
