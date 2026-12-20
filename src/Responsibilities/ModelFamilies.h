#pragma once

#include "Responsibilities/Profile.h"

#include <string>
#include <utility>
#include <vector>

namespace equilorien::responsibilities {

// The reusable semantic model families from the specification. A profile is a
// composition of these, never a monolithic algorithm per preset.
enum class ModelFamily {
    AcademicAssessment,
    AcademicAssignment,
    PartialCreditWork,
    FixedDurationCommitment,
    FlexibleCommitment,
    DeadlineSensitiveObligation,
    ThresholdBasedCompletion,
    MultiStageProject,
    ResearchAndInformationAcquisition,
    CommunicationAndExternalDependency,
    RecurringMaintenance,
    HabitAndCumulativeProgress,
    RecreationAndRecovery,
    TravelAndResourceReservation,
    AlternativeAndPurchaseEvaluation
};

[[nodiscard]] const char* toString(ModelFamily family);

struct ModelFamilyDescriptor {
    ModelFamily family;
    // Stable identifier used in profiles and persistence.
    std::string id;
    std::string displayName;
};

// A binding id such as "benefit.grade-impact" resolved into its two declared
// parts. wellFormed only says the syntax is right; it says nothing about
// whether the model is known.
struct ParsedModelBinding {
    std::string id;
    std::string group;
    std::string model;
    bool wellFormed{false};
};

struct ModelBindingResolution {
    std::string bindingId;
    std::vector<ModelFamily> families;
    bool resolved{false};
    // Why a binding did not resolve, or what it composes when it did.
    std::string rationale;
};

struct ProfileModelComposition {
    // Families in first-declared order, without duplicates.
    std::vector<ModelFamily> families;
    std::vector<ModelBindingResolution> bindings;
    // Binding ids that are unknown or malformed. They are reported, never
    // silently dropped.
    std::vector<std::string> unresolvedBindings;
};

// Resolves the opaque binding strings used by profiles to declared model
// families. The registry is the single place where a new binding must be
// declared; an unknown binding is reported as unresolved instead of being
// treated as a valid model.
class ModelFamilyRegistry {
public:
    static const ModelFamilyRegistry& builtIn();

    [[nodiscard]] ModelBindingResolution resolve(const std::string& bindingId) const;
    [[nodiscard]] std::vector<ModelBindingResolution> resolveAll(
        const std::vector<std::string>& bindingIds) const;
    [[nodiscard]] ProfileModelComposition compose(const ResponsibilityProfile& profile) const;

    [[nodiscard]] const std::vector<ModelFamilyDescriptor>& families() const;
    [[nodiscard]] const ModelFamilyDescriptor* descriptor(ModelFamily family) const;

private:
    ModelFamilyRegistry();

    std::vector<ModelFamilyDescriptor> families_;
    std::vector<std::pair<std::string, std::vector<ModelFamily>>> bindings_;
};

[[nodiscard]] ParsedModelBinding parseModelBinding(const std::string& bindingId);

} // namespace equilorien::responsibilities
