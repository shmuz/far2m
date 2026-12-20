
project(SimpleIndent)

set(SOURCES
../_common/GlobalInfo.c
src/SimpleIndent.cpp
)

add_library (SimpleIndent MODULE ${SOURCES})

target_link_libraries(SimpleIndent utils far2m)

target_compile_definitions(SimpleIndent PRIVATE -DWINPORT_DIRECT -DUNICODE -DFAR_DONT_USE_INTERNALS)

target_include_directories(SimpleIndent PRIVATE src)
target_include_directories(SimpleIndent PRIVATE ${CMAKE_SOURCE_DIR}/WinPort)
target_include_directories(SimpleIndent PRIVATE ${CMAKE_SOURCE_DIR}/far/far2sdk)

set_target_properties(SimpleIndent
    PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${INSTALL_DIR}/Plugins/SimpleIndent/plug"
        PREFIX ""
        SUFFIX ".far-plug-wide")

