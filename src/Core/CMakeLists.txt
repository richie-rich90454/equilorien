add_library(equilorien_core STATIC
    Checked.h
    Log.cpp
    Log.h
    Rational.h
    Result.h
    Time.cpp
    Time.h
    Types.h
    Uuid.cpp
    Uuid.h
)

target_include_directories(equilorien_core PUBLIC ${CMAKE_SOURCE_DIR}/src)

target_compile_features(equilorien_core PUBLIC cxx_std_20)
