add_library(equilorien_academics STATIC
    Communication.cpp
    Communication.h
    Entities.cpp
    Entities.h
    Essay.cpp
    Essay.h
    Formula.cpp
    Formula.h
    Goals.cpp
    Goals.h
    GradeStates.h
    Grading.cpp
    Grading.h
    GradingPolicyForms.cpp
    GradingPolicyForms.h
    Objectives.cpp
    Objectives.h
    Preparation.cpp
    Preparation.h
    QuestionOptimization.cpp
    QuestionOptimization.h
    Recovery.cpp
    Recovery.h
    Research.cpp
    Research.h
    Spacing.cpp
    Spacing.h
    Topics.cpp
    Topics.h
)

target_link_libraries(equilorien_academics PUBLIC equilorien_core)

target_compile_features(equilorien_academics PUBLIC cxx_std_20)
