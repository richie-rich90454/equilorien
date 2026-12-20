add_executable(equilorien_corpus_tests
    TestMain.cpp
    ManifestTests.cpp
    AcademicScenarios.cpp
    SchedulingScenarios.cpp
    CoordinationScenarios.cpp
    DecisionScenarios.cpp
    ProjectScenarios.cpp
    DataScenarios.cpp
)

target_link_libraries(equilorien_corpus_tests
    PRIVATE
        equilorien_academics
        equilorien_allocation
        equilorien_scheduling
        equilorien_coordination
        equilorien_decisions
        equilorien_persistence
        equilorien_interoperability
        equilorien_core
        equilorien_test_support
)

add_test(NAME corpus COMMAND equilorien_corpus_tests)
