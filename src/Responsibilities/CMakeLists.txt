add_library(equilorien_responsibilities STATIC
    Dependencies.cpp
    Dependencies.h
    Goal.cpp
    Goal.h
    Lifecycle.cpp
    ModelFamilies.cpp
    ModelFamilies.h
    Profile.cpp
    Profile.h
    Progress.cpp
    Progress.h
    Registry.cpp
    Registry.h
    Responsibility.h
    Validation.cpp
    Validation.h
)

target_include_directories(equilorien_responsibilities PUBLIC ${CMAKE_SOURCE_DIR}/src)

target_link_libraries(equilorien_responsibilities PUBLIC equilorien_core)

target_compile_features(equilorien_responsibilities PUBLIC cxx_std_20)
