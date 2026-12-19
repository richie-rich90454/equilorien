#include "Coordination/ClubGroups.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace equilorien::coordination {

namespace {

struct WorkingGroup {
    GroupId id;
    std::vector<ParticipantId> members;
    std::optional<ParticipantId> leader;
    bool preserved{false};
    std::vector<std::string> explanations;
};

bool containsId(const std::vector<ParticipantId>& ids, const ParticipantId& id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

const ClubMemberProfile* profileFor(const std::map<ParticipantId, const ClubMemberProfile*>& profiles,
                                    const ParticipantId& id)
{
    const auto it = profiles.find(id);
    return it == profiles.end() ? nullptr : it->second;
}

bool hasSkill(const ClubMemberProfile* profile, const std::string& skill)
{
    return profile != nullptr
           && std::find(profile->skills.begin(), profile->skills.end(), skill) != profile->skills.end();
}

bool meetsLeaderSkills(const ClubMemberProfile* profile, const ClubRules& rules)
{
    if (profile == nullptr) {
        return false;
    }
    return std::all_of(rules.leaderSkills.begin(), rules.leaderSkills.end(),
                       [&](const std::string& skill) { return hasSkill(profile, skill); });
}

bool groupAvailable(const std::vector<ParticipantId>& members, const CoordinationWorld& world, Interval window,
                    const TimeZoneConverter& converter)
{
    if (members.size() <= 1 || !isValidInterval(window)) {
        return true;
    }
    const Duration probe = Duration::fromMinutes(30);
    for (const Instant& start : gridStarts(window, probe, std::chrono::minutes{30})) {
        const Interval interval(start, start + std::chrono::seconds(probe.seconds()));
        const bool everyone = std::all_of(members.begin(), members.end(), [&](const ParticipantId& id) {
            return isSchedulingUsable(world.availabilityOf(id, interval, converter));
        });
        if (everyone) {
            return true;
        }
    }
    return false;
}

bool groupHasSkills(const std::vector<ParticipantId>& members, const ClubRules& rules,
                    const std::map<ParticipantId, const ClubMemberProfile*>& profiles)
{
    return std::all_of(rules.requiredGroupSkills.begin(), rules.requiredGroupSkills.end(),
                       [&](const std::string& skill) {
                           return std::any_of(members.begin(), members.end(), [&](const ParticipantId& id) {
                               return hasSkill(profileFor(profiles, id), skill);
                           });
                       });
}

int sharedInterests(const ClubMemberProfile* candidate, const std::vector<ParticipantId>& members,
                    const std::map<ParticipantId, const ClubMemberProfile*>& profiles)
{
    if (candidate == nullptr) {
        return 0;
    }
    int shared = 0;
    for (const auto& id : members) {
        const ClubMemberProfile* other = profileFor(profiles, id);
        if (other == nullptr) {
            continue;
        }
        for (const auto& interest : candidate->interests) {
            if (std::find(other->interests.begin(), other->interests.end(), interest) != other->interests.end()) {
                ++shared;
            }
        }
    }
    return shared;
}

double fitScore(const ClubMemberProfile* candidate, const std::vector<ParticipantId>& members,
                const ClubRules& rules, const std::map<ParticipantId, const ClubMemberProfile*>& profiles)
{
    if (candidate == nullptr) {
        return 0.0;
    }
    double score = rules.interestWeight * static_cast<double>(sharedInterests(candidate, members, profiles));
    for (const auto& skill : rules.requiredGroupSkills) {
        const bool groupHas = std::any_of(members.begin(), members.end(), [&](const ParticipantId& id) {
            return hasSkill(profileFor(profiles, id), skill);
        });
        if (!groupHas && hasSkill(candidate, skill)) {
            score += 5.0;
        }
    }
    if (meetsLeaderSkills(candidate, rules)) {
        score += 2.0;
    }
    return score;
}

bool canJoin(const std::vector<ParticipantId>& members, const ParticipantId& candidate, const ClubRules& rules,
             const CoordinationWorld& world, const Interval& window, const TimeZoneConverter& converter)
{
    if (containsId(members, candidate)) {
        return false;
    }
    if (!rules.requireSharedAvailability) {
        return true;
    }
    std::vector<ParticipantId> combined = members;
    combined.push_back(candidate);
    return groupAvailable(combined, world, window, converter);
}

std::optional<ParticipantId> bestCandidate(const std::vector<ParticipantId>& pool,
                                          const std::vector<ParticipantId>& members, const ClubRules& rules,
                                          const std::map<ParticipantId, const ClubMemberProfile*>& profiles,
                                          const CoordinationWorld& world, const Interval& window,
                                          const TimeZoneConverter& converter)
{
    std::optional<ParticipantId> best;
    double bestScore = -1.0;
    for (const auto& id : pool) {
        if (!canJoin(members, id, rules, world, window, converter)) {
            continue;
        }
        const double score = fitScore(profileFor(profiles, id), members, rules, profiles);
        if (!best || score > bestScore) {
            best = id;
            bestScore = score;
        }
    }
    return best;
}

} // namespace

ClubAllocation allocateClubGroups(const ClubRules& rules, const std::vector<ClubMemberProfile>& members,
                                  const std::vector<ExistingClubGroup>& existingGroups,
                                  const CoordinationWorld& world, Interval availabilityWindow,
                                  const TimeZoneConverter& converter)
{
    ClubAllocation result;

    const int minSize = std::max(1, rules.minSize);
    const int maxSize = std::max(minSize, rules.maxSize);
    int preferredSize = std::clamp(rules.preferredSize, minSize, maxSize);

    std::map<ParticipantId, const ClubMemberProfile*> profiles;
    for (const auto& member : members) {
        profiles[member.id] = &member;
    }

    std::set<ParticipantId> assigned;
    std::vector<WorkingGroup> working;

    auto known = [&](const ParticipantId& id) { return profiles.find(id) != profiles.end(); };

    // Existing groups are preserved first, split only when they exceed max.
    for (const auto& existing : existingGroups) {
        std::vector<ParticipantId> filtered;
        for (const auto& id : existing.members) {
            if (known(id) && !containsId(filtered, id)) {
                filtered.push_back(id);
            }
        }
        if (filtered.empty()) {
            continue;
        }
        int chunkIndex = 0;
        for (std::size_t offset = 0; offset < filtered.size(); offset += static_cast<std::size_t>(maxSize)) {
            const std::size_t count = std::min<std::size_t>(static_cast<std::size_t>(maxSize), filtered.size() - offset);
            WorkingGroup group;
            group.id = chunkIndex == 0 ? existing.id
                                      : GroupId(existing.id.value() + "-" + std::to_string(chunkIndex + 1));
            group.members.assign(filtered.begin() + static_cast<std::ptrdiff_t>(offset),
                                 filtered.begin() + static_cast<std::ptrdiff_t>(offset + count));
            group.leader = chunkIndex == 0 ? existing.leader : std::nullopt;
            group.preserved = true;
            group.explanations.push_back("preserved existing group");
            if (filtered.size() > static_cast<std::size_t>(maxSize)) {
                group.explanations.push_back("split because the existing group exceeded the maximum size");
            }
            for (const auto& id : group.members) {
                assigned.insert(id);
            }
            working.push_back(std::move(group));
            ++chunkIndex;
        }
    }

    std::vector<ParticipantId> pool;
    for (const auto& [id, profile] : profiles) {
        (void)profile;
        if (assigned.count(id) == 0) {
            pool.push_back(id);
        }
    }

    auto removeFromPool = [&](const ParticipantId& id) {
        pool.erase(std::remove(pool.begin(), pool.end(), id), pool.end());
    };

    // Fill existing groups towards the preferred size, respecting compatibility.
    for (auto& group : working) {
        const std::size_t before = group.members.size();
        while (static_cast<int>(group.members.size()) < preferredSize) {
            const auto candidate = bestCandidate(pool, group.members, rules, profiles, world, availabilityWindow, converter);
            if (!candidate) {
                break;
            }
            group.members.push_back(*candidate);
            assigned.insert(*candidate);
            removeFromPool(*candidate);
        }
        if (group.members.size() != before) {
            group.explanations.push_back("filled to " + std::to_string(group.members.size()) + " members");
        }
    }

    // New groups from the remaining pool.
    int groupCounter = 1;
    while (static_cast<int>(pool.size()) >= minSize) {
        const ParticipantId seed = pool.front();
        std::vector<ParticipantId> groupMembers{seed};
        removeFromPool(seed);
        while (static_cast<int>(groupMembers.size()) < preferredSize) {
            const auto candidate = bestCandidate(pool, groupMembers, rules, profiles, world, availabilityWindow, converter);
            if (!candidate) {
                break;
            }
            groupMembers.push_back(*candidate);
            removeFromPool(*candidate);
        }

        if (static_cast<int>(groupMembers.size()) < minSize) {
            // Too small: try to place them into an existing group with space.
            for (const auto& id : groupMembers) {
                bool placed = false;
                for (auto& group : working) {
                    if (static_cast<int>(group.members.size()) < maxSize
                        && canJoin(group.members, id, rules, world, availabilityWindow, converter)) {
                        group.members.push_back(id);
                        group.explanations.push_back("added a member from an undersized new group");
                        placed = true;
                        break;
                    }
                }
                if (!placed) {
                    result.unassigned.push_back(id);
                }
            }
            continue;
        }

        WorkingGroup group;
        group.id = GroupId("group-" + std::to_string(groupCounter++));
        group.members = groupMembers;
        group.explanations.push_back("new group formed from unassigned members");
        for (const auto& id : group.members) {
            assigned.insert(id);
        }
        working.push_back(std::move(group));
    }

    // Leader pass with workload limits (only when a leader is required).
    std::map<ParticipantId, int> leaderLoad;
    if (rules.leaderRequired) {
        for (auto& group : working) {
            std::optional<ParticipantId> chosen;
            if (group.leader && meetsLeaderSkills(profileFor(profiles, group.leader.value()), rules)
                && leaderLoad[group.leader.value()] < rules.maxGroupsPerLeader) {
                chosen = group.leader;
            }
            if (!chosen) {
                for (const auto& id : group.members) {
                    if (meetsLeaderSkills(profileFor(profiles, id), rules)
                        && leaderLoad[id] < rules.maxGroupsPerLeader) {
                        chosen = id;
                        break;
                    }
                }
            }
            if (!chosen && static_cast<int>(group.members.size()) < maxSize) {
                for (const auto& id : pool) {
                    if (meetsLeaderSkills(profileFor(profiles, id), rules)
                        && leaderLoad[id] < rules.maxGroupsPerLeader
                        && canJoin(group.members, id, rules, world, availabilityWindow, converter)) {
                        chosen = id;
                        group.members.push_back(id);
                        group.explanations.push_back("added a leader from the unassigned pool");
                        break;
                    }
                }
                if (chosen) {
                    removeFromPool(*chosen);
                    assigned.insert(*chosen);
                }
            }
            if (chosen) {
                group.leader = chosen;
                ++leaderLoad[*chosen];
                group.explanations.push_back("leader: " + chosen->value());
            } else {
                group.leader = std::nullopt;
            }
        }
    }

    // Final validation: sizes and leader requirement.
    for (auto& group : working) {
        if (static_cast<int>(group.members.size()) > maxSize) {
            result.warnings.push_back("group " + group.id.value() + " exceeds the maximum size and was not emitted");
        }
        if (static_cast<int>(group.members.size()) < minSize) {
            result.warnings.push_back("group " + group.id.value() + " is below the minimum size; members released");
            for (const auto& id : group.members) {
                result.unassigned.push_back(id);
            }
            continue;
        }
        if (rules.leaderRequired && !group.leader) {
            result.warnings.push_back("group " + group.id.value()
                                      + " has no eligible leader; members released instead of creating a leaderless group");
            for (const auto& id : group.members) {
                result.unassigned.push_back(id);
            }
            continue;
        }
        if (!rules.requiredGroupSkills.empty()
            && !groupHasSkills(group.members, rules, profiles)) {
            result.warnings.push_back("group " + group.id.value() + " does not cover every required skill");
        }

        AllocatedClubGroup allocated;
        allocated.id = group.id;
        allocated.members = group.members;
        allocated.leader = group.leader;
        allocated.preserved = group.preserved;
        allocated.explanations = group.explanations;
        result.groups.push_back(std::move(allocated));
    }

    for (const auto& id : pool) {
        result.unassigned.push_back(id);
    }

    std::sort(result.unassigned.begin(), result.unassigned.end());
    return result;
}

} // namespace equilorien::coordination
