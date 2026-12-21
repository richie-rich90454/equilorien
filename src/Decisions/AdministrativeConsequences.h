#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// How reversible a missed obligation is. Not a Boolean: a late submission may
// be recoverable with a fee while a closed registration is not.
enum class Irreversibility {
    Reversible,
    ReversibleWithCost,
    PartiallyReversible,
    Irreversible,
    Unknown
};

enum class DocumentState {
    Required,
    Available,
    Submitted,
    Waived,
    Missing,
    Unknown
};

// One document the obligation needs. `availableAt` is when it can be ready;
// unknown stays unknown instead of being treated as "ready now".
struct RequiredDocument {
    std::string id;
    std::string name;
    DocumentState state{DocumentState::Unknown};
    std::optional<core::Instant> availableAt;
};

enum class ApprovalState {
    NotRequired,
    Pending,
    Granted,
    Rejected,
    Unknown
};

// One link of the approval chain. Granted steps consume no further time.
struct ApprovalStep {
    std::string id;
    std::string approver;
    ApprovalState state{ApprovalState::Unknown};
    core::Duration expectedProcessingTime;
    bool required{true};
};

// What a missed obligation costs. Each kind keeps its own unit; monetary and
// non-monetary consequences are never summed into one number.
enum class AdministrativePenaltyKind {
    Monetary,
    EligibilityLoss,
    DelayedDependents,
    LostOpportunity,
    Reputation,
    Other
};

struct AdministrativePenalty {
    AdministrativePenaltyKind kind{AdministrativePenaltyKind::Other};
    std::string description;
    std::optional<double> monetaryAmount;
    std::optional<std::string> currency;
    core::Duration delay;
    bool permanent{false};
};

// A dedicated model for administrative obligations (PLAN 34). Administrative
// work is often short but its consequences are not: the model therefore keeps
// required documents, the approval chain, external processing time, penalties
// and irreversibility explicit instead of reducing everything to a duration.
struct AdministrativeConsequenceModel {
    core::Instant deadline{};
    std::vector<RequiredDocument> requiredDocuments;
    std::vector<ApprovalStep> approvalChain;
    // Time the external party needs after submission; independent of the
    // submitter's own work.
    core::Duration externalProcessingTime;
    std::vector<AdministrativePenalty> penalties;
    Irreversibility irreversibility{Irreversibility::Unknown};
    std::vector<std::string> alternativeChannels;
    std::vector<std::string> dependencyIds;
    // Work the submitter must still do.
    core::Duration actualWorkEffort;
};

enum class AdministrativeStatus {
    Ready,          // everything is in place and the deadline can be met
    NeedsActionNow, // feasible only if work starts now
    AtRisk,         // feasible, but documents or approvals are still pending
    Impossible,     // the known lead time already exceeds the remaining time
    Unknown         // missing information prevents an honest verdict
};

struct AdministrativeReadiness {
    AdministrativeStatus status{AdministrativeStatus::Unknown};
    core::Availability availability{core::Availability::Unknown};
    // Earliest instant a submission could happen given known constraints.
    std::optional<core::Instant> earliestSubmission;
    // Latest instant the submitter's own work may start.
    std::optional<core::Instant> latestStart;
    // Lead time that is actually known (documents ready, approvals, own work).
    core::Duration knownLeadTime;
    std::vector<std::string> missingDocuments;
    std::vector<std::string> pendingApprovals;
    std::string explanation;
};

// Time from now until submission that the known parts require: the latest
// document readiness, pending approvals and the submitter's own work.
// External processing happens after submission and is therefore reported
// separately by evaluateAdministrativeObligation.
core::Duration requiredLeadTime(const AdministrativeConsequenceModel& model, core::Instant now);

// Decides whether the obligation is feasible and how urgent it is. An unknown
// document, approval or date yields AdministrativeStatus::Unknown, never a
// zero lead time.
AdministrativeReadiness evaluateAdministrativeObligation(const AdministrativeConsequenceModel& model,
                                                         core::Instant now);

// Minutes-equivalent weight of an irreversibility class, for comparing
// otherwise unrelated consequences. Unknown is reported as unavailable rather
// than as zero.
core::Availability irreversibilityWeight(Irreversibility irreversibility, double& weight);

[[nodiscard]] const char* toString(Irreversibility value) noexcept;
[[nodiscard]] const char* toString(AdministrativeStatus value) noexcept;
[[nodiscard]] const char* toString(AdministrativePenaltyKind value) noexcept;

} // namespace equilorien::decisions
