add_executable(equilorien_projects_tests
    CriticalPathTests.cpp
    main.cpp
    MilestoneTests.cpp
    ProjectAnalysisTests.cpp
)

target_link_libraries(equilorien_projects_tests
    PRIVATE equilorien_projects equilorien_test_support)

add_test(NAME equilorien_projects_tests COMMAND equilorien_projects_tests)
