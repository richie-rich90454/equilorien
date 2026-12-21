add_executable(equilorien_coordination_tests
    Main.cpp
    AvailabilityTests.cpp
    MeetingTests.cpp
    FairnessTests.cpp
    FairnessObjectivesTests.cpp
    TutoringTests.cpp
    GroupsAndRoomsTests.cpp
    RoomAllocationTests.cpp
    MatchingTests.cpp
    MatchingReferenceTests.cpp
    BranchAndBoundTests.cpp
    PrivacyAndCapacityTests.cpp
    ReconciliationTests.cpp
)

target_link_libraries(equilorien_coordination_tests
    PRIVATE
        equilorien_coordination
        equilorien_test_support
)

add_test(NAME coordination COMMAND equilorien_coordination_tests)
