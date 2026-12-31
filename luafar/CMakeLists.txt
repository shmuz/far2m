
project(luafar)

set(TOOLS "${CMAKE_BINARY_DIR}/tools" CACHE STRING "")
set(FARLUATOOL "${TOOLS}/lua")

set(FARSRC "${CMAKE_SOURCE_DIR}/far/src")
set(SDK "${CMAKE_SOURCE_DIR}/far/far2sdk")
set(FLAG_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/src/makeflags.lua")

add_custom_command(
    OUTPUT  farflags.c    # Treated as relative to CMAKE_CURRENT_BINARY_DIR
    COMMAND ${FARLUATOOL} ${FLAG_SCRIPT} ${SDK} > farflags.c
    DEPENDS
      ${SDK}/far3parts.h
      ${SDK}/farcolor.h
      ${SDK}/farkeys.h
      ${SDK}/farplug-wide.h
      ${FARSRC}/DlgGuid.hpp
      ${FLAG_SCRIPT}
      ${FARLUATOOL}
)

set(SOURCES
  ${CMAKE_CURRENT_BINARY_DIR}/farflags.c
  src/lf_advcontrol.c
  src/lf_bit64.c
  src/lf_dialog.c
  src/lf_editor.c
  src/lf_exported.c
  src/lf_farhost.cpp
  src/lf_farlibs.cpp
  src/lf_flags.c
  src/lf_luamacro.c
  src/lf_macro.c
  src/lf_panel.c
  src/lf_regex.c
  src/lf_service.c
  src/lf_slnunico.c
  src/lf_sqlite3.c
  src/lf_string.c
  src/lf_sysutils.c
  src/lf_timer.c
  src/lf_usercontrol.c
  src/lf_utf8lib.c
  src/lf_util.c
  src/lf_viewer.c
  src/lf_win.c
  src/LPeg/lpcap.c
  src/LPeg/lpcode.c
  src/LPeg/lpcset.c
  src/LPeg/lpprint.c
  src/LPeg/lptree.c
  src/LPeg/lpvm.c
)

add_library (${PROJECT_NAME} SHARED ${SOURCES})
set_property(TARGET ${PROJECT_NAME} PROPERTY C_STANDARD 11)
target_include_directories(${PROJECT_NAME} PRIVATE ${LIBLUA_INCLUDE_DIRS})

if (${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
  target_link_libraries(${PROJECT_NAME} utils ${LIBLUA_LIBRARIES})
  target_link_options(${PROJECT_NAME} PRIVATE -Wl,-undefined,dynamic_lookup)
else()
  target_link_libraries(${PROJECT_NAME} utils)
endif()

if (LibUuid_FOUND)
  set (CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DHAS_UUID")
  target_include_directories(${PROJECT_NAME} PRIVATE ${LIBUUID_INCLUDE_DIRS})
  target_link_libraries(${PROJECT_NAME} ${LIBUUID_LIBRARIES})
endif()

find_package(SQLite3 REQUIRED)
target_link_libraries(${PROJECT_NAME} SQLite::SQLite3)

include(CMakePushCheckState)
include(CheckCSourceCompiles)

get_directory_property(_luafar_inc_dirs INCLUDE_DIRECTORIES)
cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_INCLUDES ${_luafar_inc_dirs} ${SQLite3_INCLUDE_DIRS})
set(_saved_try_compile_target_type "${CMAKE_TRY_COMPILE_TARGET_TYPE}")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
check_c_source_compiles("
  #include <sqlite3.h>
  int main(void) {
    int (*volatile p1)(sqlite3*, int) = sqlite3_enable_load_extension;
    int (*volatile p2)(sqlite3*, const char*, const char*, char**) = sqlite3_load_extension;
    return !p1 || !p2;
  }
" HAVE_SQLITE3_LOAD_EXTENSION)
if (_saved_try_compile_target_type)
  set(CMAKE_TRY_COMPILE_TARGET_TYPE "${_saved_try_compile_target_type}")
else()
  unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
endif()
cmake_pop_check_state()

target_compile_definitions(${PROJECT_NAME} PRIVATE -DWINPORT_DIRECT -DFAR_DONT_USE_INTERNALS)
if (NOT HAVE_SQLITE3_LOAD_EXTENSION)
  target_compile_definitions(${PROJECT_NAME} PRIVATE SQLITE_OMIT_LOAD_EXTENSION=1)
endif()

target_include_directories(${PROJECT_NAME} PRIVATE ${SDK})
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/WinPort)

set_target_properties(${PROJECT_NAME}
  PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${INSTALL_DIR}/Plugins/luafar"
    PREFIX ""
    SUFFIX ".so")

foreach(elem "luafar2m_manual.chm" "macroapi_manual_linux.chm")
  configure_file("manuals/${elem}" "${INSTALL_DIR}/Manuals/${elem}" COPYONLY)
endforeach()

add_custom_target(lua_share ALL
  COMMAND "cp" "-rf" "${CMAKE_CURRENT_SOURCE_DIR}/lua_share" "${INSTALL_DIR}/Plugins/luafar/"
)

set(LUAFAR_OK "OK" PARENT_SCOPE)
