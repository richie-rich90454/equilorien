add_executable(equilorien_explanations_tests
    CounterfactualTests.cpp
    RendererTests.cpp
    TemplatesTests.cpp
    TestMain.cpp
)

target_link_libraries(equilorien_explanations_tests PRIVATE equilorien_explanations equilorien_test_support)
target_compile_features(equilorien_explanations_tests PRIVATE cxx_std_20)

add_test(NAME explanations COMMAND equilorien_explanations_tests)
