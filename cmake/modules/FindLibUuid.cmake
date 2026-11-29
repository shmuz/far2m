#  LIBUUID_FOUND     - System has libuuid
#  LIBUUID_INCLUDE_DIR - The libuuid include directories
#  LIBUUID_LIBRARIES    - The libraries needed to use libuuid

include(FindPackageHandleStandardArgs)

if(APPLE)
  set(_prev_find_framework ${CMAKE_FIND_FRAMEWORK})
  set(CMAKE_FIND_FRAMEWORK NEVER)
  find_path(LIBUUID_INCLUDE_DIR
      NAMES
        uuid/uuid.h
    )
  set(CMAKE_FIND_FRAMEWORK ${_prev_find_framework})
  unset(_prev_find_framework)

  find_package_handle_standard_args(LibUuid
    REQUIRED_VARS LIBUUID_INCLUDE_DIR
  )

  # On macOS, <uuid/uuid.h> and uuid_* are part of the default SDK sysroot and libSystem.
  set(LIBUUID_INCLUDE_DIRS "")
  set(LIBUUID_LIBRARIES "")
else()
  find_path(LIBUUID_INCLUDE_DIR
      NAMES
        uuid/uuid.h
      PATHS
        /usr/include
        /usr/local/include
        /opt/local/include
    )

  find_library(LIBUUID_LIBRARY
      NAMES
        libuuid
        uuid
      PATHS
        /usr/lib
        /usr/local/lib
        /opt/local/lib
    )

  find_package_handle_standard_args(LibUuid
    REQUIRED_VARS LIBUUID_LIBRARY LIBUUID_INCLUDE_DIR
  )

  set(LIBUUID_INCLUDE_DIRS ${LIBUUID_INCLUDE_DIR})
  set(LIBUUID_LIBRARIES ${LIBUUID_LIBRARY})
endif()

mark_as_advanced(LIBUUID_INCLUDE_DIR LIBUUID_LIBRARY)
