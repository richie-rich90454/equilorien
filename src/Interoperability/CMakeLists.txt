add_library(equilorien_interoperability STATIC
    Csv.cpp
    Csv.h
    Ics.cpp
    Ics.h
    Interchange.cpp
    Interchange.h
    Json.cpp
    Json.h
    Ocr.cpp
    Ocr.h
    Timetable.cpp
    Timetable.h
)

target_include_directories(equilorien_interoperability PUBLIC ${CMAKE_SOURCE_DIR}/src)

target_link_libraries(equilorien_interoperability PUBLIC equilorien_core)

target_compile_features(equilorien_interoperability PUBLIC cxx_std_20)
