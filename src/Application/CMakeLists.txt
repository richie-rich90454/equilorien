add_library(equilorien_application STATIC
    AcademicPlanner.cpp
    AcademicPlanner.h
    Command.h
    QuickCapture.cpp
    QuickCapture.h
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
    equilorien_persistence
    equilorien_responsibilities
)
target_compile_features(equilorien_application PUBLIC cxx_std_20)
