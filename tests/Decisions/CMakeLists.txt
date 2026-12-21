add_executable(equilorien_decisions_tests
    AdministrativeConsequenceTests.cpp
    ComparisonTests.cpp
    ConsequenceSlackTests.cpp
    ConfidenceTests.cpp
    DecisionEngineTests.cpp
    ExplanationTests.cpp
    MarginalBenefitTests.cpp
    MetricTests.cpp
    OpportunityCostTests.cpp
    PreferenceValueOfInformationTests.cpp
    RecoveryTests.cpp
    TestMain.cpp
    UncertaintyTests.cpp
)

target_link_libraries(equilorien_decisions_tests PRIVATE equilorien_decisions equilorien_test_support)
target_compile_features(equilorien_decisions_tests PRIVATE cxx_std_20)

add_test(NAME decisions COMMAND equilorien_decisions_tests)
