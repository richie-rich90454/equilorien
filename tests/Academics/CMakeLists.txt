add_executable(equilorien_academics_tests
    TestMain.cpp
    EntitiesTests.cpp
    FormulaTests.cpp
    GradingTests.cpp
    ObjectivesTests.cpp
    PreparationTests.cpp
    RecoveryTests.cpp
    TopicsTests.cpp
)

target_link_libraries(equilorien_academics_tests PRIVATE equilorien_academics equilorien_test_support)

add_test(NAME academics COMMAND equilorien_academics_tests)
