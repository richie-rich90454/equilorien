# Benchmarks are an optional target: the repository root adds this directory
# only when configured with -DEQUILORIEN_BUILD_BENCHMARKS=ON (default OFF).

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
