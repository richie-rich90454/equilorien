cmake_minimum_required(VERSION 3.24)

project(Equilorien
    VERSION 0.1.0
    DESCRIPTION "Universal personal planning, decision optimization and resource allocation"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wshadow)
endif()

option(EQUILORIEN_BUILD_DESKTOP "Build the Qt Widgets desktop application" ON)
option(EQUILORIEN_BUILD_CLI "Build the headless command-line tool" ON)
option(EQUILORIEN_BUILD_TESTS "Build the test suite" ON)
option(EQUILORIEN_BUILD_BENCHMARKS "Build the planning-core benchmarks" OFF)

# Modules are added as they exist so that the project can be built incrementally
# while parallel work is in progress.
set(EQUILORIEN_MODULES
    Core
    Responsibilities
    Academics
    Projects
    Decisions
    Allocation
    Scheduling
    Scenarios
    Coordination
    Insights
    Explanations
    Persistence
    Interoperability
    Platform
    Application
)

foreach(module IN LISTS EQUILORIEN_MODULES)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/${module}/CMakeLists.txt)
        add_subdirectory(src/${module})
    endif()
endforeach()

if(EQUILORIEN_BUILD_DESKTOP AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/Desktop/CMakeLists.txt)
    add_subdirectory(src/Desktop)
endif()

if(EQUILORIEN_BUILD_CLI AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/Cli/CMakeLists.txt)
    add_subdirectory(src/Cli)
endif()

if(EQUILORIEN_BUILD_TESTS)
    enable_testing()
    add_library(equilorien_test_support INTERFACE)
    target_include_directories(equilorien_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(equilorien_test_support INTERFACE equilorien_core)
    add_subdirectory(tests)
endif()

if(EQUILORIEN_BUILD_BENCHMARKS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/CMakeLists.txt)
    add_subdirectory(benchmarks)
endif()
