#include "Application/PlanningPipeline.h"

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::application {

namespace {

constexpr const char* kActivityPrefix = "prep:";
constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

void hashText(std::uint64_t& hash, std::string_view text)
{
    for (const char c : text) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
        hash *= kFnvPrime;
    }
    hash ^= 0x1fULL;
    hash *= kFnvPrime;
}

void hashNumber(std::uint64_t& hash, double value)
{
    std::ostringstream stream;
    stream << std::setprecision(17) << value;
    hashText(hash, stream.str());
}

void hashInt(std::uint64_t& hash, std::int64_t value) { hashText(hash, std::to_string(value)); }

void hashInstant(std::uint64_t& hash, core::Instant instant) { hashInt(hash, instant.time_since_epoch().count()); }

void hashInterval(std::uint64_t& hash, const core::Interval& interval)
{
    hashInstant(hash, interval.begin());
    hashInstant(hash, interval.end());
}

void hashCurve(std::uint64_t& hash, const academics::PreparationCurve& curve)
{
    hashInt(hash, static_cast<std::int64_t>(curve.kind));
    hashNumber(hash, curve.baseScore);
    hashNumber(hash, curve.maxScore);
    hashNumber(hash, curve.minutesToMax);
    hashNumber(hash, curve.diminishingTauMinutes);
    hashNumber(hash, curve.thresholdMinutes);
    hashNumber(hash, curve.thresholdPreScore);
    hashNumber(hash, curve.thresholdPostScore);
    for (const auto& point : curve.controlPoints) {
        hashNumber(hash, point.minutes);
        hashNumber(hash, point.score);
    }
}

std::string activityIdFor(const std::string& assessmentId) { return kActivityPrefix + assessmentId; }

std::string assessmentIdFor(const std::string& activityId)
{
    if (activityId.rfind(kActivityPrefix, 0) != 0) {
        return {};
    }
    return activityId.substr(std::string(kActivityPrefix).size());
}

std::string formatMinutes(core::Duration duration)
{
    std::ostringstream stream;
    stream << duration.minutes() << " min";
    return stream.str();
}

std::map<std::string, core::Duration> allocatedById(const PreparationPlan& allocation)
{
    std::map<std::string, core::Duration> allocated;
    for (const auto& entry : allocation.entries) {
        allocated[entry.assessmentId] = entry.allocated;
    }
    return allocated;
}

scheduling::SchedulingInput buildSchedulingInput(const PlanningPipelineRequest& request,
                                                 const PreparationPlan& allocation)
{
    scheduling::SchedulingInput input = request.schedule;
    input.minimumWindowLength =
        input.minimumWindowLength.isZero() ? request.minimumSessionLength : input.minimumWindowLength;

    for (const auto& entry : allocation.entries) {
        if (entry.allocated.isZero()) {
            continue;
        }
        const auto assessment =
            std::find_if(request.preparation.assessments.begin(), request.preparation.assessments.end(),
                         [&](const PreparationAssessment& candidate) { return candidate.id == entry.assessmentId; });

        scheduling::Activity activity;
        activity.id = activityIdFor(entry.assessmentId);
        activity.responsibilityId = entry.assessmentId;
        activity.title = assessment == request.preparation.assessments.end() ? entry.assessmentId : assessment->title;
        activity.remainingEffort = entry.allocated;
        activity.minSessionLength = request.minimumSessionLength;
        activity.participantIds = request.participantIds;
        activity.requiredResourceIds = request.requiredResourceIds;
        const auto deadline = request.deadlines.find(entry.assessmentId);
        if (deadline != request.deadlines.end()) {
            activity.deadline = deadline->second;
        }
        input.activities.push_back(std::move(activity));
    }
    return input;
}

// Drops work that could not be placed from the allocation request so that the
// next allocation spends the time where it can actually be scheduled. Returns
// the removed work, and false when nothing changed.
bool revisePreparation(PreparationRequest& preparation, const PreparationPlan& allocation, const scheduling::Plan& plan,
                       std::vector<scheduling::UnallocatedActivity>& removed)
{
    const auto allocated = allocatedById(allocation);
    bool changed = false;
    for (const auto& unallocated : plan.unallocated) {
        const std::string assessmentId = assessmentIdFor(unallocated.activityId);
        if (assessmentId.empty()) {
            continue;
        }
        const auto found =
            std::find_if(preparation.assessments.begin(), preparation.assessments.end(),
                         [&](const PreparationAssessment& assessment) { return assessment.id == assessmentId; });
        if (found == preparation.assessments.end()) {
            continue;
        }
        const auto given = allocated.find(assessmentId);
        const core::Duration scheduled =
            given == allocated.end() ? core::Duration::zero() : given->second - unallocated.remaining;
        const core::Duration capped = scheduled.isNegative() ? core::Duration::zero() : scheduled;
        if (capped < found->estimatedPreparation) {
            removed.push_back(scheduling::UnallocatedActivity{
                unallocated.activityId, found->estimatedPreparation - capped,
                "removed from the allocation request after scheduling could not place it"});
            found->estimatedPreparation = capped;
            changed = true;
        }
    }
    return changed;
}

void appendEvidence(PlanningPipelineResult& result)
{
    auto& trace = result.evidence;
    trace.decisionId = "planning-pipeline";
    trace.selectedAction = result.executable ? "validated schedule" : "no executable schedule";
    trace.solutionStatus = core::toString(result.status);
    trace.objective = explanations::ObjectiveEvidence{result.allocation.objectiveLabel.empty()
                                                          ? "maximize expected course-grade improvement"
                                                          : result.allocation.objectiveLabel,
                                                      result.allocation.objectiveValue, "objective units"};

    for (const auto& entry : result.allocation.entries) {
        std::ostringstream value;
        value << formatMinutes(entry.allocated) << ", grade points +" << entry.courseGradePoints;
        trace.evidence.push_back(explanations::EvidenceItem{entry.assessmentId, value.str(), "allocation", "minutes"});
    }
    trace.evidence.push_back(explanations::EvidenceItem{
        "scheduled-sessions", std::to_string(result.schedule.sessions.size()), "scheduling", "sessions"});
    trace.evidence.push_back(
        explanations::EvidenceItem{"soft-cost", std::to_string(result.schedule.softCost), "scheduling", "penalty"});
    trace.evidence.push_back(explanations::EvidenceItem{"input-snapshot", result.inputSnapshotHash, "derived", "hash"});
    trace.evidence.push_back(
        explanations::EvidenceItem{"revisions", std::to_string(result.revisions), "pipeline", "iterations"});

    for (const auto& unallocated : result.remaining) {
        trace.evidence.push_back(explanations::EvidenceItem{
            "unallocated:" + unallocated.activityId,
            formatMinutes(unallocated.remaining) + " (" + unallocated.reason + ")", "scheduling", "minutes"});
    }
    for (const auto& issue : result.validation.issues) {
        const char* severity = issue.severity == scheduling::IssueSeverity::Error     ? "error"
                               : issue.severity == scheduling::IssueSeverity::Warning ? "warning"
                                                                                      : "info";
        trace.evidence.push_back(explanations::EvidenceItem{
            std::string("validation:") + issue.code,
            std::string(severity) + " " + issue.message + (issue.entityId.empty() ? "" : " [" + issue.entityId + "]"),
            "validation", ""});
    }
    for (const auto& assumption : result.allocation.assumptions) {
        trace.evidence.push_back(explanations::EvidenceItem{"assumption", assumption, "model assumption", ""});
    }
    for (const auto& note : result.allocation.sacrificeNotes) {
        trace.evidence.push_back(explanations::EvidenceItem{"sacrifice", note, "allocation", ""});
    }
    trace.limitations.push_back(explanations::Limitation{
        "Scheduling placement is a deterministic greedy heuristic; a complete schedule is not a proof of global "
        "optimality."});
    if (!result.allocation.weightThresholds.empty()) {
        for (const auto& threshold : result.allocation.weightThresholds) {
            std::ostringstream value;
            value << "would start receiving effort at course weight " << threshold.second << "%";
            trace.sensitivity.push_back(explanations::SensitivityNote{threshold.first, value.str(), "allocation"});
        }
    }
}

} // namespace

