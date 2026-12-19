#pragma once

#include "Coordination/Ids.h"
#include "Coordination/World.h"
#include "Core/Time.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::coordination {

// All rules are configuration. Nothing here knows about a particular club.
struct ClubRules {
    int minSize{3};
    int preferredSize{5};
    int maxSize{8};
    std::vector<std::string> requiredGroupSkills;
    bool leaderRequired{true};
    std::vector<std::string> leaderSkills;
    bool requireSharedAvailability{true};
    int maxGroupsPerLeader{1};
    double interestWeight{1.0};
};

struct ClubMemberProfile {
    ParticipantId id;
    std::vector<std::string> skills;
    std::vector<std::string> interests;
};

struct ExistingClubGroup {
    GroupId id;
    std::vector<ParticipantId> members;
    std::optional<ParticipantId> leader;
};

struct AllocatedClubGroup {
    GroupId id;
    std::vector<ParticipantId> members;
    std::optional<ParticipantId> leader;
    bool preserved{false};
    std::vector<std::string> explanations;
};

struct ClubAllocation {
    std::vector<AllocatedClubGroup> groups;
    std::vector<ParticipantId> unassigned;
    std::vector<std::string> warnings;
};

// Preserves existing groups first, then fills and creates groups within the
// configured sizes, respecting leader requirements, skills, interests,
// availability compatibility and leader workload.
[[nodiscard]] ClubAllocation allocateClubGroups(const ClubRules& rules,
                                                const std::vector<ClubMemberProfile>& members,
                                                const std::vector<ExistingClubGroup>& existingGroups,
                                                const CoordinationWorld& world, Interval availabilityWindow,
                                                const TimeZoneConverter& converter);

} // namespace equilorien::coordination
