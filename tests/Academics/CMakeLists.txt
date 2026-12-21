add_executable(equilorien_academics_tests
    TestMain.cpp
    CommunicationTests.cpp
    EntitiesTests.cpp
    EssayTests.cpp
    FormulaTests.cpp
    GoalsTests.cpp
    GradingPolicyFormsTests.cpp
    GradingRobustnessTests.cpp
    GradingPropertyTests.cpp
    GradingTests.cpp
    ObjectivesTests.cpp
    PreparationTests.cpp
    QuestionOptimizationTests.cpp
    RecoveryTests.cpp
    ResearchTests.cpp
    SpacingTests.cpp
    TopicsTests.cpp
)

target_link_libraries(equilorien_academics_tests PRIVATE equilorien_academics equilorien_test_support)

add_test(NAME academics COMMAND equilorien_academics_tests)
