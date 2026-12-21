add_library(equilorien_application STATIC
    AcademicConfiguration.cpp
    AcademicConfiguration.h
    AcademicPlanner.cpp
    AcademicPlanner.h
    Command.h
    Counterfactual.cpp
    Counterfactual.h
    DemoWorkspace.cpp
    DemoWorkspace.h
    FollowUps.cpp
    FollowUps.h
    JobRunner.cpp
    JobRunner.h
    PlanRevision.cpp
    PlanRevision.h
    PlanningPipeline.cpp
    PlanningPipeline.h
    QuickCapture.cpp
    QuickCapture.h
    RecurrenceSeries.cpp
    RecurrenceSeries.h
    StateRevision.h
    UndoStack.cpp
    UndoStack.h
    Workspace.cpp
    Workspace.h
)

target_include_directories(equilorien_application PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(equilorien_application PUBLIC
    equilorien_core
    equilorien_academics
    equilorien_allocation
    equilorien_explanations
    equilorien_persistence
    equilorien_responsibilities
    equilorien_scheduling
)
target_compile_features(equilorien_application PUBLIC cxx_std_20)
