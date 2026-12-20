#include "Responsibilities/ModelFamilies.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::responsibilities {
namespace {

using Bindings = std::vector<std::pair<std::string, std::vector<ModelFamily>>>;

Bindings declaredBindings()
{
    return {
        {"benefit.grade-impact", {ModelFamily::AcademicAssessment, ModelFamily::PartialCreditWork}},
        {"benefit.delivery-impact", {ModelFamily::MultiStageProject}},
        {"benefit.commitment-impact", {ModelFamily::CommunicationAndExternalDependency}},
        {"benefit.wellbeing-impact", {ModelFamily::RecreationAndRecovery}},
        {"benefit.decision-quality", {ModelFamily::AlternativeAndPurchaseEvaluation}},

        {"duration.three-point", {ModelFamily::FlexibleCommitment}},
        {"duration.fixed-event", {ModelFamily::FixedDurationCommitment}},
        {"duration.writing-curve", {ModelFamily::AcademicAssignment, ModelFamily::MultiStageProject}},

        {"scheduling.deadline-pressure", {ModelFamily::DeadlineSensitiveObligation}},
        {"scheduling.focus-block", {ModelFamily::FlexibleCommitment}},
        {"scheduling.calendar", {ModelFamily::FixedDurationCommitment}},
        {"scheduling.energy-window", {ModelFamily::RecreationAndRecovery}},
        {"scheduling.fixed-deadline", {ModelFamily::DeadlineSensitiveObligation}},
        {"scheduling.fixed-time", {ModelFamily::FixedDurationCommitment}},
        {"scheduling.spaced-repetition",
            {ModelFamily::RecurringMaintenance, ModelFamily::HabitAndCumulativeProgress}},
        {"scheduling.timebox", {ModelFamily::FlexibleCommitment}},
        {"scheduling.fixed-window", {ModelFamily::FixedDurationCommitment}},
        {"scheduling.habit-loop", {ModelFamily::HabitAndCumulativeProgress}},
        {"scheduling.review-cycle", {ModelFamily::RecurringMaintenance}},
        {"scheduling.circadian", {ModelFamily::RecreationAndRecovery}},

        {"dependency.submission-gate",
            {ModelFamily::DeadlineSensitiveObligation, ModelFamily::ThresholdBasedCompletion}},
        {"dependency.review-gate", {ModelFamily::MultiStageProject}},
        {"dependency.participant", {ModelFamily::CommunicationAndExternalDependency}},
        {"dependency.personal-resource", {ModelFamily::TravelAndResourceReservation}},
        {"dependency.lab-session", {ModelFamily::MultiStageProject}},
        {"dependency.team-gate", {ModelFamily::CommunicationAndExternalDependency}},
        {"dependency.design-gate", {ModelFamily::MultiStageProject}},
        {"dependency.milestone-gate",
            {ModelFamily::MultiStageProject, ModelFamily::ThresholdBasedCompletion}},

        {"recovery.retake", {ModelFamily::AcademicAssessment}},
        {"recovery.regression", {ModelFamily::MultiStageProject}},
        {"verification.test-gate",
            {ModelFamily::MultiStageProject, ModelFamily::ThresholdBasedCompletion}},
    };
}

} // namespace

const char* toString(ModelFamily family)
{
    switch (family) {
    case ModelFamily::AcademicAssessment: return "academic-assessment";
    case ModelFamily::AcademicAssignment: return "academic-assignment";
    case ModelFamily::PartialCreditWork: return "partial-credit-work";
    case ModelFamily::FixedDurationCommitment: return "fixed-duration-commitment";
    case ModelFamily::FlexibleCommitment: return "flexible-commitment";
    case ModelFamily::DeadlineSensitiveObligation: return "deadline-sensitive-obligation";
    case ModelFamily::ThresholdBasedCompletion: return "threshold-based-completion";
    case ModelFamily::MultiStageProject: return "multi-stage-project";
    case ModelFamily::ResearchAndInformationAcquisition: return "research-and-information-acquisition";
    case ModelFamily::CommunicationAndExternalDependency: return "communication-and-external-dependency";
    case ModelFamily::RecurringMaintenance: return "recurring-maintenance";
    case ModelFamily::HabitAndCumulativeProgress: return "habit-and-cumulative-progress";
    case ModelFamily::RecreationAndRecovery: return "recreation-and-recovery";
    case ModelFamily::TravelAndResourceReservation: return "travel-and-resource-reservation";
    case ModelFamily::AlternativeAndPurchaseEvaluation: return "alternative-and-purchase-evaluation";
    }
    return "unknown";
}

