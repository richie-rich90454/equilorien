add_library(equilorien_insights STATIC
    CalibrationProposal.cpp
    CalibrationProposal.h
    DurationCalibration.cpp
    DurationCalibration.h
    ModelQuality.cpp
    ModelQuality.h
    Observations.h
    PreparationCalibration.cpp
    PreparationCalibration.h
    Statistics.cpp
    Statistics.h
    WorkloadAnalysis.cpp
    WorkloadAnalysis.h
)

target_link_libraries(equilorien_insights PUBLIC equilorien_core)

target_compile_features(equilorien_insights PUBLIC cxx_std_20)
