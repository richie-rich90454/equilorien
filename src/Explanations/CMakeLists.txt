add_library(equilorien_explanations STATIC
    Counterfactual.cpp
    Counterfactual.h
    Renderer.cpp
    Renderer.h
    Templates.cpp
    Templates.h
    Trace.h
)

target_include_directories(equilorien_explanations PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien_explanations PUBLIC equilorien_core)
target_compile_features(equilorien_explanations PUBLIC cxx_std_20)
