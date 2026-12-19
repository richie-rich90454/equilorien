add_executable(equilorien-cli
    Commands.cpp
    Commands.h
    main.cpp
)

target_include_directories(equilorien-cli PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien-cli PRIVATE
    equilorien_core
    equilorien_responsibilities
    equilorien_allocation
    equilorien_scheduling
    equilorien_interoperability
    equilorien_persistence
)
target_compile_features(equilorien-cli PRIVATE cxx_std_20)
