# Test executables live in one subdirectory per module. Only directories that
# already define a build file are added, so the suite grows as modules land.
file(GLOB TEST_SUBDIRECTORIES LIST_DIRECTORIES true ${CMAKE_CURRENT_SOURCE_DIR}/*)
foreach(test_directory IN LISTS TEST_SUBDIRECTORIES)
    if(IS_DIRECTORY ${test_directory} AND EXISTS ${test_directory}/CMakeLists.txt)
        add_subdirectory(${test_directory})
    endif()
endforeach()
