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

        # Deterministic demonstration driver for the documentation videos.
        # It is not a test: it renders the real window and streams frames.
        add_executable(demo_recorder demo_recorder.cpp demo_datasets.cpp)
        target_link_libraries(demo_recorder PRIVATE equilorien_ui Qt6::Test)
        set_target_properties(demo_recorder PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
        )
        add_test(NAME demo_recorder_script_check
            COMMAND demo_recorder --script
                    ${CMAKE_CURRENT_SOURCE_DIR}/../../scripts/demos/scripts/01-product-overview.json
                    --list-chapters)
        # The driver needs the Qt and MinGW runtime DLLs, which are not on the
        # default test PATH in a developer build.
        get_filename_component(EQUILORIEN_COMPILER_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
        set(EQUILORIEN_TEST_PATH_MODS "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        list(APPEND EQUILORIEN_TEST_PATH_MODS "PATH=path_list_prepend:${EQUILORIEN_COMPILER_BIN}")
        set_tests_properties(demo_recorder_script_check PROPERTIES
            ENVIRONMENT_MODIFICATION "${EQUILORIEN_TEST_PATH_MODS}")
    endif()
endif()
