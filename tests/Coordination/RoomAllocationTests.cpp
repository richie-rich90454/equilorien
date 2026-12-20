#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/Rooms.h"

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;
namespace core = equilorien::core;

namespace {

Room makeRoom(std::string id, int capacity, std::vector<std::string> features = {})
{
    Room room;
    room.id = roomId(std::move(id));
    room.name = room.id.value();
    room.capacity = capacity;
    room.features = std::move(features);
    return room;
}

RoomRequest makeRequest(Interval interval, int attendees, std::vector<std::string> features = {})
{
    RoomRequest request;
    request.interval = interval;
    request.attendees = attendees;
    request.requiredFeatures = std::move(features);
    return request;
}

} // namespace

TEST(global_room_assignment_beats_first_fit)
{
    // The only projector room is declared first, so first-fit wastes it on the
    // request that does not need it.
    const std::vector<Room> rooms{makeRoom("r1", 10, {"projector"}), makeRoom("r2", 10)};
    const Interval slot = span(2026, 3, 2, 10, 0, 60);
    const std::vector<RoomRequest> requests{makeRequest(slot, 4), makeRequest(slot, 4, {"projector"})};

    const auto first = assignRoom(requests[0], rooms, {});
    EXPECT_TRUE(first.hasValue());
    EXPECT_EQ(first.value().room, roomId("r1"));
    const std::vector<ResourceBooking> afterFirst{{first.value().room, first.value().reservedInterval, "first"}};
    EXPECT_FALSE(assignRoom(requests[1], rooms, afterFirst).hasValue());

    const RoomAllocation allocation = assignRoomsGlobally(requests, rooms, {});
    EXPECT_TRUE(allocation.unassigned.empty());
    EXPECT_EQ(allocation.status, core::SolverStatus::FeasibleWithBound);
    EXPECT_EQ(allocation.assignments[0].room, roomId("r2"));
    EXPECT_EQ(allocation.assignments[1].room, roomId("r1"));
}

TEST(global_room_assignment_keeps_overlapping_requests_apart)
{
    const std::vector<Room> rooms{makeRoom("r1", 10), makeRoom("r2", 10)};
    const Interval slot = span(2026, 3, 2, 10, 0, 60);
    const std::vector<RoomRequest> requests{makeRequest(slot, 4), makeRequest(slot, 4)};

    const RoomAllocation allocation = assignRoomsGlobally(requests, rooms, {});
    EXPECT_TRUE(allocation.unassigned.empty());
    EXPECT_TRUE(allocation.assignments[0].room != allocation.assignments[1].room);
}

TEST(global_room_assignment_reuses_a_room_across_time)
{
    const std::vector<Room> rooms{makeRoom("r1", 10)};
    const std::vector<RoomRequest> requests{
        makeRequest(span(2026, 3, 2, 9, 0, 60), 4),
        makeRequest(span(2026, 3, 2, 11, 0, 60), 4)};

    const RoomAllocation allocation = assignRoomsGlobally(requests, rooms, {});
    EXPECT_TRUE(allocation.unassigned.empty());
    EXPECT_EQ(allocation.assignments[0].room, roomId("r1"));
    EXPECT_EQ(allocation.assignments[1].room, roomId("r1"));
}

TEST(global_room_assignment_reports_what_it_could_not_place)
{
    const std::vector<Room> rooms{makeRoom("r1", 10)};
    const Interval slot = span(2026, 3, 2, 10, 0, 60);
    const std::vector<RoomRequest> requests{makeRequest(slot, 4), makeRequest(slot, 4),
                                           makeRequest(slot, 4)};

    const RoomAllocation allocation = assignRoomsGlobally(requests, rooms, {});
    EXPECT_EQ(allocation.unassigned.size(), 2u);
    EXPECT_EQ(allocation.status, core::SolverStatus::NoFeasibleWithinLimit);
    EXPECT_TRUE(allocation.bound.find("assigned 1 of 3") != std::string::npos);
}

TEST(global_room_assignment_respects_existing_bookings)
{
    const std::vector<Room> rooms{makeRoom("r1", 10), makeRoom("r2", 10)};
    const Interval slot = span(2026, 3, 2, 10, 0, 60);
    const std::vector<ResourceBooking> bookings{{roomId("r1"), slot, "standup"}};
    const std::vector<RoomRequest> requests{makeRequest(slot, 4)};

    const RoomAllocation allocation = assignRoomsGlobally(requests, rooms, bookings);
    EXPECT_TRUE(allocation.unassigned.empty());
    EXPECT_EQ(allocation.assignments[0].room, roomId("r2"));
}
