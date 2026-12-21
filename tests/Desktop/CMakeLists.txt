# Built when the desktop module is configured standalone, or when the root
# project adds this directory after src/Desktop (equilorien_ui then exists).
if(TARGET equilorien_ui)
    find_package(Qt6 QUIET COMPONENTS Test)
    if(Qt6_FOUND)
        add_executable(desktop_smoke tst_desktop_smoke.cpp)
        target_link_libraries(desktop_smoke PRIVATE equilorien_ui Qt6::Test)
        set_target_properties(desktop_smoke PROPERTIES
            AUTOMOC ON
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
        )
        add_test(NAME desktop_smoke COMMAND desktop_smoke -platform offscreen)

        add_executable(desktop_features tst_desktop_features.cpp)
        target_link_libraries(desktop_features PRIVATE equilorien_ui Qt6::Test)
        set_target_properties(desktop_features PROPERTIES
            AUTOMOC ON
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
        )
        add_test(NAME desktop_features COMMAND desktop_features -platform offscreen)

        add_executable(desktop_academic_workflows tst_academic_workflows.cpp)
        target_link_libraries(desktop_academic_workflows PRIVATE equilorien_ui Qt6::Test)
        set_target_properties(desktop_academic_workflows PROPERTIES
            AUTOMOC ON
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
        )
        add_test(NAME desktop_academic_workflows COMMAND desktop_academic_workflows -platform offscreen)
    endif()
endif()