std::string planningSnapshotHash(const PlanningPipelineRequest& request)
{
    std::uint64_t hash = kFnvOffset;
    hashText(hash, kPlanningModelVersion);

    std::vector<const PreparationAssessment*> assessments;
    assessments.reserve(request.preparation.assessments.size());
    for (const auto& assessment : request.preparation.assessments) {
        assessments.push_back(&assessment);
    }
    std::sort(assessments.begin(), assessments.end(), [](const auto* a, const auto* b) { return a->id < b->id; });
    for (const auto* assessment : assessments) {
        hashText(hash, assessment->id);
        hashText(hash, assessment->title);
        hashNumber(hash, assessment->courseWeightPercent);
        hashInt(hash, static_cast<std::int64_t>(assessment->weightAvailability));
        hashInt(hash, static_cast<std::int64_t>(assessment->recoveryAvailability));
        hashInt(hash, assessment->estimatedPreparation.seconds());
        hashCurve(hash, assessment->curve);
        hashNumber(hash, assessment->importance);
        if (assessment->currentGradeFraction) {
            hashNumber(hash, *assessment->currentGradeFraction);
        }
        if (assessment->targetGradeFraction) {
            hashNumber(hash, *assessment->targetGradeFraction);
        }
        if (assessment->baselineImprovement) {
            hashNumber(hash, *assessment->baselineImprovement);
        }
        if (assessment->recoveryProbability) {
            hashNumber(hash, *assessment->recoveryProbability);
        }
        for (const auto& topic : assessment->topics) {
            hashText(hash, topic.first);
            hashNumber(hash, topic.second);
        }
        if (assessment->deadline) {
            hashInstant(hash, *assessment->deadline);
        }
        if (assessment->minimumGradeFraction) {
            hashNumber(hash, *assessment->minimumGradeFraction);
        }
        hashInt(hash, assessment->protectedPreparation.seconds());
    }
    hashInt(hash, static_cast<std::int64_t>(request.preparation.objective));
    hashInt(hash, request.preparation.availableTime.seconds());
    hashInt(hash, request.preparation.increment.seconds());
    hashNumber(hash, request.preparation.defaultWeightPercent);

    hashInterval(hash, request.schedule.horizon);
    std::vector<core::Interval> windows = request.schedule.availabilityWindows;
    std::sort(windows.begin(), windows.end(), [](const auto& a, const auto& b) {
        if (a.begin() != b.begin()) {
            return a.begin() < b.begin();
        }
        return a.end() < b.end();
    });
    for (const auto& window : windows) {
        hashInterval(hash, window);
    }
    for (const auto& event : request.schedule.fixedEvents) {
        hashText(hash, event.id);
        hashInterval(hash, event.interval);
    }
    for (const auto& locked : request.schedule.lockedEntries) {
        hashText(hash, locked.id);
        hashText(hash, locked.activityId);
        hashInterval(hash, locked.interval);
    }
    for (const auto& protectedWindow : request.schedule.protectedWindows) {
        hashText(hash, protectedWindow.id);
        hashInterval(hash, protectedWindow.interval);
        hashInt(hash, protectedWindow.hard ? 1 : 0);
    }
    for (const auto& activity : request.schedule.activities) {
        hashText(hash, activity.id);
        hashInt(hash, activity.remainingEffort.seconds());
        if (activity.deadline) {
            hashInstant(hash, *activity.deadline);
        }
    }
    for (const auto& deadline : request.deadlines) {
        hashText(hash, deadline.first);
        hashInstant(hash, deadline.second);
    }
    for (const auto& participant : request.participantIds) {
        hashText(hash, participant);
    }
    for (const auto& resource : request.requiredResourceIds) {
        hashText(hash, resource);
    }
    hashInt(hash, request.minimumSessionLength.seconds());

    std::ostringstream stream;
    stream << std::hex << std::setw(16) << std::setfill('0') << hash;
    return stream.str();
}

