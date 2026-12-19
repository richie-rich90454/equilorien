add_executable(equilorien_insights_tests
    DurationCalibrationTests.cpp
    ModelQualityTests.cpp
    PreparationCalibrationTests.cpp
    ProposalLifecycleTests.cpp
    TestMain.cpp
    WorkloadAnalysisTests.cpp
)

target_link_libraries(equilorien_insights_tests PRIVATE equilorien_insights equilorien_test_support)

target_compile_features(equilorien_insights_tests PRIVATE cxx_std_20)

add_test(NAME insights COMMAND equilorien_insights_tests)
