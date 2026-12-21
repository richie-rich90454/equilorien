add_library(equilorien_scenarios STATIC
    Comparison.cpp
    Comparison.h
    Dependencies.cpp
    Dependencies.h
    Overlay.cpp
    Overlay.h
    Scenario.cpp
    Scenario.h
    Sensitivity.cpp
    Sensitivity.h
    Templates.cpp
    Templates.h
    Value.cpp
    Value.h
)

target_include_directories(equilorien_scenarios PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien_scenarios PUBLIC equilorien_core)
target_compile_features(equilorien_scenarios PUBLIC cxx_std_20)
