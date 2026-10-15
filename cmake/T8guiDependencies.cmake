# Thirdparty dependencies of t8gui.
#
#  - t8code (worker only): either the pinned release, fetched and built as part of this project (FETCH, default),
#    or an installed t8code found via find_package (SYSTEM), e.g. a development build.
#  - cpp-httplib and nlohmann/json (server and worker protocol), header-only, fetched at a pinned version.

include (FetchContent)

set (T8GUI_T8CODE_PROVIDER "FETCH" CACHE STRING
     "Where t8code comes from: FETCH builds the pinned release, SYSTEM uses find_package (T8CODE)")
set_property (CACHE T8GUI_T8CODE_PROVIDER PROPERTY STRINGS FETCH SYSTEM)
set (T8GUI_T8CODE_GIT_TAG "v4.0.0-26.10" CACHE STRING "t8code release fetched when T8GUI_T8CODE_PROVIDER=FETCH")
option (T8GUI_T8CODE_ENABLE_VTK "Build the fetched t8code with VTK (enables the VTK reader)" OFF)
option (T8GUI_T8CODE_ENABLE_OCC "Build the fetched t8code with OpenCASCADE (enables CAD geometry)" OFF)

# ---- nlohmann/json (server and worker) ----
if (T8GUI_BUILD_SERVER OR T8GUI_BUILD_WORKER)
  FetchContent_Declare (nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable (nlohmann_json)
endif ()

# ---- cpp-httplib (server) ----
if (T8GUI_BUILD_SERVER)
  # Plain HTTP on localhost: no TLS or compression backends.
  set (HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set (HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set (HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set (HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set (HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare (httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.61.0.tar.gz
    URL_HASH SHA256=f03bdb0bee4911d6db0335bc103f0f441ae70c527e993c1f4b3f177586b042d3
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable (httplib)
endif ()

# ---- t8code (worker) ----
if (T8GUI_BUILD_WORKER)
  if (T8GUI_T8CODE_PROVIDER STREQUAL "FETCH")
    message (STATUS "t8gui: building t8code ${T8GUI_T8CODE_GIT_TAG} from source")
    if (CMAKE_BUILD_TYPE STREQUAL "Debug")
      message (WARNING "t8gui: CMAKE_BUILD_TYPE is Debug, so t8code is built without optimization and with its "
                       "debug checks; forest operations are about 10 times slower. Use -DCMAKE_BUILD_TYPE=Release "
                       "unless you are debugging t8code.")
    endif ()
    # Only the library itself is needed.
    set (T8CODE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_TPL_TESTS OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_TPL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_TUTORIALS OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_DOCUMENTATION OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_FORTRAN_INTERFACE OFF CACHE BOOL "" FORCE)
    set (T8CODE_BUILD_MESH_HANDLE OFF CACHE BOOL "" FORCE)
    set (T8CODE_ENABLE_MPI ON CACHE BOOL "" FORCE)
    set (T8CODE_ENABLE_VTK ${T8GUI_T8CODE_ENABLE_VTK} CACHE BOOL "" FORCE)
    set (T8CODE_ENABLE_OCC ${T8GUI_T8CODE_ENABLE_OCC} CACHE BOOL "" FORCE)
    # Link t8code, libsc and p4est statically into the worker: one self-contained binary, no rpath issues.
    set (T8CODE_BUILD_AS_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
    set (BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    # t8code always fetches googletest; keep it out of our install tree.
    set (INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set (BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    # Download t8code without adding it yet (SOURCE_SUBDIR has no CMakeLists.txt).
    FetchContent_Declare (t8code
      GIT_REPOSITORY https://github.com/DLR-AMR/t8code.git
      GIT_TAG ${T8GUI_T8CODE_GIT_TAG}
      GIT_SHALLOW TRUE
      SOURCE_SUBDIR t8gui-populate-only)
    FetchContent_MakeAvailable (t8code)
    # t8code fetches libsc, p4est and googletest shallow at pinned commits. A shallow clone of a commit only works
    # while the commit is a branch tip, so declare them non-shallow first; the first declaration wins.
    file (READ "${t8code_SOURCE_DIR}/cmake/thirdparty.json" t8gui_thirdparty_json)
    string (JSON t8gui_thirdparty_count LENGTH "${t8gui_thirdparty_json}" thirdparty)
    math (EXPR t8gui_thirdparty_last "${t8gui_thirdparty_count} - 1")
    foreach (index RANGE ${t8gui_thirdparty_last})
      string (JSON dep_name GET "${t8gui_thirdparty_json}" thirdparty ${index} name)
      string (JSON dep_url GET "${t8gui_thirdparty_json}" thirdparty ${index} source url)
      string (JSON dep_ref GET "${t8gui_thirdparty_json}" thirdparty ${index} source ref)
      FetchContent_Declare (${dep_name} GIT_REPOSITORY ${dep_url} GIT_TAG ${dep_ref} GIT_SHALLOW FALSE)
    endforeach ()
    if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.25)
      add_subdirectory (${t8code_SOURCE_DIR} ${t8code_BINARY_DIR} EXCLUDE_FROM_ALL SYSTEM)
    else ()
      add_subdirectory (${t8code_SOURCE_DIR} ${t8code_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif ()
    # t8code is usually compiled with mpicxx. With a plain C++ compiler its sources would pull in the deprecated
    # MPI C++ bindings via mpi.h and then require libmpi_cxx; skip them, t8code only uses the C API.
    target_compile_definitions (T8 PRIVATE OMPI_SKIP_MPICXX=1 MPICH_SKIP_MPICXX=1)
  elseif (T8GUI_T8CODE_PROVIDER STREQUAL "SYSTEM")
    # An installed t8code ships the configs of its bundled sc and p4est next to its own config.
    if (DEFINED T8CODE_DIR)
      if (NOT DEFINED SC_DIR)
        set (SC_DIR "${T8CODE_DIR}")
      endif ()
      if (NOT DEFINED P4EST_DIR)
        set (P4EST_DIR "${T8CODE_DIR}")
      endif ()
    endif ()
    find_package (T8CODE 4 CONFIG REQUIRED)
    message (STATUS "t8gui: using installed t8code ${T8CODE_VERSION} from ${T8CODE_DIR}")
  else ()
    message (FATAL_ERROR "T8GUI_T8CODE_PROVIDER must be FETCH or SYSTEM, got '${T8GUI_T8CODE_PROVIDER}'")
  endif ()
  find_package (MPI REQUIRED COMPONENTS C OPTIONAL_COMPONENTS CXX)

  # Everything that talks to t8code links this target. Skipping the deprecated MPI C++ bindings keeps
  # Open MPI / MPICH from requiring libmpi_cxx when mpi.h is included from C++.
  add_library (t8gui_t8code INTERFACE)
  target_link_libraries (t8gui_t8code INTERFACE T8CODE::T8 MPI::MPI_C)
  target_compile_definitions (t8gui_t8code INTERFACE OMPI_SKIP_MPICXX=1 MPICH_SKIP_MPICXX=1)
  if (T8GUI_T8CODE_PROVIDER STREQUAL "SYSTEM" AND TARGET MPI::MPI_CXX)
    # An installed t8code built with mpicxx may reference the MPI C++ bindings.
    target_link_libraries (t8gui_t8code INTERFACE MPI::MPI_CXX)
  endif ()
endif ()
