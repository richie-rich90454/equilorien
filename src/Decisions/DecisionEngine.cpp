#include "Decisions/DecisionEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <sstream>

namespace equilorien::decisions {
namespace {

bool usable(core::Availability availability)
{
    return availability != core::Availability::Unknown
        && availability != core::Availability::NotApplicable;
}

int availabilityRank(core::Availability availability)
{
    switch (availability) {
    case core::Availability::Known: return 0;
    case core::Availability::Derived: return 1;
    case core::Availability::Estimated: return 2;
    case core::Availability::Defaulted: return 3;
    case core::Availability::Unknown: return 4;
    case core::Availability::NotApplicable: return 5;
    }
    return 5;
}

core::Availability combine(core::Availability a, core::Availability b)
{
    return availabilityRank(a) >= availabilityRank(b) ? a : b;
}

std::string numberText(double value)
{
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

std::optional<double> overrideFor(
    const DecisionContext& context,
    const std::map<std::string, double>& overrides,
    UncertainDecisionInput::Role role)
{
    for (const UncertainDecisionInput& input : context.uncertainInputs) {
        if (input.role != role) {
            continue;
        }
        const auto found = overrides.find(input.id);
        if (found != overrides.end()) {
            return found->second;
        }
    }
    return std::nullopt;
}

std::optional<core::Duration> effectiveCapacity(
    const DecisionContext& context,
    const std::map<std::string, double>& overrides)
{
    if (const auto override = overrideFor(context, overrides, UncertainDecisionInput::Role::AvailableEffort)) {
        return core::Duration::fromMinutes(std::max(0.0, *override));
    }
    if (context.evaluation.availableEffort) {
        return context.evaluation.availableEffort;
    }
    if (context.availableWindows.empty()) {
        return std::nullopt;
    }

    core::Duration total{};
    for (const core::Interval& window : context.availableWindows) {
        core::Interval effective = window;
        if (!context.evaluation.horizon.isUnbounded()) {
            const auto clipped = window.intersection(context.evaluation.horizon);
            if (!clipped) {
                continue;
            }
            effective = *clipped;
        }
        if (effective.isUnbounded()) {
            // An unbounded window has no finite capacity to compare against.
            return std::nullopt;
        }
        std::vector<core::Interval> pieces{effective};
        for (const core::Interval& blocked : context.commitments) {
            std::vector<core::Interval> next;
            for (const core::Interval& piece : pieces) {
                const auto remaining = piece.subtract(blocked);
                next.insert(next.end(), remaining.begin(), remaining.end());
            }
            pieces = std::move(next);
        }
        for (const core::Interval& blocked : context.protectedTime) {
            std::vector<core::Interval> next;
            for (const core::Interval& piece : pieces) {
                const auto remaining = piece.subtract(blocked);
                next.insert(next.end(), remaining.begin(), remaining.end());
            }
            pieces = std::move(next);
        }
        for (const core::Interval& piece : pieces) {
            total += piece.duration();
        }
    }
    return total;
}

ResolvedInput resolveRemainingEffort(
    const DecisionContext& context,
    const responsibilities::Responsibility& responsibility)
{
    std::vector<InputCandidate> candidates;

    const auto fromMetric = [](InputLevel level,
                               const core::Metric<core::Duration>& metric,
                               const std::string& sourceId) -> InputCandidate {
        InputCandidate candidate;
        candidate.level = level;
        candidate.availability = metric.availability();
        candidate.sourceId = sourceId;
        candidate.unit = metric.provenance().unit.empty() ? "minutes" : metric.provenance().unit;
        candidate.uncertainty = metric.provenance().uncertainty;
        if (metric.hasValue()) {
            candidate.value = metric.value().minutes();
        }
        return candidate;
    };

    candidates.push_back(fromMetric(
        InputLevel::AuthoritativeUserValue, responsibility.remainingEffort, "responsibility.remainingEffort"));

    if (responsibility.estimatedEffort.hasValue()) {
        InputCandidate estimate;
        estimate.level = InputLevel::ExistingConfiguration;
        estimate.value = responsibility.estimatedEffort.value().typical.minutes();
        estimate.availability = responsibility.estimatedEffort.availability();
        estimate.sourceId = "responsibility.estimatedEffort.typical";
        estimate.unit = "minutes";
        candidates.push_back(std::move(estimate));
    }

    const std::string id = responsibility.id.value();
    if (const auto found = context.historicalDurations.find(id); found != context.historicalDurations.end()) {
        candidates.push_back(fromMetric(InputLevel::CredibleHistory, found->second, "historical-duration:" + id));
    }

    const std::string inputId = "remaining-effort:" + id;
    if (const auto found = context.approvedPresets.find(inputId); found != context.approvedPresets.end()) {
        InputCandidate preset = found->second;
        preset.level = InputLevel::ApprovedPreset;
        candidates.push_back(std::move(preset));
    }

    if (context.allowBuiltInAssumptions) {
        InputCandidate assumption;
        assumption.level = InputLevel::BuiltInAssumption;
        assumption.value = 30.0;
        assumption.availability = core::Availability::Defaulted;
        assumption.sourceId = "built-in: open responsibility default";
        assumption.unit = "minutes";
        candidates.push_back(std::move(assumption));
    }

    return resolveMinimumInput(inputId, std::move(candidates));
}

ConsequenceEvaluation evaluateConsequence(
    const DecisionContext& context,
    const responsibilities::Responsibility& responsibility,
    const ActionOption& action)
{
    const auto found = context.deadlineConsequences.find(responsibility.id.value());
    if (found == context.deadlineConsequences.end()) {
        ConsequenceEvaluation evaluation;
        evaluation.availability = core::Availability::Unknown;
        evaluation.explanation = "no deadline consequence model declared";
        return evaluation;
    }

    std::optional<core::Instant> completion;
    if (!action.effortNow.isZero() || !action.elapsedTime.isZero()) {
        completion = context.now + (action.effortNow.value() + action.elapsedTime.value());
    }
    return evaluateDeadlineConsequence(found->second, completion);
}

bool preferAlternative(const DecisionAlternative& a, const DecisionAlternative& b)
{
    if (a.feasible != b.feasible) {
        return a.feasible;
    }
    if (a.respectsProtectedRequirements != b.respectsProtectedRequirements) {
        return a.respectsProtectedRequirements;
    }
    if (a.objectiveValue && b.objectiveValue) {
        if (std::fabs(*a.objectiveValue - *b.objectiveValue) > 1e-9) {
            return *a.objectiveValue > *b.objectiveValue;
        }
    } else if (a.objectiveValue.has_value() != b.objectiveValue.has_value()) {
        return a.objectiveValue.has_value();
    }
    if (a.totalEffortNow != b.totalEffortNow) {
        return a.totalEffortNow < b.totalEffortNow;
    }
    return a.id < b.id;
}

std::vector<std::string> paretoAlternativeIds(const std::vector<DecisionAlternative>& alternatives)
{
    std::vector<std::size_t> eligible;
    for (std::size_t i = 0; i < alternatives.size(); ++i) {
        if (alternatives[i].feasible && alternatives[i].respectsProtectedRequirements) {
            eligible.push_back(i);
        }
    }
    if (eligible.empty()) {
        return {};
    }

    const bool allObjective = std::all_of(eligible.begin(), eligible.end(), [&](std::size_t i) {
        return alternatives[i].objectiveValue.has_value();
    });

    std::vector<std::vector<double>> vectors;
    vectors.reserve(eligible.size());
    for (const std::size_t i : eligible) {
        const DecisionAlternative& alternative = alternatives[i];
        std::vector<double> vector;
        if (allObjective) {
            vector.push_back(*alternative.objectiveValue);
        }
        vector.push_back(-alternative.totalEffortNow.minutes());
        vector.push_back(-alternative.totalElapsedTime.minutes());
        vectors.push_back(std::move(vector));
    }

    std::vector<std::string> front;
    for (std::size_t i = 0; i < vectors.size(); ++i) {
        bool dominated = false;
        for (std::size_t j = 0; j < vectors.size() && !dominated; ++j) {
            if (i == j) {
                continue;
            }
            bool noWorse = true;
            bool strictlyBetter = false;
            for (std::size_t k = 0; k < vectors[i].size(); ++k) {
                if (vectors[j][k] < vectors[i][k] - 1e-9) {
                    noWorse = false;
                    break;
                }
                if (vectors[j][k] > vectors[i][k] + 1e-9) {
                    strictlyBetter = true;
                }
            }
            dominated = noWorse && strictlyBetter;
        }
        if (!dominated) {
            front.push_back(alternatives[eligible[i]].id);
        }
    }
    return front;
}

} // namespace

const char* toString(ActionKind kind) noexcept
{
    switch (kind) {
    case ActionKind::CompleteNow: return "complete now";
    case ActionKind::Split: return "split";
    case ActionKind::MinimumRequiredPortion: return "minimum required portion";
    case ActionKind::Delegate: return "delegate";
    case ActionKind::RequestExtension: return "request extension";
    case ActionKind::RescheduleCompetingCommitment: return "reschedule competing commitment";
    case ActionKind::DoNothing: return "do nothing";
    }
    return "unknown action";
}

DecisionEngine::DecisionEngine(
    const BenefitModel& benefit,
    const DurationModel& duration,
    const RecoveryModel* recovery)
    : benefit_(benefit), duration_(duration), recovery_(recovery)
{
}

DecisionResult DecisionEngine::evaluate(
    const DecisionContext& context,
    const std::vector<ResponsibilityDecision>& decisions) const
{
    return evaluateInternal(context, decisions, {}, true);
}

DecisionResult DecisionEngine::evaluateInternal(
    const DecisionContext& context,
    const std::vector<ResponsibilityDecision>& decisions,
    const std::map<std::string, double>& overrides,
    bool withValueOfInformation) const
{
    DecisionResult result;
    result.objectiveId = context.evaluation.objectiveId;

    if (context.maxCombinations == 0) {
        result.status = core::SolverStatus::InvalidInput;
        result.statusDetail = "maxCombinations must be positive";
        return result;
    }
    std::set<std::string> responsibilityIds;
    for (const ResponsibilityDecision& decision : decisions) {
        if (decision.actions.empty()) {
            result.status = core::SolverStatus::InvalidInput;
            result.statusDetail = "responsibility has no declared actions";
            return result;
        }
        if (!decision.responsibility.id.value().empty()
            && !responsibilityIds.insert(decision.responsibility.id.value()).second) {
            result.status = core::SolverStatus::InvalidInput;
            result.statusDetail = "duplicate responsibility id";
            return result;
        }
        std::set<std::string> actionIds;
        for (const ActionOption& action : decision.actions) {
            if (action.id.empty() || !actionIds.insert(action.id).second) {
                result.status = core::SolverStatus::InvalidInput;
                result.statusDetail = "action ids must be non-empty and unique within a responsibility";
                return result;
            }
        }
    }

    const std::optional<core::Duration> capacity = effectiveCapacity(context, overrides);
    const bool capacityKnown = capacity.has_value();

    const auto evaluateCombination = [&](const std::vector<std::size_t>& choice) {
        DecisionAlternative alternative;
        std::vector<double> contributions;
        bool comparable = true;
        std::string commonUnit;
        core::Availability availability = core::Availability::Known;

        for (std::size_t index = 0; index < decisions.size(); ++index) {
            const ResponsibilityDecision& decision = decisions[index];
            const ActionOption& action = decision.actions[choice[index]];
            const responsibilities::Responsibility& responsibility = decision.responsibility;

            ActionOutcome outcome;
            outcome.responsibilityId = responsibility.id.value();
            outcome.actionId = action.id;
            outcome.kind = action.kind;
            outcome.effortNow = action.effortNow;
            outcome.deferredEffort = action.deferredEffort;
            outcome.elapsedTime = action.elapsedTime;
            outcome.remainingEffort = resolveRemainingEffort(context, responsibility);

            outcome.benefit = benefit_.evaluate(
                responsibility, EffortAllocation{action.effortNow, action.id}, context.evaluation);
            if (!std::isfinite(outcome.benefit.expectedValue)) {
                outcome.benefit.availability = core::Availability::Unknown;
                outcome.notes.push_back("benefit model returned a non-finite value; treated as unknown");
            }
            if (const auto efficiency =
                    overrideFor(context, overrides, UncertainDecisionInput::Role::PreparationEfficiency);
                efficiency && usable(outcome.benefit.availability)) {
                const double factor = std::max(0.0, *efficiency);
                outcome.benefit.expectedValue *= factor;
                if (outcome.benefit.lowerBound) {
                    *outcome.benefit.lowerBound *= factor;
                }
                if (outcome.benefit.upperBound) {
                    *outcome.benefit.upperBound *= factor;
                }
                outcome.benefit.basis += "; scaled by uncertain preparation efficiency " + numberText(factor);
            }

            outcome.duration = duration_.estimate(responsibility, context.evaluation);
            outcome.consequence = evaluateConsequence(context, responsibility, action);

            if (recovery_ != nullptr && !action.recoveryOptionId.empty()) {
                const std::vector<RecoveryOption> options = recovery_->enumerate(responsibility, context.evaluation);
                const auto found = std::find_if(options.begin(), options.end(), [&](const RecoveryOption& option) {
                    return option.id == action.recoveryOptionId;
                });
                if (found == options.end()) {
                    outcome.notes.push_back("declared recovery option '" + action.recoveryOptionId + "' was not found");
                } else {
                    RecoveryOption applied = *found;
                    if (const auto probability =
                            overrideFor(context, overrides, UncertainDecisionInput::Role::RecoveryAvailability);
                        probability) {
                        if (*probability < 0.5) {
                            applied.expectedScore = std::nullopt;
                            applied.availability = core::Availability::Unknown;
                        }
                        outcome.notes.push_back(
                            "uncertain recovery availability set to " + numberText(*probability));
                    }
                    RecoveryComparison comparison;
                    comparison.prepareNow = outcome.benefit;
                    comparison.limitedPreparation = benefit_.evaluate(
                        responsibility,
                        EffortAllocation{action.effortNow * 0.5, action.id + ":limited"},
                        context.evaluation);
                    comparison.recovery = applied;
                    comparison.policy = AttemptPolicy::BestOf;
                    comparison.context = context.evaluation;
                    outcome.recovery = evaluateRecovery(comparison);
                }
            }

            outcome.availability = combine(outcome.benefit.availability, outcome.duration.availability);
            if (outcome.recovery) {
                outcome.availability = combine(outcome.availability, outcome.recovery->availability);
            }

            double contribution = outcome.benefit.expectedValue;
            if (action.kind == ActionKind::RequestExtension && outcome.recovery
                && outcome.recovery->recoveryNetValue) {
                contribution = *outcome.recovery->recoveryNetValue;
                outcome.notes.push_back(
                    "objective contribution is the recovery net value, not the base benefit plus recovery");
            }

            if (!usable(outcome.benefit.availability) || outcome.benefit.unit.empty()) {
                comparable = false;
            } else if (commonUnit.empty()) {
                commonUnit = outcome.benefit.unit;
            } else if (commonUnit != outcome.benefit.unit) {
                comparable = false;
            }

            contributions.push_back(contribution);
            availability = combine(availability, outcome.availability);

            for (const std::string& constraintId : action.violatedConstraintIds) {
                const auto constraint = std::find_if(
                    context.constraints.begin(), context.constraints.end(), [&](const DecisionConstraint& item) {
                        return item.id == constraintId;
                    });
                if (constraint != context.constraints.end() && constraint->required) {
                    alternative.respectsProtectedRequirements = false;
                    alternative.violatedConstraints.push_back(constraintId);
                } else {
                    alternative.tradeoffs.push_back("soft constraint violated: " + constraintId);
                }
            }

            for (const std::string& resource : action.requiredResourceIds) {
                if (std::find(context.resourceIds.begin(), context.resourceIds.end(), resource)
                    == context.resourceIds.end()) {
                    alternative.respectsProtectedRequirements = false;
                    alternative.violatedConstraints.push_back("resource:" + resource);
                    alternative.tradeoffs.push_back("required resource is unavailable: " + resource);
                }
            }

            if (action.kind == ActionKind::DoNothing && !action.deferredEffort.isZero()) {
                outcome.notes.push_back("accepts the consequences of non-completion within this horizon");
            }
            if (!action.delegatedTo.empty()) {
                outcome.notes.push_back("delegated to " + action.delegatedTo);
            }
            if (action.extensionGranted) {
                outcome.notes.push_back(
                    "extension of " + numberText(action.extensionGranted->minutes()) + " minutes requested");
            }

            alternative.totalEffortNow += outcome.effortNow;
            alternative.totalDeferredEffort += outcome.deferredEffort;
            alternative.totalElapsedTime += outcome.elapsedTime;
            alternative.outcomes.push_back(std::move(outcome));
        }

        if (capacityKnown && alternative.totalEffortNow > *capacity) {
            alternative.feasible = false;
            alternative.violatedConstraints.push_back("available-effort");
            alternative.tradeoffs.push_back(
                "requires " + numberText(alternative.totalEffortNow.minutes())
                + " minutes but only " + numberText(capacity->minutes()) + " are available");
        }
        if (!capacityKnown) {
            alternative.tradeoffs.push_back("available capacity is unknown; feasibility is not established");
        }

        if (decisions.empty()) {
            alternative.objectiveValue = 0.0;
            alternative.availability = core::Availability::Known;
        } else if (comparable) {
            double total = 0.0;
            for (const double contribution : contributions) {
                total += contribution;
            }
            alternative.objectiveValue = total;
            alternative.objectiveUnit = commonUnit;
        } else {
            alternative.tradeoffs.push_back("outcomes are not comparable in one unit; no aggregate objective");
        }
        alternative.availability = availability;

        for (const Preference& preference : context.preferences) {
            if (!isActive(preference, context.now, context.evaluation.objectiveId)) {
                continue;
            }
            if (preference.kind == PreferenceKind::MinimumAcceptableOutcome
                && alternative.objectiveValue
                && !meetsMinimumAcceptable(preference, *alternative.objectiveValue)) {
                alternative.tradeoffs.push_back(
                    "below the minimum acceptable outcome for '" + preference.subjectA + "'");
            }
            if (preference.kind == PreferenceKind::ProtectedAllocation
                && preference.protectedAllocation) {
                alternative.tradeoffs.push_back(
                    "protected allocation declared: "
                    + numberText(preference.protectedAllocation->value()) + "% for '"
                    + preference.subjectA + "'");
            }
        }

        std::ostringstream id;
        std::ostringstream label;
        for (std::size_t index = 0; index < decisions.size(); ++index) {
            if (index != 0) {
                id << '|';
                label << " + ";
            }
            const std::string owner = decisions[index].responsibility.id.value().empty()
                ? "decision-" + std::to_string(index)
                : decisions[index].responsibility.id.value();
            const ActionOption& action = decisions[index].actions[choice[index]];
            id << owner << ':' << action.id;
            label << toString(action.kind);
        }
        alternative.id = id.str();
        alternative.label = label.str().empty() ? "no decisions" : label.str();
        return alternative;
    };

    std::vector<std::size_t> choice(decisions.size(), 0);
    bool truncated = false;
    std::function<void(std::size_t)> recurse = [&](std::size_t index) {
        if (truncated) {
            return;
        }
        if (index == decisions.size()) {
            if (result.alternatives.size() >= context.maxCombinations) {
                truncated = true;
                return;
            }
            result.alternatives.push_back(evaluateCombination(choice));
            return;
        }
        for (std::size_t action = 0; action < decisions[index].actions.size(); ++action) {
            choice[index] = action;
            recurse(index + 1);
            if (truncated) {
                return;
            }
        }
    };
    recurse(0);

    std::stable_sort(result.alternatives.begin(), result.alternatives.end(), preferAlternative);
    result.evaluatedCombinations = result.alternatives.size();
    result.truncated = truncated;
    result.paretoAlternativeIds = paretoAlternativeIds(result.alternatives);

    const bool anyFeasible = std::any_of(
        result.alternatives.begin(), result.alternatives.end(), [](const DecisionAlternative& alternative) {
            return alternative.feasible && alternative.respectsProtectedRequirements;
        });

    if (truncated) {
        result.status = core::SolverStatus::FeasibleHeuristic;
        result.statusDetail = "combination limit reached; the alternatives are a subset of all combinations";
    } else if (!result.alternatives.empty() && !anyFeasible) {
        result.status = core::SolverStatus::Infeasible;
        result.statusDetail = "no declared action combination satisfies every hard constraint";
    } else {
        result.status = core::SolverStatus::ProvenOptimal;
        result.statusDetail = "all declared action combinations were enumerated and evaluated";
    }

    if (withValueOfInformation && !context.uncertainInputs.empty() && !result.alternatives.empty()) {
        const DecisionAlternative& best = result.alternatives.front();
        EvaluationOutcome baseline;
        baseline.recommendation = best.id;
        baseline.value = best.objectiveValue.value_or(0.0);
        baseline.availability = best.availability;

        std::vector<UncertainInput> inputs;
        inputs.reserve(context.uncertainInputs.size());
        for (const UncertainDecisionInput& input : context.uncertainInputs) {
            inputs.push_back(UncertainInput{input.id, input.label, input.plausibleValues});
        }

        const auto evaluator = [&](const std::string& inputId, double value) -> EvaluationOutcome {
            const DecisionResult reEvaluated =
                evaluateInternal(context, decisions, std::map<std::string, double>{{inputId, value}}, false);
            if (reEvaluated.alternatives.empty()) {
                return EvaluationOutcome{"", 0.0, core::Availability::Unknown};
            }
            const DecisionAlternative& bestUnderValue = reEvaluated.alternatives.front();
            return EvaluationOutcome{
                bestUnderValue.id,
                bestUnderValue.objectiveValue.value_or(0.0),
                bestUnderValue.availability};
        };

        result.valueOfInformation = analyzeValueOfInformation(baseline, inputs, evaluator);
    }

    return result;
}

// ---------------------------------------------------------------------------
// Example production models
// ---------------------------------------------------------------------------

PreparationBenefitModel::PreparationBenefitModel() = default;

PreparationBenefitModel::PreparationBenefitModel(Parameters parameters) : parameters_(parameters)
{
}

OutcomeEstimate PreparationBenefitModel::evaluate(
    const responsibilities::Responsibility& responsibility,
    const EffortAllocation& effort,
    const EvaluationContext& /*context*/) const
{
    OutcomeEstimate estimate;
    estimate.unit = "assessment-score-points";
    estimate.basis = "example preparation benefit model (linear, then diminishing)";

    if (effort.duration.isNegative()) {
        estimate.basis = "negative effort is not a valid allocation";
        return estimate;
    }
    if (effort.duration.isZero()) {
        estimate.expectedValue = 0.0;
        estimate.lowerBound = 0.0;
        estimate.upperBound = 0.0;
        estimate.availability = core::Availability::Known;
        estimate.basis = "no effort applied: no improvement";
        return estimate;
    }

    core::Duration remaining;
    core::Availability remainingAvailability = core::Availability::Unknown;
    if (responsibility.remainingEffort.hasValue() && usable(responsibility.remainingEffort.availability())) {
        remaining = responsibility.remainingEffort.value();
        remainingAvailability = responsibility.remainingEffort.availability();
    } else if (responsibility.estimatedEffort.hasValue()) {
        remaining = responsibility.estimatedEffort.value().typical;
        remainingAvailability = responsibility.estimatedEffort.availability();
    } else {
        estimate.basis = "remaining effort is unknown; improvement is not fabricated";
        return estimate;
    }

    const double effectiveMinutes = std::min(effort.duration.minutes(), remaining.minutes());
    const double hours = effectiveMinutes / 60.0;
    const double knee = std::max(0.0, parameters_.diminishingAfterHours);
    double improvement = 0.0;
    if (hours <= knee) {
        improvement = parameters_.pointsPerHour * hours;
    } else {
        improvement = parameters_.pointsPerHour * knee
            + parameters_.pointsPerHour * std::max(0.0, parameters_.diminishingFactor) * (hours - knee);
    }
    improvement = std::min(improvement, std::max(0.0, parameters_.maximumImprovement));

    estimate.expectedValue = improvement;
    estimate.lowerBound = improvement;
    estimate.upperBound = improvement;
    estimate.availability = remainingAvailability == core::Availability::Known
        ? core::Availability::Derived
        : remainingAvailability;
    estimate.basis += "; effective preparation " + numberText(effectiveMinutes)
        + " of " + numberText(remaining.minutes()) + " remaining minutes";
    return estimate;
}

DurationEstimate ThreePointDurationModel::estimate(
    const responsibilities::Responsibility& responsibility,
    const EvaluationContext& /*context*/) const
{
    if (responsibility.estimatedEffort.hasValue() && usable(responsibility.estimatedEffort.availability())) {
        const responsibilities::EffortEstimate& effort = responsibility.estimatedEffort.value();
        return DurationEstimate{
            effort.optimistic,
            effort.typical,
            effort.conservative,
            responsibility.estimatedEffort.availability()};
    }
    if (responsibility.remainingEffort.hasValue() && usable(responsibility.remainingEffort.availability())) {
        const core::Duration remaining = responsibility.remainingEffort.value();
        return DurationEstimate{
            remaining,
            remaining,
            remaining,
            responsibility.remainingEffort.availability()};
    }
    return DurationEstimate{
        core::Duration::zero(),
        core::Duration::zero(),
        core::Duration::zero(),
        core::Availability::Unknown};
}

std::vector<RecoveryOption> DeclaredRecoveryModel::enumerate(
    const responsibilities::Responsibility& responsibility,
    const EvaluationContext& /*context*/) const
{
    const auto found = optionsByResponsibility.find(responsibility.id.value());
    return found == optionsByResponsibility.end() ? std::vector<RecoveryOption>{} : found->second;
}

} // namespace equilorien::decisions
