# Benchmarks are an optional target: the repository root does not add this
# directory by default. Configure with
#   cmake ... -DCMAKE_PROJECT_INCLUDE=benchmarks/CMakeLists.txt
# or add `add_subdirectory(benchmarks)` to the root CMakeLists.txt.

add_executable(equilorien-benchmarks ${CMAKE_CURRENT_LIST_DIR}/benchmark.cpp)

target_include_directories(equilorien-benchmarks PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien-benchmarks PRIVATE
    equilorien_core
    equilorien_allocation
    equilorien_scheduling
    equilorien_insights
)
target_compile_features(equilorien-benchmarks PRIVATE cxx_std_20)

if(WIN32)
    target_link_libraries(equilorien-benchmarks PRIVATE psapi)
endif()
