cmake_minimum_required (VERSION 3.19)

project (t8gui VERSION 0.1.0 DESCRIPTION "Self-hosted web GUI for t8code" LANGUAGES C CXX)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set (CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif ()

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)
set (CMAKE_EXPORT_COMPILE_COMMANDS ON)

option (T8GUI_BUILD_WORKER "Build the t8code compute worker (needs t8code and MPI)" ON)
option (T8GUI_BUILD_SERVER "Build the HTTP server" ON)
option (T8GUI_BUILD_FRONTEND "Build the web frontend with npm (skipped if npm is not found)" ON)
option (T8GUI_BUILD_TESTS "Build the tests" ON)

include (GNUInstallDirs)
include (cmake/T8guiDependencies.cmake)

# Warnings for our own targets only; thirdparty code keeps its own flags.
add_library (t8gui_warnings INTERFACE)
target_compile_options (t8gui_warnings INTERFACE -Wall -Wextra -Wpedantic)

add_subdirectory (src)

if (T8GUI_BUILD_FRONTEND AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/frontend/CMakeLists.txt)
  add_subdirectory (frontend)
endif ()

if (T8GUI_BUILD_TESTS)
  enable_testing ()
  add_subdirectory (test)
endif ()
