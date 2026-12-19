#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/ClubGroups.h"
#include "Coordination/Rooms.h"

#include <string>
#include <vector>

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;

namespace {

ClubMemberProfile member(std::string id, std::vector<std::string> skills = {},
                         std::vector<std::string> interests = {})
{
    ClubMemberProfile profile;
    profile.id = participantId(std::move(id));
    profile.skills = std::move(skills);
    profile.interests = std::move(interests);
    return profile;
}

} // namespace

TEST(club_group_minimum_and_maximum_sizes_are_enforced)
{
    ClubRules rules;
    rules.minSize = 3;
    rules.preferredSize = 4;
    rules.maxSize = 5;
    rules.leaderRequired = false;
    rules.requireSharedAvailability = false;

    std::vector<ClubMemberProfile> members;
    for (int i = 0; i < 7; ++i) {
        members.push_back(member("m" + std::to_string(i)));
    }
    CoordinationWorld world;
    const auto allocation = allocateClubGroups(rules, members, {}, world, span(2026, 3, 2, 9, 0, 600),
                                               utcZone());
    EXPECT_EQ(allocation.groups.size(), 2u);
    for (const auto& group : allocation.groups) {
        EXPECT_TRUE(static_cast<int>(group.members.size()) >= rules.minSize);
        EXPECT_TRUE(static_cast<int>(group.members.size()) <= rules.maxSize);
    }
}

TEST(club_group_oversized_existing_group_is_split)
{
    ClubRules rules;
    rules.minSize = 3;
    rules.preferredSize = 4;
    rules.maxSize = 5;
    rules.leaderRequired = false;
    rules.requireSharedAvailability = false;

    std::vector<ClubMemberProfile> members;
    std::vector<ParticipantId> existingMembers;
    for (int i = 0; i < 7; ++i) {
        members.push_back(member("m" + std::to_string(i)));
        existingMembers.push_back(members.back().id);
    }
    ExistingClubGroup existing{groupId("g1"), existingMembers, std::nullopt};

    CoordinationWorld world;
    const auto allocation = allocateClubGroups(rules, members, {existing}, world,
                                               span(2026, 3, 2, 9, 0, 600), utcZone());
    EXPECT_EQ(allocation.groups.size(), 1u);
    if (!allocation.groups.empty()) {
        EXPECT_EQ(allocation.groups.front().id, groupId("g1"));
        EXPECT_TRUE(allocation.groups.front().preserved);
        EXPECT_TRUE(static_cast<int>(allocation.groups.front().members.size()) <= rules.maxSize);
    }
    // The leftover chunk was below the minimum size and was released.
    EXPECT_EQ(allocation.unassigned.size(), 2u);
}

TEST(club_group_leader_requirement_is_enforced)
{
    ClubRules rules;
    rules.minSize = 2;
    rules.preferredSize = 3;
    rules.maxSize = 4;
    rules.leaderRequired = true;
    rules.leaderSkills = {"lead"};
    rules.requireSharedAvailability = false;

    CoordinationWorld world;
    const std::vector<ClubMemberProfile> withLeader{member("m0", {"lead"}), member("m1"), member("m2")};
    const auto allocation = allocateClubGroups(rules, withLeader, {}, world, span(2026, 3, 2, 9, 0, 600),
                                               utcZone());
    EXPECT_EQ(allocation.groups.size(), 1u);
    if (!allocation.groups.empty()) {
        EXPECT_TRUE(allocation.groups.front().leader.has_value());
        if (allocation.groups.front().leader) {
            EXPECT_EQ(allocation.groups.front().leader->value(), std::string("m0"));
        }
    }

    const std::vector<ClubMemberProfile> withoutLeader{member("n0"), member("n1"), member("n2")};
    const auto impossible = allocateClubGroups(rules, withoutLeader, {}, world, span(2026, 3, 2, 9, 0, 600),
                                               utcZone());
    EXPECT_TRUE(impossible.groups.empty());
    EXPECT_EQ(impossible.unassigned.size(), 3u);
    EXPECT_FALSE(impossible.warnings.empty());
    if (!impossible.warnings.empty()) {
        EXPECT_TRUE(impossible.warnings.front().find("leader") != std::string::npos);
    }
}

TEST(room_conflicts_are_detected_and_explained)
{
    const RoomId id = roomId("r1");
    const std::vector<ResourceBooking> bookings{
        ResourceBooking{id, span(2026, 3, 2, 9, 0, 60), "lecture"},
        ResourceBooking{id, span(2026, 3, 2, 9, 30, 60), "tutorial"},
    };
    const auto conflicts = detectRoomConflicts(bookings);
    EXPECT_EQ(conflicts.size(), 1u);
    if (!conflicts.empty()) {
        EXPECT_EQ(conflicts.front().room, id);
        EXPECT_TRUE(conflicts.front().explanation.find("lecture") != std::string::npos);
        EXPECT_TRUE(conflicts.front().explanation.find("tutorial") != std::string::npos);
    }
}

TEST(room_assignment_respects_setup_capacity_and_bookings)
{
    Room first;
    first.id = roomId("r1");
    first.name = "Room 1";
    first.capacity = 10;
    first.location = "HQ";
    first.setupTime = Duration::fromMinutes(30);
    first.features = {"projector"};

    Room second = first;
    second.id = roomId("r2");
    second.name = "Room 2";
    second.setupTime = Duration::zero();

    const std::vector<ResourceBooking> bookings{
        ResourceBooking{first.id, span(2026, 3, 2, 9, 30, 30), "standup"},
    };

    RoomRequest request;
    request.interval = span(2026, 3, 2, 10, 0, 60);
    request.attendees = 5;
    request.location = "HQ";
    request.requiredFeatures = {"projector"};

    const auto assigned = assignRoom(request, {first, second}, bookings);
    EXPECT_TRUE(assigned.hasValue());
    if (assigned.hasValue()) {
        EXPECT_EQ(assigned.value().room, second.id);
    }

    const auto blocked = assignRoom(request, {first}, bookings);
    EXPECT_FALSE(blocked.hasValue());

    RoomRequest tooLarge = request;
    tooLarge.attendees = 50;
    const auto noCapacity = assignRoom(tooLarge, {first, second}, bookings);
    EXPECT_FALSE(noCapacity.hasValue());
}
