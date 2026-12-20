add_executable(equilorien_responsibilities_tests
    DependencyLagTests.cpp
    DependencyTests.cpp
    GoalTests.cpp
    LifecycleTests.cpp
    main.cpp
    ModelFamilyTests.cpp
    ProfileTests.cpp
    ProgressTests.cpp
    RegistryTests.cpp
    TestSupport.h
    UniversalFieldsTests.cpp
    ValidationTests.cpp
)

target_link_libraries(equilorien_responsibilities_tests
    PRIVATE equilorien_responsibilities equilorien_test_support)

add_test(NAME equilorien_responsibilities_tests COMMAND equilorien_responsibilities_tests)
