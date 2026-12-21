add_executable(equilorien_scenarios_tests
    ComparisonTests.cpp
    DependencyTests.cpp
    OverlayTests.cpp
    ScenarioTests.cpp
    SensitivityTests.cpp
    TemplateTests.cpp
    TestMain.cpp
    ValueTests.cpp
)

target_link_libraries(equilorien_scenarios_tests PRIVATE equilorien_scenarios equilorien_test_support)
target_compile_features(equilorien_scenarios_tests PRIVATE cxx_std_20)

add_test(NAME scenarios COMMAND equilorien_scenarios_tests)
