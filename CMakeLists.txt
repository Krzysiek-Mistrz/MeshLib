# MeshLib: hardware agnostic flooding mesh, depends on nothing but C...
# ESP-IDF : add this directory to EXTRA_COMPONENT_DIRS, it registers itself as a component named like the folder, so keep it MeshLib
# STM32   : add_subdirectory() it & link the `meshlib` INTERFACE library 2 firmware.
# other   : add src/mesh.c & include/ dir to your build, thats all folks ;)

# standalone build, ie. host tests. Skipped when a firmware or ESP-IDF pulls this dir in.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.16)
    project(MeshLib LANGUAGES C)
endif()

if(COMMAND idf_component_register)
    idf_component_register(
        SRCS "src/mesh.c"
        INCLUDE_DIRS "include")
else()
    add_library(meshlib INTERFACE)
    target_sources(meshlib INTERFACE ${CMAKE_CURRENT_LIST_DIR}/src/mesh.c)
    target_include_directories(meshlib INTERFACE ${CMAKE_CURRENT_LIST_DIR}/include)
endif()

# host tests, standalone only:
#   cmake -S . -B build -DMESH_BUILD_TESTS=ON
#   cmake --build build && ctest --test-dir build --output-on-failure
option(MESH_BUILD_TESTS "Build the host tests" OFF)

if(MESH_BUILD_TESTS AND NOT COMMAND idf_component_register)
    enable_testing()
    add_executable(test_mesh ${CMAKE_CURRENT_LIST_DIR}/tests/test_mesh.c)
    target_link_libraries(test_mesh PRIVATE meshlib)
    target_compile_options(test_mesh PRIVATE -Wall -Wextra -Wpedantic -Werror)
    set_target_properties(test_mesh PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    add_test(NAME mesh COMMAND test_mesh)
endif()
