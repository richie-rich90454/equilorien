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

double resolvedWeight(
    const PreparationAssessment& assessment,
    const PreparationRequest& request,
    std::vector<std::string>& assumptions)
{
    const bool known = assessment.weightAvailability == core::Availability::Known
        || assessment.weightAvailability == core::Availability::Derived;
    if (known) {
        return assessment.courseWeightPercent;
    }
    assumptions.push_back(
        "Effective course weight for '" + assessment.title + "' is unknown; "
        + formatNumber(request.defaultWeightPercent) + "% was assumed for this preliminary allocation.");
    return request.defaultWeightPercent;
}

} // namespace

PreparationPlan planPreparation(const PreparationRequest& request)
{
    PreparationPlan plan;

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
    for (const auto& assessment : request.assessments) {
        weights[assessment.id] = resolvedWeight(assessment, request, plan.assumptions);
    }

    allocation::AllocationProblem problem;
    problem.budget = request.availableTime;
    problem.objectiveId = "maximize-course-grade-improvement";
    for (const auto& assessment : request.assessments) {
        core::Duration maximum = assessment.estimatedPreparation;
        if (maximum.isZero()) {
            maximum = core::Duration::fromMinutes(std::max(15.0, assessment.curve.minutesToMax));
        }
        problem.candidates.push_back(allocation::AllocationCandidate{
            assessment.id,
            assessment.title,
            "academic",
            "",
            core::Duration{},
            maximum,
            request.increment,
            false,
            1.0});
    }

    const auto assessmentById = [&request](const std::string& id) -> const PreparationAssessment* {
        const auto found = std::find_if(
            request.assessments.begin(),
            request.assessments.end(),
            [&](const PreparationAssessment& assessment) { return assessment.id == id; });
        return found == request.assessments.end() ? nullptr : &*found;
    };

    const auto benefit = [&assessmentById, &weights](const allocation::AllocationCandidate& candidate,
                                                    core::Duration effort) {
        const PreparationAssessment* assessment = assessmentById(candidate.id);
        if (assessment == nullptr) {
            return 0.0;
        }
        const double base = academics::scoreAt(assessment->curve, 0.0);
        return (academics::scoreAt(assessment->curve, effort.minutes()) - base) * weights.at(candidate.id);
    };

    allocation::AllocationResult result = allocation::solveDynamicProgram(problem, benefit);
    if (result.status == core::SolverStatus::NoFeasibleWithinLimit) {
        result = allocation::solveMarginal(problem, benefit);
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

    double bestMarginal = 0.0;
    for (const auto& assessment : request.assessments) {
        const core::Duration given = allocated[assessment.id];
        const double next = academics::marginalBenefit(
                                assessment.curve,
                                given.minutes(),
                                request.increment.minutes())
            * weights[assessment.id];
        bestMarginal = std::max(bestMarginal, next);

        PreparationAllocation entry;
        entry.assessmentId = assessment.id;
        entry.allocated = given;
        entry.baseScoreFraction = academics::scoreAt(assessment.curve, 0.0);
        entry.scoreFraction = academics::scoreAt(assessment.curve, given.minutes());
        entry.courseGradePoints = (entry.scoreFraction - entry.baseScoreFraction) * weights[assessment.id];
        entry.nextMarginal = next;
        plan.entries.push_back(entry);
    }

    // Weight threshold at which an unfunded assessment would start competing.
    // This is a local linearization under the other current assumptions.
    if (bestMarginal > 1e-12) {
        for (const auto& assessment : request.assessments) {
            if (!allocated[assessment.id].isZero()) {
                continue;
            }
            const double gain =
                academics::scoreAt(assessment.curve, request.increment.minutes())
                - academics::scoreAt(assessment.curve, 0.0);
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
        const double next = academics::marginalBenefit(assessment.curve, given.minutes(), request.increment.minutes())
            * weights[assessment.id];
        const bool competitive = !given.isZero() || (bestMarginal > 1e-12 && next >= 0.5 * bestMarginal);
        if (!competitive) {
            continue;
        }
        if (assessment.weightAvailability == core::Availability::Unknown
            || assessment.weightAvailability == core::Availability::Defaulted) {
            plan.missingInformationPrompts.push_back(
                "The effective course weight of '" + assessment.title
                + "' is not known; specifying it would improve this allocation.");
        }
        if (assessment.recoveryAvailability == core::Availability::Unknown) {
            plan.missingInformationPrompts.push_back(
                "Whether '" + assessment.title
                + "' can be retaken is unknown; a recovery policy changes the consequence of under-preparing, "
                  "not the assessment's weight.");
        }
    }

    core::Duration demand{};
    for (const auto& candidate : problem.candidates) {
        demand += candidate.maximum;
    }
    if (demand > request.availableTime) {
        plan.sacrificeNotes.push_back(
            "Estimated preparation demand (" + formatMinutes(demand) + ") exceeds available time ("
            + formatMinutes(request.availableTime) + "); shortfall "
            + formatMinutes(demand - request.availableTime) + ".");
        std::vector<std::pair<double, std::string>> unfulfilled;
        for (const auto& assessment : request.assessments) {
            const auto candidate = std::find_if(
                problem.candidates.begin(),
                problem.candidates.end(),
                [&](const allocation::AllocationCandidate& c) { return c.id == assessment.id; });
            if (candidate == problem.candidates.end()) {
                continue;
            }
            const core::Duration missing = candidate->maximum - allocated[assessment.id];
            if (missing.isNegative() || missing.isZero()) {
                continue;
            }
            unfulfilled.emplace_back(
                missing.minutes() * weights[assessment.id],
                "'" + assessment.title + "': " + formatMinutes(missing) + " of estimated preparation unfulfilled");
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
        stream << alternative.label << ": objective " << formatNumber(alternativeResult.objectiveValue)
               << " (" << core::toString(alternativeResult.status) << ")";
        plan.alternativeSummaries.push_back(stream.str());
    }

    return plan;
}

} // namespace equilorien::application
