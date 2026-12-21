add_executable(equilorien_interoperability_tests
    CsvTests.cpp
    IcsTests.cpp
    InterchangeTests.cpp
    JsonTests.cpp
    InterchangePropertyTests.cpp
    OcrTests.cpp
    main.cpp
)

target_link_libraries(equilorien_interoperability_tests PRIVATE
    equilorien_interoperability
    equilorien_test_support
)

add_test(NAME interoperability COMMAND equilorien_interoperability_tests)
