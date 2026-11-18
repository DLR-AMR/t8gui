# Thirdparty dependencies of t8gui.
#
#  - t8code (worker only): either the pinned release, fetched and built as part of this project (FETCH, default),
#    or an installed t8code found via find_package (SYSTEM), e.g. a development build.
#  - cpp-httplib and nlohmann/json (server and worker protocol), header-only, fetched at a pinned version.

include (FetchContent)

# ---- Certificates for downloads ----
# Downloads always verify TLS certificates. CMake, git and Node.js from conda, pip or nvm check them against CA lists
# of their own, which lack the root certificate that IT installs into the system's CA store for a TLS-inspecting
# proxy; CMake's error then suggests turning verification off. So CMake, git and npm (frontend/CMakeLists.txt) all
# get one CA file: CMAKE_TLS_CAINFO if given, else SSL_CERT_FILE, else the system's.
if (NOT CMAKE_TLS_CAINFO AND DEFINED ENV{CMAKE_TLS_CAINFO})
  set (CMAKE_TLS_CAINFO "$ENV{CMAKE_TLS_CAINFO}")
endif ()
if (NOT CMAKE_TLS_CAINFO AND DEFINED ENV{SSL_CERT_FILE})
  set (CMAKE_TLS_CAINFO "$ENV{SSL_CERT_FILE}")
endif ()
if (NOT CMAKE_TLS_CAINFO)
  foreach (t8gui_ca_bundle /etc/ssl/certs/ca-certificates.crt /etc/pki/tls/certs/ca-bundle.crt /etc/ssl/ca-bundle.pem
                           /etc/ssl/cert.pem)
    if (EXISTS ${t8gui_ca_bundle})
      set (CMAKE_TLS_CAINFO ${t8gui_ca_bundle})
      break ()
    endif ()
  endforeach ()
endif ()
if (CMAKE_TLS_CAINFO)
  if (NOT EXISTS "${CMAKE_TLS_CAINFO}")
    message (FATAL_ERROR "t8gui: the CA file ${CMAKE_TLS_CAINFO} (CMAKE_TLS_CAINFO or SSL_CERT_FILE) does not exist")
  endif ()
  # FetchContent passes CMAKE_TLS_CAINFO to its own downloads only. Every git process of this configure run inherits
  # the environment, including the clones of submodules and of t8code's dependencies.
  set (ENV{GIT_SSL_CAINFO} "${CMAKE_TLS_CAINFO}")
endif ()
# CMake before 3.31 does not verify by default; 3.30 and later take the default from the environment.
if (NOT DEFINED CMAKE_TLS_VERIFY)
  if (DEFINED ENV{CMAKE_TLS_VERIFY})
    set (CMAKE_TLS_VERIFY "$ENV{CMAKE_TLS_VERIFY}")
  else ()
    set (CMAKE_TLS_VERIFY ON)
  endif ()
endif ()
if (NOT CMAKE_TLS_VERIFY)
  message (WARNING "t8gui: CMAKE_TLS_VERIFY is off, so downloads are not checked for tampering. t8gui does not need "
                   "this: unset it, and if certificates cannot be verified, see \"Downloads and certificates\" in "
                   "INSTALL.md.")
