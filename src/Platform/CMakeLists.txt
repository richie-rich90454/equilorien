add_library(equilorien_platform STATIC
    LogSink.cpp
    LogSink.h
    Paths.cpp
    Paths.h
    PortableMode.cpp
    PortableMode.h
    Services.h
)

target_include_directories(equilorien_platform PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien_platform PUBLIC equilorien_core)
target_compile_features(equilorien_platform PUBLIC cxx_std_20)
