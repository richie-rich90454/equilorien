add_library(equilorien_persistence STATIC
    Attachments.cpp
    Attachments.h
    Connection.cpp
    Connection.h
    Database.cpp
    Database.h
    Internal.cpp
    Internal.h
    Records.h
    Repositories.cpp
    Repositories.h
    RepositoriesAcademics.cpp
    RepositoriesAnalysis.cpp
    RepositoriesProjects.cpp
    RepositoriesScheduling.cpp
    RepositorySupport.h
    Schema.cpp
    Schema.h
    Statement.cpp
    Statement.h
    Transaction.cpp
    Transaction.h
)

target_include_directories(equilorien_persistence PUBLIC ${CMAKE_SOURCE_DIR}/src)

target_link_libraries(equilorien_persistence PUBLIC equilorien_core)

# SQLite lives inside this module's build tree.
add_subdirectory(${CMAKE_SOURCE_DIR}/third_party/sqlite ${CMAKE_BINARY_DIR}/third_party/sqlite)
target_link_libraries(equilorien_persistence PRIVATE sqlite3)

target_compile_features(equilorien_persistence PUBLIC cxx_std_20)
