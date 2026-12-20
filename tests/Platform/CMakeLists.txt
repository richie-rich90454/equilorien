add_executable(equilorien_platform_tests
    LogSinkTests.cpp
    PathSafetyTests.cpp
    PortableModeTests.cpp
    ServicesTests.cpp
    TempDirectory.h
    TestMain.cpp
)

target_link_libraries(equilorien_platform_tests PRIVATE equilorien_platform equilorien_test_support)
target_compile_features(equilorien_platform_tests PRIVATE cxx_std_20)

add_test(NAME platform COMMAND equilorien_platform_tests)
