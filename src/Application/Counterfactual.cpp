#include "Application/Counterfactual.h"

#include "Scheduling/TimeWindows.h"

#include <algorithm>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace equilorien::application {

namespace {

std::string formatMinutes(core::Duration duration)
{
    std::ostringstream stream;
    stream << duration.minutes() << " min";
    return stream.str();
}

std::string formatNumber(double value)
{
    std::ostringstream stream;
    stream.setf(std::ios::fixed);
    stream.precision(3);
    stream << value;
    return stream.str();
}

std::optional<std::size_t> findAssessment(const std::vector<PreparationAssessment>& assessments, const std::string& id)
{
    for (std::size_t i = 0; i < assessments.size(); ++i) {
        if (assessments[i].id == id) {
            return i;
        }
    }
    return std::nullopt;
}

core::Duration totalRemaining(const PlanningPipelineResult& result)
{
    core::Duration total{};
    for (const auto& entry : result.remaining) {
        total += entry.remaining;
    }
    return total;
}

void addRunEvidence(CounterfactualOutcome& outcome, const char* label, const PlanningPipelineResult& result)
{
    std::ostringstream stream;
    stream << "objective=" << formatNumber(result.allocation.objectiveValue)
           << " status=" << core::toString(result.status) << " sessions=" << result.schedule.sessions.size()
           << " remaining=" << formatMinutes(totalRemaining(result))
           << " executable=" << (result.executable ? "yes" : "no");
    outcome.evidence.push_back(std::string(label) + ": " + stream.str());
}

struct Baseline {
    PlanningPipelineResult result;
    bool valid{false};
};

Baseline baselineOf(const PlanningPipelineRequest& request)
{
    Baseline baseline;
    baseline.result = runPlanningPipeline(request);
    baseline.valid = baseline.result.status != core::SolverStatus::InvalidInput;
    return baseline;
}

void fillBaseline(CounterfactualOutcome& outcome, const Baseline& baseline)
{
    outcome.baselineObjective = baseline.result.allocation.objectiveValue;
    outcome.alternativeObjective = baseline.result.allocation.objectiveValue;
    addRunEvidence(outcome, "baseline", baseline.result);
}

CounterfactualOutcome additionalTime(const PlanningPipelineRequest& request, const CounterfactualQuery& query)
{
    CounterfactualOutcome outcome;
    outcome.operation = query.operation;
    outcome.subject = query.subject;
    const Baseline baseline = baselineOf(request);
    fillBaseline(outcome, baseline);
    if (!baseline.valid) {
        outcome.conclusion = "the baseline request is invalid";
        return outcome;
    }
    const auto index = findAssessment(request.preparation.assessments, query.subject);
    if (!index) {
        outcome.conclusion = "unknown assessment '" + query.subject + "'";
        return outcome;
    }
    outcome.answered = true;

    PlanningPipelineRequest modified = request;
    modified.preparation.availableTime += query.amount;
    modified.preparation.assessments[*index].estimatedPreparation += query.amount;
    const PlanningPipelineResult alternative = runPlanningPipeline(modified);
    addRunEvidence(outcome, "with-extra-time", alternative);

    outcome.status = alternative.status;
    outcome.alternativeObjective = alternative.allocation.objectiveValue;
    outcome.objectiveDelta = alternative.allocation.objectiveValue - baseline.result.allocation.objectiveValue;
    outcome.amount = query.amount;
    outcome.feasible = alternative.executable;
    std::ostringstream conclusion;
    conclusion << "giving " << query.subject << " another " << formatMinutes(query.amount)
               << " changes the objective by " << formatNumber(outcome.objectiveDelta) << " grade points ("
               << formatNumber(outcome.baselineObjective) << " -> " << formatNumber(outcome.alternativeObjective)
               << ")";
    if (!alternative.executable) {
        conclusion << "; the resulting plan is not executable";
    }
    outcome.conclusion = conclusion.str();
    return outcome;
}

CounterfactualOutcome postponementLoss(const PlanningPipelineRequest& request, const CounterfactualQuery& query)
{
    CounterfactualOutcome outcome;
    outcome.operation = query.operation;
    outcome.subject = query.subject;
    const Baseline baseline = baselineOf(request);
    fillBaseline(outcome, baseline);
    if (!baseline.valid) {
        outcome.conclusion = "the baseline request is invalid";
        return outcome;
    }
    if (!findAssessment(request.preparation.assessments, query.subject)) {
        outcome.conclusion = "unknown assessment '" + query.subject + "'";
        return outcome;
    }
    outcome.answered = true;

    const auto deadline = request.deadlines.find(query.subject);
    if (deadline == request.deadlines.end()) {
        outcome.status = baseline.result.status;
        outcome.feasible = baseline.result.executable;
        outcome.conclusion =
            "'" + query.subject + "' has no declared hard deadline, so postponement changes nothing in this model";
        outcome.evidence.push_back("no deadline recorded for the subject; the curve and the allocation are unchanged");
        return outcome;
    }

    PlanningPipelineRequest modified = request;
    modified.deadlines[query.subject] = deadline->second + std::chrono::seconds(query.amount.seconds());
    const PlanningPipelineResult alternative = runPlanningPipeline(modified);
    addRunEvidence(outcome, "postponed", alternative);

    outcome.status = alternative.status;
    outcome.alternativeObjective = alternative.allocation.objectiveValue;
    outcome.objectiveDelta = baseline.result.allocation.objectiveValue - alternative.allocation.objectiveValue;
    const core::Duration lostWork = totalRemaining(alternative) - totalRemaining(baseline.result);
    outcome.amount = lostWork.isNegative() ? core::Duration::zero() : lostWork;
    outcome.feasible = alternative.executable;
    std::ostringstream conclusion;
    conclusion << "postponing '" << query.subject << "' by " << formatMinutes(query.amount) << " loses "
               << formatNumber(outcome.objectiveDelta) << " grade points and leaves " << formatMinutes(outcome.amount)
               << " unplaced";
    if (!alternative.executable) {
        conclusion << "; the postponed plan is not executable";
    }
    outcome.conclusion = conclusion.str();
    return outcome;
}

CounterfactualOutcome minimumTimeToResolve(const PlanningPipelineRequest& request, const CounterfactualQuery& query)
{
    CounterfactualOutcome outcome;
    outcome.operation = query.operation;
    const Baseline baseline = baselineOf(request);
    fillBaseline(outcome, baseline);
    if (!baseline.valid) {
        outcome.conclusion = "the baseline request is invalid";
        return outcome;
    }
    outcome.answered = true;
    if (baseline.result.executable && baseline.result.remaining.empty()) {
        outcome.feasible = true;
        outcome.status = baseline.result.status;
        outcome.conclusion = "there is no conflict to resolve: the baseline plan is complete and valid";
        return outcome;
    }

    core::Duration increment = request.preparation.increment;
    if (increment.isZero() || increment.isNegative()) {
        increment = core::Duration::fromMinutes(15);
    }
    const std::int64_t steps = query.searchLimit.seconds() / increment.seconds();
    for (std::int64_t step = 1; step <= steps; ++step) {
        PlanningPipelineRequest modified = request;
        const core::Duration extra = increment * static_cast<double>(step);
        // Additional time means additional available time, not merely a larger
        // budget: the horizon grows and the added span is offered as available.
        const core::Instant oldEnd = request.schedule.horizon.end();
        modified.schedule.horizon = core::Interval{request.schedule.horizon.begin(), oldEnd + extra.value()};
        if (!request.schedule.availabilityWindows.empty()) {
            modified.schedule.availabilityWindows.push_back(core::Interval{oldEnd, oldEnd + extra.value()});
        }
        modified.preparation.availableTime += extra;
        const PlanningPipelineResult alternative = runPlanningPipeline(modified);
        if (alternative.executable && alternative.remaining.empty()) {
            outcome.feasible = true;
            outcome.status = alternative.status;
            outcome.amount = extra;
            outcome.alternativeObjective = alternative.allocation.objectiveValue;
            outcome.objectiveDelta = alternative.allocation.objectiveValue - baseline.result.allocation.objectiveValue;
            outcome.conclusion = "an additional " + formatMinutes(outcome.amount) +
                                 " of available time resolves the conflict (searched in " + std::to_string(step) +
                                 " steps of " + formatMinutes(increment) + ")";
            addRunEvidence(outcome, "resolved", alternative);
            return outcome;
        }
    }

    outcome.status = baseline.result.status;
    outcome.amount = query.searchLimit;
    outcome.conclusion = "no additional budget up to " + formatMinutes(query.searchLimit) +
                         " resolved the conflict; the limit may be too small or the conflict is not a budget shortage";
    return outcome;
}

CounterfactualOutcome mostInfluential(const PlanningPipelineRequest& request, const CounterfactualQuery&)
{
    CounterfactualOutcome outcome;
    outcome.operation = CounterfactualOperation::MostInfluentialResponsibility;
    const Baseline baseline = baselineOf(request);
    fillBaseline(outcome, baseline);
    if (!baseline.valid) {
        outcome.conclusion = "the baseline request is invalid";
        return outcome;
    }
    if (request.preparation.assessments.empty()) {
        outcome.conclusion = "there are no assessments to compare";
        return outcome;
    }
    outcome.answered = true;

    std::vector<std::string> ids;
    ids.reserve(request.preparation.assessments.size());
    for (const auto& assessment : request.preparation.assessments) {
        ids.push_back(assessment.id);
    }
    std::sort(ids.begin(), ids.end());

    core::Duration increment = request.preparation.increment;
    if (increment.isZero() || increment.isNegative()) {
        increment = core::Duration::fromMinutes(15);
    }

    std::string bestId;
    double bestDelta = -1e300;
    core::SolverStatus bestStatus = baseline.result.status;
    for (const auto& id : ids) {
        const auto index = findAssessment(request.preparation.assessments, id);
        if (!index) {
            continue;
        }
        PlanningPipelineRequest modified = request;
        modified.preparation.availableTime += increment;
        modified.preparation.assessments[*index].estimatedPreparation += increment;
        const PlanningPipelineResult alternative = runPlanningPipeline(modified);
        const double delta = alternative.allocation.objectiveValue - baseline.result.allocation.objectiveValue;
        if (delta > bestDelta + 1e-12 || (delta > bestDelta - 1e-12 && (bestId.empty() || id < bestId))) {
            bestDelta = delta;
            bestId = id;
            bestStatus = alternative.status;
        }
    }

    outcome.subject = bestId;
    outcome.status = bestStatus;
    outcome.objectiveDelta = bestDelta;
    outcome.amount = increment;
    outcome.alternativeObjective = baseline.result.allocation.objectiveValue + bestDelta;
    outcome.feasible = bestDelta > 1e-12;
    outcome.conclusion = "'" + bestId + "' is the responsibility most likely to change the outcome: one more " +
                         formatMinutes(increment) + " block changes the objective by " + formatNumber(bestDelta) +
                         " grade points";
    if (!outcome.feasible) {
        outcome.conclusion = "no responsibility changes the objective by another " + formatMinutes(increment) +
                             " of effort under the current limits";
    }
    return outcome;
}

CounterfactualOutcome targetWithoutProtectedWindow(const PlanningPipelineRequest& request,
                                                   const CounterfactualQuery& query)
{
    CounterfactualOutcome outcome;
    outcome.operation = query.operation;
    outcome.subject = query.protectedWindowId;

    std::size_t index = 0;
    bool found = false;
    for (std::size_t i = 0; i < request.schedule.protectedWindows.size(); ++i) {
        if (request.schedule.protectedWindows[i].id == query.protectedWindowId) {
            index = i;
            found = true;
            break;
        }
    }
    if (!found) {
        outcome.conclusion = "unknown protected window '" + query.protectedWindowId + "'";
        return outcome;
    }
    outcome.answered = true;

    PlanningPipelineRequest unprotected = request;
    unprotected.schedule.protectedWindows.erase(unprotected.schedule.protectedWindows.begin() +
                                                static_cast<std::ptrdiff_t>(index));
    const PlanningPipelineResult without = runPlanningPipeline(unprotected);

    PlanningPipelineRequest protectedRequest = request;
    protectedRequest.schedule.protectedWindows[index].hard = true;
    const PlanningPipelineResult with = runPlanningPipeline(protectedRequest);

    outcome.baselineObjective = without.allocation.objectiveValue;
    outcome.alternativeObjective = with.allocation.objectiveValue;
    outcome.objectiveDelta = with.allocation.objectiveValue - without.allocation.objectiveValue;
    outcome.status = with.status;
    addRunEvidence(outcome, "without-window", without);
    addRunEvidence(outcome, "with-window", with);

    const bool targetMet =
        with.executable && with.remaining.empty() && with.allocation.objectiveValue >= query.targetObjective;
    outcome.feasible = targetMet;
    std::ostringstream conclusion;
    conclusion << "target " << formatNumber(query.targetObjective) << " is "
               << (targetMet ? "achievable" : "not achievable") << " while protecting '" << query.protectedWindowId
               << "' (objective " << formatNumber(with.allocation.objectiveValue) << " with protection, "
               << formatNumber(without.allocation.objectiveValue) << " without)";
    outcome.conclusion = conclusion.str();
    return outcome;
}

CounterfactualOutcome unavoidableWorkload(const PlanningPipelineRequest& request, const CounterfactualQuery&)
{
    CounterfactualOutcome outcome;
    outcome.operation = CounterfactualOperation::UnavoidableWorkload;
    if (request.schedule.horizon.isUnbounded() || request.schedule.horizon.isEmpty()) {
        outcome.conclusion = "the planning horizon must be bounded to compute capacity";
        return outcome;
    }
    outcome.answered = true;

    const scheduling::TimeWindowSet free = scheduling::freeWindows(request.schedule);
    core::Duration demand{};
    core::Duration unavoidable{};
    int withDeadline = 0;
    for (const auto& assessment : request.preparation.assessments) {
        const core::Duration needed = assessment.estimatedPreparation.isZero()
                                          ? core::Duration::fromMinutes(std::max(15.0, assessment.curve.minutesToMax))
                                          : assessment.estimatedPreparation;
        demand += needed;
        const auto deadline = request.deadlines.find(assessment.id);
        if (deadline == request.deadlines.end()) {
            continue;
        }
        ++withDeadline;
        const core::Interval required{request.schedule.horizon.begin(), deadline->second};
        core::Duration capacity{};
        if (!required.isEmpty()) {
            capacity = free.clippedTo(required).totalDuration();
        }
        const core::Duration forced = needed < capacity ? needed : capacity;
        unavoidable += forced;
        std::ostringstream line;
        line << assessment.id << ": need " << formatMinutes(needed) << ", capacity before deadline "
             << formatMinutes(capacity) << ", forced " << formatMinutes(forced);
        outcome.evidence.push_back(line.str());
    }

    const core::Duration avoidable = demand - unavoidable;
    outcome.amount = unavoidable;
    outcome.status = core::SolverStatus::FeasibleHeuristic;
    outcome.feasible = true;
    std::ostringstream conclusion;
    if (withDeadline == 0) {
        conclusion << "no assessment has a hard deadline, so 0 of " << formatMinutes(demand)
                   << " is unavoidable: the whole workload is optional";
    } else {
        conclusion << withDeadline << " assessment(s) have hard deadlines; " << formatMinutes(unavoidable) << " of "
                   << formatMinutes(demand) << " is unavoidable before those deadlines and " << formatMinutes(avoidable)
                   << " is optional";
    }
    outcome.conclusion = conclusion.str();
    outcome.evidence.push_back("definition: work tied to a hard deadline, clipped by the free capacity before it");
    return outcome;
}

} // namespace