ParsedModelBinding parseModelBinding(const std::string& bindingId)
{
    ParsedModelBinding parsed;
    parsed.id = bindingId;
    const std::size_t dot = bindingId.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= bindingId.size()
        || bindingId.find('.', dot + 1) != std::string::npos) {
        return parsed;
    }
    parsed.group = bindingId.substr(0, dot);
    parsed.model = bindingId.substr(dot + 1);
    parsed.wellFormed = true;
    return parsed;
}

ModelFamilyRegistry::ModelFamilyRegistry()
    : families_{
          {ModelFamily::AcademicAssessment, "academic-assessment", "Academic assessment"},
          {ModelFamily::AcademicAssignment, "academic-assignment", "Academic assignment"},
          {ModelFamily::PartialCreditWork, "partial-credit-work", "Partial-credit work"},
          {ModelFamily::FixedDurationCommitment, "fixed-duration-commitment", "Fixed-duration commitment"},
          {ModelFamily::FlexibleCommitment, "flexible-commitment", "Flexible commitment"},
          {ModelFamily::DeadlineSensitiveObligation, "deadline-sensitive-obligation",
              "Deadline-sensitive obligation"},
          {ModelFamily::ThresholdBasedCompletion, "threshold-based-completion", "Threshold-based completion"},
          {ModelFamily::MultiStageProject, "multi-stage-project", "Multi-stage project"},
          {ModelFamily::ResearchAndInformationAcquisition, "research-and-information-acquisition",
              "Research and information acquisition"},
          {ModelFamily::CommunicationAndExternalDependency, "communication-and-external-dependency",
              "Communication and external dependency"},
          {ModelFamily::RecurringMaintenance, "recurring-maintenance", "Recurring maintenance"},
          {ModelFamily::HabitAndCumulativeProgress, "habit-and-cumulative-progress",
              "Habit and cumulative progress"},
          {ModelFamily::RecreationAndRecovery, "recreation-and-recovery", "Recreation and recovery"},
          {ModelFamily::TravelAndResourceReservation, "travel-and-resource-reservation",
              "Travel and resource reservation"},
          {ModelFamily::AlternativeAndPurchaseEvaluation, "alternative-and-purchase-evaluation",
              "Alternative and purchase evaluation"},
      }
    , bindings_(declaredBindings())
{
}

const ModelFamilyRegistry& ModelFamilyRegistry::builtIn()
{
    static const ModelFamilyRegistry registry;
    return registry;
}

ModelBindingResolution ModelFamilyRegistry::resolve(const std::string& bindingId) const
{
    ModelBindingResolution resolution;
    resolution.bindingId = bindingId;
    const ParsedModelBinding parsed = parseModelBinding(bindingId);
    if (!parsed.wellFormed) {
        resolution.rationale = "binding id must have the form <group>.<model>";
        return resolution;
    }
    for (const auto& [id, families] : bindings_) {
        if (id != bindingId) {
            continue;
        }
        resolution.families = families;
        resolution.resolved = true;
        resolution.rationale = "composes";
        for (const ModelFamily family : families) {
            resolution.rationale += " ";
            resolution.rationale += toString(family);
        }
        return resolution;
    }
    resolution.rationale = "no declared model family for this binding";
    return resolution;
}

std::vector<ModelBindingResolution> ModelFamilyRegistry::resolveAll(
    const std::vector<std::string>& bindingIds) const
{
    std::vector<ModelBindingResolution> resolutions;
    resolutions.reserve(bindingIds.size());
    for (const std::string& bindingId : bindingIds) {
        resolutions.push_back(resolve(bindingId));
    }
    return resolutions;
}

ProfileModelComposition ModelFamilyRegistry::compose(const ResponsibilityProfile& profile) const
{
    ProfileModelComposition composition;
    for (const std::string& bindingId : profile.modelBindings) {
        ModelBindingResolution resolution = resolve(bindingId);
        if (!resolution.resolved) {
            composition.unresolvedBindings.push_back(bindingId);
        }
        for (const ModelFamily family : resolution.families) {
            if (std::find(composition.families.begin(), composition.families.end(), family)
                == composition.families.end()) {
                composition.families.push_back(family);
            }
        }
        composition.bindings.push_back(std::move(resolution));
    }
    return composition;
}

const std::vector<ModelFamilyDescriptor>& ModelFamilyRegistry::families() const
{
    return families_;
}

const ModelFamilyDescriptor* ModelFamilyRegistry::descriptor(ModelFamily family) const
{
    for (const ModelFamilyDescriptor& entry : families_) {
        if (entry.family == family) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace equilorien::responsibilities
