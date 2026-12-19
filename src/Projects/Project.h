#pragma once

#include "Core/Time.h"
#include "Core/Types.h"
#include "Projects/Milestone.h"
#include "Responsibilities/Responsibility.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::projects {

using ProjectId = core::StrongId<struct ProjectTag>;

enum class ProjectState { Proposed, Active, Paused, Blocked, Completed, Cancelled, Archived };

enum class ApprovalState { NotRequested, Requested, Granted, Denied, Expired };

struct Member {
    std::string id;
    std::string displayName;
    std::string role;
    // Declared availability; never silently treated as known when absent.
    std::optional<double> weeklyCapacityHours;
};

struct AcceptanceCriterion {
    std::string id;
    std::string description;
    bool satisfied{false};
    std::optional<core::Duration> verificationEffort;
};

struct Deliverable {
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::string> acceptanceCriterionIds;
    std::optional<core::Instant> dueDate;
    bool accepted{false};
};

struct RequiredResource {
    std::string id;
    std::string name;
    std::string kind;
    double capacity{1.0};
};

struct ExternalApproval {
    std::string id;
    std::string authority;
    ApprovalState state{ApprovalState::NotRequested};
    std::optional<core::Instant> requestedAt;
    std::optional<core::Instant> expectedAt;
};

// A project-level completion gate: below the fraction the project is not done,
// whatever the raw progress says.
struct CompletionThreshold {
    double fraction{1.0};
    std::string meaning;
};

struct ProjectDependency {
    ProjectId prerequisite;
    ProjectId dependent;
    responsibilities::DependencyType type{responsibilities::DependencyType::FinishToStart};
    core::Duration lag;
};

struct Milestone {
    std::string id;
    std::string name;
    // 0..1
    double progressFraction{0.0};
    core::Duration plannedEffort;
    core::Duration remainingEffort;
    // Symmetric uncertainty of the remaining effort. Reported as a range, not
    // folded into a point estimate.
    core::Duration effortUncertainty;
    MilestoneCurve curve;
    std::vector<std::string> participantIds;
    // Predecessor milestone ids (finish-to-start).
    std::vector<std::string> predecessorIds;
    std::vector<std::string> resourceIds;
    std::vector<std::string> acceptanceCriterionIds;
    // True when other people cannot continue until this milestone completes.
    bool blockingParticipants{false};
};

struct Project {
    ProjectId id;
    std::string name;
    std::string description;
    std::optional<ProjectId> parentId;
    ProjectState state{ProjectState::Proposed};
    std::vector<Member> members;
    std::vector<Milestone> milestones;
    std::vector<Deliverable> deliverables;
    std::vector<AcceptanceCriterion> acceptanceCriteria;
    std::vector<RequiredResource> requiredResources;
    std::vector<ExternalApproval> externalApprovals;
    std::vector<CompletionThreshold> completionThresholds;
    std::vector<ProjectDependency> dependencies;
    core::Duration remainingEffort;
    core::Duration effortUncertainty;
};

[[nodiscard]] const char* toString(ProjectState state);
[[nodiscard]] const char* toString(ApprovalState state);

} // namespace equilorien::projects
