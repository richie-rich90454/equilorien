add_library(equilorien_scheduling STATIC
    Entities.h
    LocalSearch.cpp
    LocalSearch.h
    Recurrence.cpp
    Recurrence.h
    Repair.cpp
    Repair.h
    Scheduler.cpp
    Scheduler.h
    SolverBudget.h
    TimeWindows.cpp
    TimeWindows.h
    Validator.cpp
    Validator.h
)

target_include_directories(equilorien_scheduling PUBLIC ${CMAKE_SOURCE_DIR}/src)

target_link_libraries(equilorien_scheduling PUBLIC equilorien_core)

target_compile_features(equilorien_scheduling PUBLIC cxx_std_20)
