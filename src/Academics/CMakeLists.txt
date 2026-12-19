add_library(equilorien_academics STATIC
    Entities.cpp
    Entities.h
    Formula.cpp
    Formula.h
    GradeStates.h
    Grading.cpp
    Grading.h
    Objectives.cpp
    Objectives.h
    Preparation.cpp
    Preparation.h
    Recovery.cpp
    Recovery.h
    Topics.cpp
    Topics.h
)

target_link_libraries(equilorien_academics PUBLIC equilorien_core)

target_compile_features(equilorien_academics PUBLIC cxx_std_20)
