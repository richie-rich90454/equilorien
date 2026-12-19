add_library(equilorien_decisions STATIC
    Comparison.cpp
    Comparison.h
    Consequences.cpp
    Consequences.h
    Explanation.cpp
    Explanation.h
    MarginalBenefit.cpp
    MarginalBenefit.h
    Metrics.cpp
    Metrics.h
    Models.h
    OpportunityCost.cpp
    OpportunityCost.h
    Preferences.cpp
    Preferences.h
    Recovery.cpp
    Recovery.h
    Slack.cpp
    Slack.h
    Uncertainty.cpp
    Uncertainty.h
    ValueOfInformation.cpp
    ValueOfInformation.h
)

target_include_directories(equilorien_decisions PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien_decisions PUBLIC equilorien_core)
target_compile_features(equilorien_decisions PUBLIC cxx_std_20)
