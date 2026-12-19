add_library(equilorien_projects STATIC
    CriticalPath.cpp
    CriticalPath.h
    Milestone.cpp
    Milestone.h
    Project.cpp
    Project.h
    ProjectAnalysis.cpp
    ProjectAnalysis.h
)

target_include_directories(equilorien_projects PUBLIC ${CMAKE_SOURCE_DIR}/src)

target_link_libraries(equilorien_projects PUBLIC equilorien_responsibilities)

target_compile_features(equilorien_projects PUBLIC cxx_std_20)