const char* toString(CounterfactualOperation operation) noexcept
{
    switch (operation) {
    case CounterfactualOperation::AdditionalTime: return "additional-time";
    case CounterfactualOperation::PostponementLoss: return "postponement-loss";
    case CounterfactualOperation::MinimumTimeToResolveConflict: return "minimum-time-to-resolve";
    case CounterfactualOperation::MostInfluentialResponsibility: return "most-influential-responsibility";
    case CounterfactualOperation::TargetWithoutProtectedWindow: return "target-without-protected-window";
    case CounterfactualOperation::UnavoidableWorkload: return "unavoidable-workload";
    }
    return "unknown";
}

CounterfactualOutcome analyzeCounterfactual(const PlanningPipelineRequest& request, const CounterfactualQuery& query)
{
    switch (query.operation) {
    case CounterfactualOperation::AdditionalTime: return additionalTime(request, query);
    case CounterfactualOperation::PostponementLoss: return postponementLoss(request, query);
    case CounterfactualOperation::MinimumTimeToResolveConflict: return minimumTimeToResolve(request, query);
    case CounterfactualOperation::MostInfluentialResponsibility: return mostInfluential(request, query);
    case CounterfactualOperation::TargetWithoutProtectedWindow: return targetWithoutProtectedWindow(request, query);
    case CounterfactualOperation::UnavoidableWorkload: return unavoidableWorkload(request, query);
    }
    CounterfactualOutcome outcome;
    outcome.conclusion = "unknown counterfactual operation";
    return outcome;
}

} // namespace equilorien::application
