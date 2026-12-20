add_library(equilorien_coordination STATIC
    Availability.cpp
    Availability.h
    AvailabilityPackage.cpp
    AvailabilityPackage.h
    BranchAndBound.cpp
    BranchAndBound.h
    ClubGroups.cpp
    ClubGroups.h
    Fairness.cpp
    Fairness.h
    Ids.h
    Ingestion.cpp
    Ingestion.h
    Json.cpp
    Json.h
    Matching.cpp
    Matching.h
    Meeting.cpp
    Meeting.h
    OfflineForm.cpp
    OfflineForm.h
    Participant.h
    Reconciliation.cpp
    Reconciliation.h
    Rooms.cpp
    Rooms.h
    TimeUtils.h
    Tutoring.cpp
    Tutoring.h
    World.cpp
    World.h
)

target_include_directories(equilorien_coordination PUBLIC ${CMAKE_SOURCE_DIR}/src)

target_link_libraries(equilorien_coordination PUBLIC equilorien_core)

target_compile_features(equilorien_coordination PUBLIC cxx_std_20)
