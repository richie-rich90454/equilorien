add_library(equilorien_allocation STATIC
    Alternatives.cpp
    Alternatives.h
    Allocator.h
    DynamicProgram.cpp
    GroupedAllocator.cpp
    MarginalAllocator.cpp
    MinimumSacrifice.cpp
    MinimumSacrifice.h
    Types.cpp
    Types.h
)

target_include_directories(equilorien_allocation PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien_allocation PUBLIC equilorien_core)
target_compile_features(equilorien_allocation PUBLIC cxx_std_20)
