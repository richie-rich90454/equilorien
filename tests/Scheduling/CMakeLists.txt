add_executable(equilorien_scheduling_tests
    test_main.cpp
    TimeWindowsTests.cpp
    RecurrenceTests.cpp
    SchedulerTests.cpp
    ValidatorTests.cpp
    RepairTests.cpp
    SolverPolicyTests.cpp
    LocalSearchTests.cpp
    RecurrenceReferenceTests.cpp
    PlanPropertyTests.cpp
    SessionShapeTests.cpp
    CommitmentTypesTests.cpp
)

target_link_libraries(equilorien_scheduling_tests
    PRIVATE
        equilorien_scheduling
        equilorien_test_support
)

add_test(NAME scheduling COMMAND equilorien_scheduling_tests)
