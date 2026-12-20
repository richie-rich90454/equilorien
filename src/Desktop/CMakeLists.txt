cmake_minimum_required(VERSION 3.24)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(EquilorienDesktop VERSION 0.1.0 LANGUAGES CXX)
    set(EQUILORIEN_DESKTOP_STANDALONE ON)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    option(EQUILORIEN_DESKTOP_BUILD_TESTS "Build the desktop smoke test" ON)

    if(NOT MSVC)
        add_compile_options(-Wall -Wextra -Wpedantic -Wshadow)
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()

# Qt 6.8's macOS package lists the legacy AGL framework in Qt6::Gui's link
# interface, but current macOS SDKs no longer ship it. Qt Widgets does not use
# it, so remove it from the interface when present.
if(APPLE AND TARGET Qt6::Gui)
    get_target_property(_qt_gui_libraries Qt6::Gui INTERFACE_LINK_LIBRARIES)
    if(_qt_gui_libraries)
        set(_filtered)
        foreach(_item IN LISTS _qt_gui_libraries)
            if(_item STREQUAL "AGL")
                list(POP_BACK _filtered)
            elseif(_item MATCHES "^-framework AGL$")
                # dropped entirely
            else()
                list(APPEND _filtered "${_item}")
            endif()
        endforeach()
        set_target_properties(Qt6::Gui PROPERTIES INTERFACE_LINK_LIBRARIES "${_filtered}")
    endif()
endif()

set(EQUILORIEN_DESKTOP_SOURCES
    app/AppSettings.cpp    app/AppSettings.h
    app/LocalizationManager.cpp
    app/LocalizationManager.h
    app/MainWindow.cpp
    app/MainWindow.h
    app/ThemeManager.cpp
    app/ThemeManager.h
    core/NullWorkspaceFacade.cpp
    core/NullWorkspaceFacade.h
    core/WorkspaceFacade.h
    pages/AcademicsPage.cpp
    pages/AcademicsPage.h
    pages/CalendarPage.cpp
    pages/CalendarPage.h
    pages/CoordinationPage.cpp
    pages/CoordinationPage.h
    pages/DecisionsPage.cpp
    pages/DecisionsPage.h
    pages/InsightsPage.cpp
    pages/InsightsPage.h
    pages/ResponsibilitiesPage.cpp
    pages/ResponsibilitiesPage.h
    pages/ScenariosPage.cpp
    pages/ScenariosPage.h
    pages/SettingsPage.cpp
    pages/SettingsPage.h
    pages/TodayPage.cpp
    pages/TodayPage.h
    widgets/AvailabilityGrid.cpp
    widgets/AvailabilityGrid.h
    widgets/CommonWidgets.cpp
    widgets/CommonWidgets.h
    widgets/CurveChart.cpp
    widgets/CurveChart.h
    widgets/WeekGridWidget.cpp
    widgets/WeekGridWidget.h
    widgets/WindowsOcr.cpp
    widgets/WindowsOcr.h
)

# When the desktop module is part of the full project, connect it to the real
# workspace adapter. A standalone desktop build still works with the null facade.
if(TARGET equilorien_application)
    list(APPEND EQUILORIEN_DESKTOP_SOURCES
        core/ApplicationWorkspaceFacade.cpp
        core/ApplicationWorkspaceFacade.h
    )
    set(EQUILORIEN_HAS_BACKEND ON)
endif()

if(TARGET equilorien_interoperability)
    list(APPEND EQUILORIEN_DESKTOP_SOURCES
        widgets/TimetableImportDialog.cpp
        widgets/TimetableImportDialog.h
    )
    set(EQUILORIEN_HAS_INTEROP ON)
endif()

# The UI lives in an object library so the smoke test can link the same code
# without a second compilation unit for every page.
add_library(equilorien_ui OBJECT ${EQUILORIEN_DESKTOP_SOURCES})
target_include_directories(equilorien_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(equilorien_ui PUBLIC Qt6::Widgets)
if(EQUILORIEN_HAS_BACKEND)
    target_link_libraries(equilorien_ui PUBLIC equilorien_application)
    target_compile_definitions(equilorien_ui PUBLIC EQUILORIEN_HAS_BACKEND)
    # The workspace facade bridges to the domain modules for scenario,
    # coordination and calibration rules.
    foreach(domain_module equilorien_scenarios equilorien_coordination equilorien_insights)
        if(TARGET ${domain_module})
            target_link_libraries(equilorien_ui PUBLIC ${domain_module})
        endif()
    endforeach()
endif()
if(TARGET equilorien_platform)
    target_link_libraries(equilorien_ui PUBLIC equilorien_platform)
    target_compile_definitions(equilorien_ui PUBLIC EQUILORIEN_HAS_PLATFORM)
endif()
if(EQUILORIEN_HAS_INTEROP)
    target_link_libraries(equilorien_ui PUBLIC equilorien_interoperability)
    target_compile_definitions(equilorien_ui PUBLIC EQUILORIEN_HAS_INTEROP)
endif()
set_target_properties(equilorien_ui PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    AUTOMOC ON
)

add_executable(equilorien WIN32 main.cpp)
target_link_libraries(equilorien PRIVATE equilorien_ui Qt6::Widgets)
set_target_properties(equilorien PROPERTIES
    WIN32_EXECUTABLE TRUE
    OUTPUT_NAME equilorien
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    AUTOMOC ON
)

# Translation catalogs are embedded at :/i18n. Empty or partial catalogs fall
# back to English at run time; `cmake --build ... --target update_translations`
# refreshes them from the sources.
set(EQUILORIEN_TS_FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/../../resources/translations/equilorien_de.ts
    ${CMAKE_CURRENT_SOURCE_DIR}/../../resources/translations/equilorien_zh_CN.ts
)
find_package(Qt6 QUIET COMPONENTS LinguistTools)
if(Qt6LinguistTools_FOUND AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../resources/translations/equilorien_de.ts)
    qt_add_translations(equilorien
        TS_FILES ${EQUILORIEN_TS_FILES}
        RESOURCE_PREFIX "/i18n"
        LUPDATE_OPTIONS -recursive ${CMAKE_CURRENT_SOURCE_DIR}
    )
endif()

if(EQUILORIEN_DESKTOP_STANDALONE AND EQUILORIEN_DESKTOP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../tests/Desktop
                     ${CMAKE_BINARY_DIR}/tests/Desktop)
endif()
