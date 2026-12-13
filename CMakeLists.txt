# MeshLib: hardware agnostic flooding mesh, depends on nothing but C...
# ESP-IDF : add this directory to EXTRA_COMPONENT_DIRS, it registers itself as a component named like the folder, so keep it MeshLib
# STM32   : add_subdirectory() it & link the `meshlib` INTERFACE library 2 firmware.
# other   : add src/mesh.c & include/ dir to your build, thats all folks ;)

if(COMMAND idf_component_register)
    idf_component_register(
        SRCS "src/mesh.c"
        INCLUDE_DIRS "include")
else()
    add_library(meshlib INTERFACE)
    target_sources(meshlib INTERFACE ${CMAKE_CURRENT_LIST_DIR}/src/mesh.c)
    target_include_directories(meshlib INTERFACE ${CMAKE_CURRENT_LIST_DIR}/include)
endif()