elseif (NOT FETCHCONTENT_FULLY_DISCONNECTED AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON
        AND NOT EXISTS "${FETCHCONTENT_BASE_DIR}/nlohmann_json-src")
  # Before the first download, check the certificates once: FetchContent's errors for this are long and recommend
  # turning verification off.
  file (DOWNLOAD https://github.com/robots.txt STATUS t8gui_tls_status TIMEOUT 60)
  list (GET t8gui_tls_status 0 t8gui_tls_code)
  list (GET t8gui_tls_status 1 t8gui_tls_message)
  # curl's error codes for TLS handshakes, certificates and CA files.
  if (t8gui_tls_code MATCHES "^(35|51|53|54|58|59|60|64|66|77|80|82|83|90|91)$")
    set (t8gui_ca_file "${CMAKE_TLS_CAINFO}")
    if (NOT t8gui_ca_file)
      set (t8gui_ca_file "the CA list built into CMake (no system CA bundle was found)")
    endif ()
    message (FATAL_ERROR
      "t8gui: the TLS certificate of github.com cannot be verified (${t8gui_tls_message}), so t8code and the other "
      "dependencies cannot be downloaded safely. Certificates are checked against "
      "${t8gui_ca_file}.\n"
      "This usually means that the network inspects TLS, for example through a company proxy, and that the root "
      "certificate of that proxy is not in this file. Either\n"
      "  - add your organization's root certificate to the system's CA store (Debian and Ubuntu: copy it as a .crt "
      "file to /usr/local/share/ca-certificates/ and run 'sudo update-ca-certificates'), or\n"
      "  - pass a CA file that contains it: -DCMAKE_TLS_CAINFO=<file>.\n"
      "t8gui uses the same file for git and npm. Do not turn verification off (CMAKE_TLS_VERIFY=0). See \"Downloads "
      "and certificates\" in INSTALL.md.")
  endif ()
endif ()

# Give extracted archives the time of extraction, so that a changed archive rebuilds what depends on it. CMake 3.24
# introduced this policy and DOWNLOAD_EXTRACT_TIMESTAMP; older versions know neither.
if (POLICY CMP0135)
  cmake_policy (SET CMP0135 NEW)
endif ()

set (T8GUI_T8CODE_PROVIDER "FETCH" CACHE STRING
     "Where t8code comes from: FETCH builds the pinned release, SYSTEM uses find_package (T8CODE)")
set_property (CACHE T8GUI_T8CODE_PROVIDER PROPERTY STRINGS FETCH SYSTEM)
# The t8code release fetched when T8GUI_T8CODE_PROVIDER=FETCH. It lives in a file of its own, so that an update
# changes only that file; the release workflow (.github/workflows/tag-release.yml) reads it too. Editing it reruns
# the configure step.
file (READ "${CMAKE_CURRENT_LIST_DIR}/t8code-version.txt" T8GUI_T8CODE_GIT_TAG)
string (STRIP "${T8GUI_T8CODE_GIT_TAG}" T8GUI_T8CODE_GIT_TAG)
set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/t8code-version.txt")
option (T8GUI_T8CODE_ENABLE_VTK "Build the fetched t8code with VTK (enables the VTK reader)" OFF)
option (T8GUI_T8CODE_ENABLE_OCC "Build the fetched t8code with OpenCASCADE (enables CAD geometry)" OFF)
option (T8GUI_T8CODE_ENABLE_EIGEN "Build the fetched t8code with Eigen (enables the RBF mesh deformation; needs OCC)" OFF)
option (T8GUI_T8CODE_ENABLE_GMSH "Build the fetched t8code with Gmsh (enables the DGM mesh deformation; needs OCC)" OFF)

# License files of the C++ libraries that are fetched and linked into the binaries, as "name=path". The web
# interface build collects them into the licenses.txt of the UI (frontend/CMakeLists.txt). An installed t8code
# (SYSTEM) brings its own license.
set (T8GUI_LICENSE_FILES "")

# ---- nlohmann/json (server and worker) ----
if (T8GUI_BUILD_SERVER OR T8GUI_BUILD_WORKER)
  FetchContent_Declare (nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
  FetchContent_MakeAvailable (nlohmann_json)
  list (APPEND T8GUI_LICENSE_FILES "nlohmann/json=${nlohmann_json_SOURCE_DIR}/LICENSE.MIT")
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
    URL_HASH SHA256=f03bdb0bee4911d6db0335bc103f0f441ae70c527e993c1f4b3f177586b042d3)
  FetchContent_MakeAvailable (httplib)
  list (APPEND T8GUI_LICENSE_FILES "cpp-httplib=${httplib_SOURCE_DIR}/LICENSE")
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
    set (T8CODE_ENABLE_EIGEN ${T8GUI_T8CODE_ENABLE_EIGEN} CACHE BOOL "" FORCE)
    set (T8CODE_ENABLE_GMSH ${T8GUI_T8CODE_ENABLE_GMSH} CACHE BOOL "" FORCE)
    # Link t8code, libsc and p4est statically into the worker: one self-contained binary, no rpath issues.
    set (T8CODE_BUILD_AS_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
    set (BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    # t8code always fetches googletest; keep it out of our install tree.
    set (DISABLE_GMSH_TESTS ON CACHE BOOL "" FORCE) # Gmsh would add about 300 tests to our ctest run.
    set (INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set (BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    # Download t8code without adding it yet (SOURCE_SUBDIR has no CMakeLists.txt). A release tag is cloned shallow;
    # a commit hash needs the full history, because a shallow clone of a commit fails once it is no branch tip.
    if (T8GUI_T8CODE_GIT_TAG MATCHES "^[0-9a-f]+$")
      set (t8gui_t8code_shallow FALSE)
    else ()
      set (t8gui_t8code_shallow TRUE)
    endif ()
    FetchContent_Declare (t8code
      GIT_REPOSITORY https://github.com/DLR-AMR/t8code.git
      GIT_TAG ${T8GUI_T8CODE_GIT_TAG}
      GIT_SHALLOW ${t8gui_t8code_shallow}
      SOURCE_SUBDIR t8gui-populate-only)
    FetchContent_MakeAvailable (t8code)
    list (APPEND T8GUI_LICENSE_FILES "t8code=${t8code_SOURCE_DIR}/COPYING" "libsc=${FETCHCONTENT_BASE_DIR}/sc-src/COPYING"
          "p4est=${FETCHCONTENT_BASE_DIR}/p4est-src/COPYING")
    if (T8GUI_T8CODE_ENABLE_EIGEN)
      # Eigen is MPL-2.0 and always contains one Apache-2.0 header (BFloat16.h), so a binary built with it can only be
      # passed on under GPL-3.
      list (APPEND T8GUI_LICENSE_FILES "Eigen=${FETCHCONTENT_BASE_DIR}/eigen-src/COPYING.MPL2"
            "Eigen (BFloat16.h)=${FETCHCONTENT_BASE_DIR}/eigen-src/COPYING.APACHE")
    endif ()
    if (T8GUI_T8CODE_ENABLE_GMSH)
      list (APPEND T8GUI_LICENSE_FILES "Gmsh=${FETCHCONTENT_BASE_DIR}/gmsh-src/LICENSE.txt")
    endif ()
    # t8code fetches its libraries shallow. A shallow clone of a commit only works while the commit is a branch tip,
    # so declare the ones pinned to a commit non-shallow first (the first declaration wins). Tags (Eigen, Gmsh) stay
    # shallow: their full history is large.
    file (READ "${t8code_SOURCE_DIR}/cmake/thirdparty.json" t8gui_thirdparty_json)
    string (JSON t8gui_thirdparty_count LENGTH "${t8gui_thirdparty_json}" thirdparty)
    math (EXPR t8gui_thirdparty_last "${t8gui_thirdparty_count} - 1")
    foreach (index RANGE ${t8gui_thirdparty_last})
      string (JSON dep_name GET "${t8gui_thirdparty_json}" thirdparty ${index} name)
      string (JSON dep_url GET "${t8gui_thirdparty_json}" thirdparty ${index} source url)
      string (JSON dep_ref GET "${t8gui_thirdparty_json}" thirdparty ${index} source ref)
      # The versions of the libraries that t8code hides from its users (the worker reports them).
      if (dep_name STREQUAL "EIGEN")
        set (T8GUI_EIGEN_VERSION "${dep_ref}")
      elseif (dep_name STREQUAL "GMSH")
        string (REGEX REPLACE "^gmsh_" "" T8GUI_GMSH_VERSION "${dep_ref}")
        string (REPLACE "_" "." T8GUI_GMSH_VERSION "${T8GUI_GMSH_VERSION}")
      endif ()
      if (dep_ref MATCHES "^[0-9a-f]+$")
        set (dep_shallow FALSE)
      else ()
        set (dep_shallow TRUE)
      endif ()
      FetchContent_Declare (${dep_name} GIT_REPOSITORY ${dep_url} GIT_TAG ${dep_ref} GIT_SHALLOW ${dep_shallow})
    endforeach ()
    # t8code exports T8 for installation. With a fetched Eigen or Gmsh that export fails to generate ("requires target
    # eigen that is not in any export set"), because they are not part of it. t8gui installs none of t8code's targets
    # (it links them statically), so skip the install rules of everything that t8code adds.
    set (CMAKE_SKIP_INSTALL_RULES ON)
    if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.25)
      add_subdirectory (${t8code_SOURCE_DIR} ${t8code_BINARY_DIR} EXCLUDE_FROM_ALL SYSTEM)
    else ()
      add_subdirectory (${t8code_SOURCE_DIR} ${t8code_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif ()
    set (CMAKE_SKIP_INSTALL_RULES OFF)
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