PlanningPipelineResult runPlanningPipeline(const PlanningPipelineRequest& request)
{
    PlanningPipelineResult result;
    result.inputSnapshotHash = planningSnapshotHash(request);

    if (request.schedule.horizon.isUnbounded() || request.schedule.horizon.isEmpty()) {
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "the planning horizon must be a bounded, non-empty interval";
        appendEvidence(result);
        return result;
    }
    if (request.maxRevisionIterations < 0) {
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "the revision budget must not be negative";
        appendEvidence(result);
        return result;
    }

    PreparationRequest preparation = request.preparation;
    std::vector<scheduling::UnallocatedActivity> removed;
    bool invalid = false;
    const auto cancelled = [&request] { return request.cancelled && request.cancelled(); };
    const auto report = [&request](double fraction, const std::string& detail) {
        if (request.progress) {
            request.progress(fraction, detail);
        }
    };

    if (cancelled()) {
        result.status = core::SolverStatus::Cancelled;
        result.statusDetail = "cancelled before the planning started";
        result.executable = false;
        appendEvidence(result);
        return result;
    }

    while (true) {
        report(0.1, "Allocating preparation time");
        result.allocation = planPreparation(preparation);
        if (result.allocation.status == core::SolverStatus::InvalidInput) {
            result.status = core::SolverStatus::InvalidInput;
            result.statusDetail = result.allocation.statusDetail;
            invalid = true;
            break;
        }
        if (cancelled()) {
            result.status = core::SolverStatus::Cancelled;
            result.statusDetail = "cancelled after the allocation";
            break;
        }

        report(0.5, "Placing the allocated sessions");
        const scheduling::SchedulingInput input = buildSchedulingInput(request, result.allocation);
        auto scheduled = scheduling::buildSchedule(input);
        if (!scheduled) {
            result.status = core::SolverStatus::InvalidInput;
            result.statusDetail = scheduled.error().describe();
            invalid = true;
            break;
        }
        result.schedule = scheduled.take();
        if (cancelled()) {
            result.status = core::SolverStatus::Cancelled;
            result.statusDetail = "cancelled after the scheduling";
            break;
        }
        report(0.8, "Validating the placed plan");
        result.validation = scheduling::validatePlan(input, result.schedule);

        const bool complete = result.schedule.unallocated.empty() && !result.validation.hasErrors();
        if (cancelled()) {
            result.status = core::SolverStatus::Cancelled;
            result.statusDetail = "cancelled after the validation";
            break;
        }
        if (complete || result.revisions >= request.maxRevisionIterations) {
            break;
        }
        if (!revisePreparation(preparation, result.allocation, result.schedule, removed)) {
            break;
        }
        ++result.revisions;
    }

    result.remaining = removed;
    result.remaining.insert(result.remaining.end(), result.schedule.unallocated.begin(),
                            result.schedule.unallocated.end());
    result.executable = !invalid && result.status != core::SolverStatus::Cancelled && !result.validation.hasErrors();
    report(0.95, "Preparing the explanation");

    if (!invalid && result.status != core::SolverStatus::Cancelled) {
        if (!result.remaining.empty()) {
            result.status = result.schedule.status == core::SolverStatus::Infeasible
                                ? core::SolverStatus::Infeasible
                                : core::SolverStatus::NoFeasibleWithinLimit;
            result.statusDetail = "work remains unplaced after the revision budget";
        } else if (!result.validation.hasErrors()) {
            result.status = core::SolverStatus::FeasibleHeuristic;
            result.statusDetail = "schedule placed inside the available windows and passed validation";
        } else {
            result.status = core::SolverStatus::Infeasible;
            result.statusDetail = "the placed schedule failed independent validation";
        }
    }

    appendEvidence(result);
    return result;
}

} // namespace equilorien::application
