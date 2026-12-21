add_executable(equilorien_persistence_tests
    test_main.cpp
    TestSupport.h
    ConnectionTests.cpp
    CompatibilityTests.cpp
    MigrationTests.cpp
    BackupTests.cpp
    RepositoryTests.cpp
    RepositoryExtensionTests.cpp
    CoordinationTests.cpp
    AttachmentTests.cpp
    AggregateRepositoryTests.cpp
    CommitmentRepositoryTests.cpp
    StructureRepositoryTests.cpp
    AcademicRepositoryTests.cpp
    AnalysisRepositoryTests.cpp
    DurabilityTests.cpp
    AtomicityPropertyTests.cpp
)

target_link_libraries(equilorien_persistence_tests
    PRIVATE
        equilorien_persistence
        equilorien_test_support
)

add_test(NAME persistence COMMAND equilorien_persistence_tests)
